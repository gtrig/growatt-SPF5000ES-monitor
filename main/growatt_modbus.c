#include "growatt_modbus.h"
#include "config.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>

/* No TAG / ESP_LOG in Modbus path (1.3.0-rc3): log mutex contention in the
 * polling loop caused the panic. Diagnostics go via last_error/last_request_hex.
 * 1.3.0-rc4 audit: modbus_wait_for_gap() / read_header_scan() / read_exact()
 * contain no portENTER_CRITICAL and no ESP_LOG; each request waits at most
 * MIN_COMMAND_GAP_MS (900 ms) + MODBUS_RESPONSE_TIMEOUT_MS (1000 ms).
 * No app_state_lock / mqtt_lock is held during blocking UART I/O. */

uint16_t modbus_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int j = 0; j < 8; j++) {
            if (crc & 0x0001) {
                crc = (crc >> 1) ^ 0xA001;
            } else {
                crc >>= 1;
            }
        }
    }
    return crc;
}

void modbus_client_init(modbus_client_t *client, uint8_t slave_id, uart_port_t port)
{
    client->slave_id = slave_id;
    client->port = port;
    client->last_request_hex[0] = '\0';
    client->last_response_hex[0] = '\0';
    client->last_error[0] = '\0';
    client->last_raw_hex[0] = '\0';
    client->last_raw_count = 0;
    client->last_request_tick = 0;
}

static void append_raw(modbus_client_t *client, uint8_t b)
{
    if (!client) {
        return;
    }
    size_t len = strlen(client->last_raw_hex);
    size_t remaining = sizeof(client->last_raw_hex) - len;
    /* "%02x " writes 4 chars plus a NUL, so require 5 bytes of room. */
    if (remaining <= 4) {
        return;
    }
    int written = snprintf(client->last_raw_hex + len, remaining, "%02x ", b);
    /* Only count the byte if the whole 4-char entry was written. */
    if (written == 4) {
        client->last_raw_count++;
    }
}

static void reset_raw(modbus_client_t *client)
{
    client->last_raw_hex[0] = '\0';
    client->last_raw_count = 0;
}

static void format_hex(const uint8_t *data, size_t len, char *out, size_t out_size)
{
    /* Each entry is "%02x " (4 chars) plus a NUL, so out_size < 4 cannot
     * hold even one entry (and out_size == 0 would underflow out_size - 1). */
    if (!data || !out || out_size < 4) {
        if (out && out_size > 0) {
            out[0] = '\0';
        }
        return;
    }
    size_t pos = 0;
    for (size_t i = 0; i < len && pos + 3 < out_size - 1; i++) {
        pos += snprintf(out + pos, 4, "%02x ", data[i]);
    }
    if (pos > 0) {
        out[pos - 1] = '\0';
    }
}

typedef struct {
    TickType_t start;
    TickType_t timeout_ticks;
} modbus_deadline_t;

static modbus_deadline_t deadline_from_ms(uint32_t ms)
{
    modbus_deadline_t deadline;
    deadline.start = xTaskGetTickCount();
    deadline.timeout_ticks = pdMS_TO_TICKS(ms);
    if (deadline.timeout_ticks == 0) {
        deadline.timeout_ticks = 1;
    }
    return deadline;
}

static bool deadline_expired(modbus_deadline_t deadline)
{
    return (TickType_t)(xTaskGetTickCount() - deadline.start) >= deadline.timeout_ticks;
}

/* Global 900 ms gap enforcement: track the last Modbus request tick in the
 * client (not just in poll_once()) so every request path — reads, writes and
 * raw captures — waits for MIN_COMMAND_GAP_MS since the previous request.
 * The wait does not itself record a request; recording happens in the send
 * paths below, after the UART write attempt. */
static void modbus_record_request(modbus_client_t *client)
{
    if (client) {
        client->last_request_tick = xTaskGetTickCount();
    }
}

void modbus_wait_for_gap(modbus_client_t *client)
{
    if (!client || client->last_request_tick == 0) {
        return;
    }
    TickType_t elapsed = xTaskGetTickCount() - client->last_request_tick;
    TickType_t gap_ticks = pdMS_TO_TICKS(MIN_COMMAND_GAP_MS);
    if (gap_ticks == 0) {
        gap_ticks = 1;
    }
    if (elapsed < gap_ticks) {
        vTaskDelay(gap_ticks - elapsed);
    }
}

/* 1.3.0-rc6: bounded, non-blocking UART input flush. Replaces
 * uart_flush_input() (xSemaphoreTake(rx_mux, portMAX_DELAY) + RX IRQ
 * disable, which can block indefinitely and starve the tick interrupt /
 * IWDT). Discards up to 64 bytes within a 100 ms deadline using
 * uart_get_buffered_data_len() + uart_read_bytes(..., 0) + vTaskDelay,
 * never portMAX_DELAY, never holding rx_mux beyond a single read. */
static void modbus_flush_input_bounded(uart_port_t port)
{
    const modbus_deadline_t deadline = deadline_from_ms(100);
    int discarded = 0;
    while (!deadline_expired(deadline) && discarded < 64) {
        size_t avail = 0;
        if (uart_get_buffered_data_len(port, &avail) == ESP_OK && avail > 0) {
            uint8_t b;
            if (uart_read_bytes(port, &b, 1, 0) == 1) {
                discarded++;
            }
            vTaskDelay(pdMS_TO_TICKS(1));
        } else {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }
}

/* 1.3.0-rc6: read one byte non-blockingly. Polls
 * uart_get_buffered_data_len() first, calls uart_read_bytes(..., 0)
 * only when data is available, and yields vTaskDelay(1) between
 * successive attempts. Returns 1 on success, -1 on deadline. No
 * tight loop without a delay / deadline check. */
static int modbus_read_one_byte(uart_port_t port, uint8_t *out, modbus_deadline_t deadline)
{
    while (!deadline_expired(deadline)) {
        size_t avail = 0;
        if (uart_get_buffered_data_len(port, &avail) == ESP_OK && avail > 0) {
            if (uart_read_bytes(port, out, 1, 0) == 1) {
                return 1;
            }
            vTaskDelay(pdMS_TO_TICKS(1));
        } else {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }
    return -1;
}

/* Read exactly len bytes into buf, accumulating across partial reads.
 * Returns len on success, or the number of bytes read before timeout.
 * 1.3.0-rc6: built on modbus_read_one_byte() (buffered-len poll,
 * uart_read_bytes(..., 0), vTaskDelay(1) between bytes, deadline
 * checked after every attempt). */
static int read_exact(uart_port_t port, uint8_t *buf, size_t len, modbus_deadline_t deadline)
{
    size_t offset = 0;
    while (offset < len && !deadline_expired(deadline)) {
        if (modbus_read_one_byte(port, buf + offset, deadline) != 1) {
            break;
        }
        offset++;
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    return (int)offset;
}

/* Scan byte-by-byte for a valid response header, discarding noise and TX echo.
 * Returns 3 on success (header filled with slave, function, byte_count),
 * -1 on timeout, 0 on echo discard, and fills header with first 3 bytes.
 * Echo detection: header[2] == 0x00 (request address high byte) -> discard
 * remaining 5 bytes of the 8-byte echo frame. Real header: header[2] == count*2. */
static int read_header_scan(modbus_client_t *client, uart_port_t port, uint8_t *header, uint8_t slave_id,
                            uint8_t function, uint16_t count, modbus_deadline_t deadline)
{
    int idx = 0;
    while (!deadline_expired(deadline)) {
        uint8_t b;
        /* 1.3.0-rc6: buffered-len poll + modbus_read_one_byte(), yields
         * vTaskDelay(1) between bytes even when data arrives. A missing
         * inverter times out after MODBUS_RESPONSE_TIMEOUT_MS and returns
         * -1 instead of blocking in uart_read_bytes() (IWDT starvation). */
        if (modbus_read_one_byte(port, &b, deadline) != 1) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(1));
        append_raw(client, b);
        if (idx == 0) {
            if (b == slave_id) {
                header[idx++] = b;
            }
            /* discard noise byte */
        } else if (idx == 1) {
            if (b == function || b == (function | 0x80)) {
                header[idx++] = b;
            } else {
                idx = 0;
                /* (1.3.0-rc3) removed ESP_LOG: log mutex contention in Modbus path. */
            }
        } else if (idx == 2) {
            if (header[1] == (function | 0x80)) {
                /* Exception reply: slave, function|0x80, exception code. */
                header[idx++] = b;
                return 3;
            } else if (b == count * 2) {
                header[idx++] = b;
                return 3;
            } else if (header[1] == function && b == 0x00) {
                /* TX echo: discard remaining 5 bytes of 8-byte echo frame */
                /* (1.3.0-rc3) removed ESP_LOG: log mutex contention in Modbus path. */
                uint8_t discard[5];
                if (read_exact(port, discard, 5, deadline) != 5) {
                    return -1;
                }
                idx = 0;
            } else {
                /* Bad byte count / noise */
                /* (1.3.0-rc3) removed ESP_LOG: log mutex contention in Modbus path. */
                idx = 0;
            }
        }
    }
    return -1;
}

static modbus_result_t modbus_transaction(modbus_client_t *client, uint8_t function,
                                          uint16_t address, uint16_t count, uint16_t *out)
{
    /* data[96] / full_response[3 + 96 + 2] hold at most 48 words (96 bytes).
     * Reject oversized or inconsistent requests before any data read. */
    if (!client || !out || count == 0 || count > 48) {
        if (client) {
            snprintf(client->last_error, sizeof(client->last_error),
                     "Invalid transaction: count=%u (max 48)", (unsigned)count);
        }
        return MB_ERR_INVALID_PARAMS;
    }
    uint8_t request[8];
    size_t request_len = 0;

    request[0] = client->slave_id;
    request[1] = function;
    request[2] = (uint8_t)(address >> 8);
    request[3] = (uint8_t)(address & 0xFF);
    request[4] = (uint8_t)(count >> 8);
    request[5] = (uint8_t)(count & 0xFF);
    request_len = 6;

    if (function == 0x06) {
        /* write single register: caller passes address and value in count? */
        /* This path is handled separately in write_single_register */
        return MB_ERR_BAD_RESPONSE;
    }

    uint16_t crc = modbus_crc16(request, request_len);
    request[request_len++] = (uint8_t)(crc & 0xFF);       /* low first */
    request[request_len++] = (uint8_t)(crc >> 8);         /* high second */

    format_hex(request, request_len, client->last_request_hex, sizeof(client->last_request_hex));
    /* (1.3.0-rc3) removed ESP_LOG: log mutex contention in Modbus path. */

    /* Enforce the global 900 ms gap before the first read and between
     * requests (including writes that precede this read). */
    modbus_wait_for_gap(client);
    /* 1.3.0-rc6: bounded non-blocking flush (no portMAX_DELAY / rx_mux block) */
    modbus_flush_input_bounded(client->port);
    reset_raw(client);
    int sent = uart_write_bytes(client->port, request, request_len);
    modbus_record_request(client);
    if (sent != (int)request_len) {
        snprintf(client->last_error, sizeof(client->last_error), "UART write failed: %d", sent);
        return MB_ERR_TX;
    }

    /* Wait for response header - byte-by-byte scan, discarding noise/echo.
     * Header is 3 bytes: slave, function, byte_count. */
    uint8_t header[3];
    modbus_deadline_t deadline = deadline_from_ms(MODBUS_RESPONSE_TIMEOUT_MS);
    int header_read = read_header_scan(client, client->port, header, client->slave_id, function, count, deadline);
    if (header_read != 3) {
        snprintf(client->last_error, sizeof(client->last_error),
                 "Response timeout (raw=%d bytes)", client->last_raw_count);
        /* Preserve raw capture in last_response_hex for diagnostics */
        strncpy(client->last_response_hex, client->last_raw_hex, sizeof(client->last_response_hex) - 1);
        client->last_response_hex[sizeof(client->last_response_hex) - 1] = '\0';
        return MB_ERR_TIMEOUT;
    }
    format_hex(header, 3, client->last_response_hex, sizeof(client->last_response_hex));
    /* (1.3.0-rc3) removed ESP_LOG: log mutex contention in Modbus path. */

    if (header[0] != client->slave_id) {
        snprintf(client->last_error, sizeof(client->last_error), "Bad slave id: 0x%02x", header[0]);
        return MB_ERR_BAD_RESPONSE;
    }
    if (header[1] == (function | 0x80)) {
        /* Exception response: 3-byte header + 2 CRC bytes total */
        snprintf(client->last_error, sizeof(client->last_error), "Exception: 0x%02x", header[2]);
        uint8_t crc_bytes[2];
        if (read_exact(client->port, crc_bytes, 2, deadline) == 2) {
            return MB_ERR_EXCEPTION;
        }
        return MB_ERR_EXCEPTION;
    }
    if (header[1] != function) {
        snprintf(client->last_error, sizeof(client->last_error), "Bad function: 0x%02x", header[1]);
        return MB_ERR_BAD_RESPONSE;
    }
    uint8_t byte_count = header[2];
    /* byte_count must match the requested count (2 bytes/word) and fit
     * data[96]; otherwise reading it would overflow the fixed buffer. */
    if (byte_count != (uint8_t)(count * 2) || byte_count > 96) {
        snprintf(client->last_error, sizeof(client->last_error),
                  "Bad byte count: %u, expected %u", (unsigned)byte_count, (unsigned)(count * 2));
        return MB_ERR_BAD_RESPONSE;
    }

    uint8_t data[96];
    uint8_t crc_bytes[2];
    modbus_deadline_t data_deadline = deadline_from_ms(MODBUS_RESPONSE_TIMEOUT_MS);
    if (read_exact(client->port, data, byte_count, data_deadline) != (int)byte_count) {
        snprintf(client->last_error, sizeof(client->last_error), "Short data");
        return MB_ERR_BAD_RESPONSE;
    }
    if (read_exact(client->port, crc_bytes, 2, data_deadline) != 2) {
        snprintf(client->last_error, sizeof(client->last_error), "Short CRC");
        return MB_ERR_BAD_RESPONSE;
    }

    uint8_t full_response[3 + 96 + 2];
    memcpy(full_response, header, 3);
    memcpy(full_response + 3, data, byte_count);
    memcpy(full_response + 3 + byte_count, crc_bytes, 2);
    format_hex(full_response, 3 + byte_count + 2, client->last_response_hex, sizeof(client->last_response_hex));
    /* (1.3.0-rc3) removed ESP_LOG: log mutex contention in Modbus path. */

    uint16_t received_crc = (uint16_t)crc_bytes[0] | ((uint16_t)crc_bytes[1] << 8);
    uint16_t computed_crc = modbus_crc16(full_response, 3 + byte_count);
    if (received_crc != computed_crc) {
        snprintf(client->last_error, sizeof(client->last_error), "CRC mismatch: rx 0x%04x, calc 0x%04x",
                 received_crc, computed_crc);
        return MB_ERR_BAD_CRC;
    }

    for (uint16_t i = 0; i < count; i++) {
        out[i] = (uint16_t)((data[i * 2] << 8) | data[i * 2 + 1]);
    }
    return MB_OK;
}

modbus_result_t modbus_read_input_registers(modbus_client_t *client, uint16_t start, uint16_t count, uint16_t *out)
{
    return modbus_transaction(client, 0x04, start, count, out);
}

modbus_result_t modbus_read_holding_registers(modbus_client_t *client, uint16_t start, uint16_t count, uint16_t *out)
{
    return modbus_transaction(client, 0x03, start, count, out);
}

/* Guard for all Modbus write paths. When ENABLE_WRITE_TEST is 0, writes
 * are blocked (PIN gating alone is not sufficient) and MB_ERR_INVALID_PARAMS
 * is returned without transmitting a request. */
static modbus_result_t check_write_enabled(modbus_client_t *client, const char *caller)
{
    if (!ENABLE_WRITE_TEST) {
        if (client) {
            snprintf(client->last_error, sizeof(client->last_error),
                     "Write disabled: ENABLE_WRITE_TEST=0 (%s)", caller);
        }
                /* (1.3.0-rc3) removed ESP_LOG from Modbus path: log mutex contention. */
        return MB_ERR_INVALID_PARAMS;
    }
    return MB_OK;
}

/* Scan byte-by-byte for a write (FC06) response, discarding stray bytes and
 * TX echo, exactly like the read header scan. The first complete frame
 * matching slave/function/address/value and CRC is treated as the TX echo
 * (header[2] is the address high byte, often 0x00 on this hardware, and an
 * echo frame is identical to a real response) and discarded; the second
 * matching frame is accepted. Exception replies (function|0x80) are
 * reported immediately. Returns MB_OK on a validated response, or the
 * Modbus error for timeout/bad response/bad CRC/exception. */
static modbus_result_t read_write_response_scan(modbus_client_t *client, uart_port_t port,
                                                uint16_t address, uint16_t value,
                                                modbus_deadline_t deadline, uint8_t *response_out)
{
    uint8_t header[6];
    bool echo_seen = false;
    int idx = 0;

    while (!deadline_expired(deadline)) {
        uint8_t b;
        /* 1.3.0-rc6: buffered-len poll + modbus_read_one_byte(), yields
         * vTaskDelay(1) between bytes even when data arrives. */
        if (modbus_read_one_byte(port, &b, deadline) != 1) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(1));
        append_raw(client, b);
        if (idx == 0) {
            if (b == client->slave_id) {
                header[idx++] = b;
            }
            /* discard noise byte */
        } else if (idx == 1) {
            if (b == 0x06 || b == (0x06 | 0x80)) {
                header[idx++] = b;
            } else {
                idx = 0;
                /* (1.3.0-rc3) removed ESP_LOG from Modbus path: log mutex contention. */
            }
        } else if (idx == 2) {
            if (header[1] == (0x06 | 0x80)) {
                /* Exception reply: slave, function|0x80, exception code. */
                header[idx++] = b;
                uint8_t crc_bytes[2];
                if (read_exact(port, crc_bytes, 2, deadline) == 2) {
                    return MB_ERR_EXCEPTION;
                }
                return MB_ERR_EXCEPTION;
            } else if (b == (uint8_t)(address >> 8)) {
                header[idx++] = b;
            } else {
                idx = 0;
                /* (1.3.0-rc3) removed ESP_LOG from Modbus path: log mutex contention. */
            }
        } else if (idx == 3) {
            if (b == (uint8_t)(address & 0xFF)) {
                header[idx++] = b;
            } else {
                idx = 0;
                /* (1.3.0-rc3) removed ESP_LOG from Modbus path: log mutex contention. */
            }
        } else if (idx == 4) {
            if (b == (uint8_t)(value >> 8)) {
                header[idx++] = b;
            } else {
                idx = 0;
                /* (1.3.0-rc3) removed ESP_LOG from Modbus path: log mutex contention. */
            }
        } else if (idx == 5) {
            if (b != (uint8_t)(value & 0xFF)) {
                idx = 0;
                /* (1.3.0-rc3) removed ESP_LOG from Modbus path: log mutex contention. */
                continue;
            }
            header[idx++] = b;
            uint8_t crc_bytes[2];
            if (read_exact(port, crc_bytes, 2, deadline) != 2) {
                snprintf(client->last_error, sizeof(client->last_error),
                         "Write response timeout (raw=%d bytes)", client->last_raw_count);
                strncpy(client->last_response_hex, client->last_raw_hex,
                        sizeof(client->last_response_hex) - 1);
                client->last_response_hex[sizeof(client->last_response_hex) - 1] = '\0';
                return MB_ERR_TIMEOUT;
            }
            uint16_t received_crc = (uint16_t)crc_bytes[0] | ((uint16_t)crc_bytes[1] << 8);
            if (received_crc != modbus_crc16(header, 6)) {
                snprintf(client->last_error, sizeof(client->last_error),
                         "Write CRC mismatch: rx 0x%04x", received_crc);
                return MB_ERR_BAD_CRC;
            }
            /* The 6 header bytes + 2 CRC bytes form an 8-byte frame. The
             * first such frame is the TX echo; discard it and scan for the
             * real response, as the read header scan discards echo. */
            if (!echo_seen) {
                /* (1.3.0-rc3) removed ESP_LOG from Modbus path: log mutex contention. */
                echo_seen = true;
                idx = 0;
                continue;
            }
            memcpy(response_out, header, 6);
            response_out[6] = crc_bytes[0];
            response_out[7] = crc_bytes[1];
            return MB_OK;
        }
    }
    snprintf(client->last_error, sizeof(client->last_error),
             "Write response timeout (raw=%d bytes)", client->last_raw_count);
    strncpy(client->last_response_hex, client->last_raw_hex,
            sizeof(client->last_response_hex) - 1);
    client->last_response_hex[sizeof(client->last_response_hex) - 1] = '\0';
    return MB_ERR_TIMEOUT;
}

modbus_result_t modbus_write_single_register(modbus_client_t *client, uint16_t address, uint16_t value)
{
    if (!client) {
        return MB_ERR_INVALID_PARAMS;
    }
    if (check_write_enabled(client, "modbus_write_single_register") != MB_OK) {
        return MB_ERR_INVALID_PARAMS;
    }
    uint8_t request[8];
    request[0] = client->slave_id;
    request[1] = 0x06;
    request[2] = (uint8_t)(address >> 8);
    request[3] = (uint8_t)(address & 0xFF);
    request[4] = (uint8_t)(value >> 8);
    request[5] = (uint8_t)(value & 0xFF);
    uint16_t crc = modbus_crc16(request, 6);
    request[6] = (uint8_t)(crc & 0xFF);
    request[7] = (uint8_t)(crc >> 8);

    format_hex(request, 8, client->last_request_hex, sizeof(client->last_request_hex));
                /* (1.3.0-rc3) removed ESP_LOG from Modbus path: log mutex contention. */

    /* Enforce the global 900 ms gap before a write and record this
     * request so the next read waits for it. */
    modbus_wait_for_gap(client);
    /* 1.3.0-rc6: bounded non-blocking flush (no portMAX_DELAY / rx_mux block) */
    modbus_flush_input_bounded(client->port);
    reset_raw(client);
    int sent = uart_write_bytes(client->port, request, 8);
    modbus_record_request(client);
    if (sent != 8) {
        snprintf(client->last_error, sizeof(client->last_error), "UART write failed: %d", sent);
        return MB_ERR_TX;
    }

    uint8_t response[8];
    modbus_deadline_t deadline = deadline_from_ms(MODBUS_RESPONSE_TIMEOUT_MS);
    /* Header-scan / echo-discard protection, like modbus_transaction():
     * discard stray bytes and the TX echo (first matching frame), then
     * validate slave/function/address/value and CRC of the real response. */
    modbus_result_t result = read_write_response_scan(client, client->port, address, value, deadline, response);
    if (result != MB_OK) {
        return result;
    }

    format_hex(response, 8, client->last_response_hex, sizeof(client->last_response_hex));
                /* (1.3.0-rc3) removed ESP_LOG from Modbus path: log mutex contention. */
    return MB_OK;
}

int modbus_raw_capture_ex(modbus_client_t *client, uint8_t slave_id, uint8_t function,
                          uint16_t address, uint16_t count, uint32_t capture_ms)
{
    uint8_t request[8];
    request[0] = slave_id;
    request[1] = function;
    request[2] = (uint8_t)(address >> 8);
    request[3] = (uint8_t)(address & 0xFF);
    request[4] = (uint8_t)(count >> 8);
    request[5] = (uint8_t)(count & 0xFF);
    uint16_t crc = modbus_crc16(request, 6);
    request[6] = (uint8_t)(crc & 0xFF);
    request[7] = (uint8_t)(crc >> 8);
    format_hex(request, 8, client->last_request_hex, sizeof(client->last_request_hex));
                /* (1.3.0-rc3) removed ESP_LOG from Modbus path: log mutex contention. */

    /* Raw captures are also Modbus requests: enforce the global gap and
     * record this request so a subsequent poll/write waits for it. */
    modbus_wait_for_gap(client);
    /* 1.3.0-rc6: bounded non-blocking flush (no portMAX_DELAY / rx_mux block) */
    modbus_flush_input_bounded(client->port);
    reset_raw(client);
    uart_write_bytes(client->port, request, 8);
    modbus_record_request(client);

    modbus_deadline_t deadline = deadline_from_ms(capture_ms);
    while (!deadline_expired(deadline)) {
        uint8_t b;
        /* 1.3.0-rc6: buffered-len poll + modbus_read_one_byte(), yields
         * vTaskDelay(1) between bytes even when data arrives. */
        if (modbus_read_one_byte(client->port, &b, deadline) != 1) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(1));
        append_raw(client, b);
    }
                /* (1.3.0-rc3) removed ESP_LOG from Modbus path: log mutex contention. */
    return client->last_raw_count;
}

void modbus_set_baud(modbus_client_t *client, uint32_t baud)
{
    uart_config_t config = {
        .baud_rate = baud,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    uart_param_config(client->port, &config);
                /* (1.3.0-rc3) removed ESP_LOG from Modbus path: log mutex contention. */
}

int modbus_raw_capture_baud_ex(modbus_client_t *client, uint32_t baud, uint8_t slave_id,
                               uint8_t function, uint16_t address, uint16_t count,
                               uint32_t capture_ms)
{
    modbus_set_baud(client, baud);
    int n = modbus_raw_capture_ex(client, slave_id, function, address, count, capture_ms);
    modbus_set_baud(client, MODBUS_BAUD_RATE);
    return n;
}

modbus_result_t modbus_write_holding_register(modbus_client_t *client, uint16_t address, uint16_t value)
{
    if (check_write_enabled(client, "modbus_write_holding_register") != MB_OK) {
        return MB_ERR_INVALID_PARAMS;
    }
    return modbus_write_single_register(client, address, value);
}

modbus_result_t modbus_read_input_registers_ex(modbus_client_t *client, uint16_t start, uint16_t count, uint16_t *out)
{
    return modbus_read_input_registers(client, start, count, out);
}

modbus_result_t modbus_read_holding_registers_ex(modbus_client_t *client, uint16_t start, uint16_t count, uint16_t *out)
{
    return modbus_read_holding_registers(client, start, count, out);
}

modbus_result_t modbus_write_multiple_registers(modbus_client_t *client, uint16_t start, uint16_t count, const uint16_t *values)
{
    if (!client || !values || count == 0) {
        if (client) {
            snprintf(client->last_error, sizeof(client->last_error), "Invalid write: count=%u", (unsigned)count);
        }
        return MB_ERR_INVALID_PARAMS;
    }
    if (check_write_enabled(client, "modbus_write_multiple_registers") != MB_OK) {
        return MB_ERR_INVALID_PARAMS;
    }
    if (count == 1) {
        return modbus_write_single_register(client, start, values[0]);
    }
    // Fall back to sequential single writes (0x06) to avoid 0x10 response parsing complexity.
    // No separate delay here: each modbus_write_single_register() enforces the
    // global 900 ms MIN_COMMAND_GAP_MS gap itself, so the old 200 ms fallback
    // (which was weaker than the required gap) is removed.
    modbus_result_t result = MB_OK;
    for (uint16_t i = 0; i < count; i++) {
        modbus_result_t r = modbus_write_single_register(client, start + i, values[i]);
        if (r != MB_OK) {
            result = r;
            break;
        }
    }
    return result;
}

modbus_result_t modbus_set_output_config(modbus_client_t *client, uint16_t value)
{
    if (check_write_enabled(client, "modbus_set_output_config") != MB_OK) {
        return MB_ERR_INVALID_PARAMS;
    }
    return modbus_write_holding_register(client, 1, value);
}

modbus_result_t modbus_set_charge_config(modbus_client_t *client, uint16_t value)
{
    if (check_write_enabled(client, "modbus_set_charge_config") != MB_OK) {
        return MB_ERR_INVALID_PARAMS;
    }
    return modbus_write_holding_register(client, 2, value);
}

modbus_result_t modbus_set_max_charge_current(modbus_client_t *client, uint16_t amps)
{
    if (check_write_enabled(client, "modbus_set_max_charge_current") != MB_OK) {
        return MB_ERR_INVALID_PARAMS;
    }
    return modbus_write_holding_register(client, 34, amps);
}

modbus_result_t modbus_set_bulk_charge_voltage(modbus_client_t *client, uint16_t decivolts)
{
    if (check_write_enabled(client, "modbus_set_bulk_charge_voltage") != MB_OK) {
        return MB_ERR_INVALID_PARAMS;
    }
    return modbus_write_holding_register(client, 35, decivolts);
}

modbus_result_t modbus_set_float_charge_voltage(modbus_client_t *client, uint16_t decivolts)
{
    if (check_write_enabled(client, "modbus_set_float_charge_voltage") != MB_OK) {
        return MB_ERR_INVALID_PARAMS;
    }
    return modbus_write_holding_register(client, 36, decivolts);
}

modbus_result_t modbus_set_bat_low_to_uti_voltage(modbus_client_t *client, uint16_t decivolts)
{
    if (check_write_enabled(client, "modbus_set_bat_low_to_uti_voltage") != MB_OK) {
        return MB_ERR_INVALID_PARAMS;
    }
    return modbus_write_holding_register(client, 37, decivolts);
}

modbus_result_t modbus_set_ac_charge_current(modbus_client_t *client, uint16_t amps)
{
    if (check_write_enabled(client, "modbus_set_ac_charge_current") != MB_OK) {
        return MB_ERR_INVALID_PARAMS;
    }
    return modbus_write_holding_register(client, 38, amps);
}

modbus_result_t modbus_set_battery_type(modbus_client_t *client, uint16_t type)
{
    if (check_write_enabled(client, "modbus_set_battery_type") != MB_OK) {
        return MB_ERR_INVALID_PARAMS;
    }
    return modbus_write_holding_register(client, 39, type);
}

modbus_result_t modbus_set_com_address(modbus_client_t *client, uint16_t addr)
{
    if (check_write_enabled(client, "modbus_set_com_address") != MB_OK) {
        return MB_ERR_INVALID_PARAMS;
    }
    return modbus_write_holding_register(client, 30, addr);
}

int modbus_raw_capture(modbus_client_t *client, uint32_t capture_ms)
{
    return modbus_raw_capture_ex(client, client->slave_id, 0x04, 0, 1, capture_ms);
}
