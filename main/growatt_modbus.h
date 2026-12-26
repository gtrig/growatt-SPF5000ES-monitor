#pragma once
#include <stdint.h>
#include "driver/uart.h"
#include "esp_err.h"

typedef enum {
    MB_OK,
    MB_ERR_TIMEOUT,
    MB_ERR_BAD_RESPONSE,
    MB_ERR_BAD_CRC,
    MB_ERR_EXCEPTION,
    MB_ERR_TX,
    MB_ERR_INVALID_PARAMS,
} modbus_result_t;

typedef struct {
    uint8_t slave_id;
    uart_port_t port;
    char last_request_hex[64];
    char last_response_hex[384];
    char last_error[128];
    /* Raw RX bytes captured during the last transaction (echo, noise, or
     * partial/invalid response). Used to distinguish "no bytes at all" from
     * "bytes arrived but header/CRC failed". */
    char last_raw_hex[256];
    int last_raw_count;
    /* Tick count of the most recent Modbus TX attempt. Global gap tracking:
     * every request path (reads, writes, raw captures) records here and
     * waits for MIN_COMMAND_GAP_MS since the previous request. */
    uint32_t last_request_tick;
} modbus_client_t;

void modbus_client_init(modbus_client_t *client, uint8_t slave_id, uart_port_t port);
/* Wait for MIN_COMMAND_GAP_MS since the last Modbus request recorded in
 * the client (no-op if no request has been recorded yet). Callers that send
 * a request should call this before transmitting. */
void modbus_wait_for_gap(modbus_client_t *client);
uint16_t modbus_crc16(const uint8_t *data, size_t len);
modbus_result_t modbus_read_input_registers(modbus_client_t *client, uint16_t start, uint16_t count, uint16_t *out);
modbus_result_t modbus_read_holding_registers(modbus_client_t *client, uint16_t start, uint16_t count, uint16_t *out);
modbus_result_t modbus_write_single_register(modbus_client_t *client, uint16_t address, uint16_t value);
modbus_result_t modbus_write_holding_register(modbus_client_t *client, uint16_t address, uint16_t value);
modbus_result_t modbus_write_multiple_registers(modbus_client_t *client, uint16_t start, uint16_t count, const uint16_t *values);
modbus_result_t modbus_read_input_registers_ex(modbus_client_t *client, uint16_t start, uint16_t count, uint16_t *out);
modbus_result_t modbus_read_holding_registers_ex(modbus_client_t *client, uint16_t start, uint16_t count, uint16_t *out);
modbus_result_t modbus_set_output_config(modbus_client_t *client, uint16_t value);
modbus_result_t modbus_set_charge_config(modbus_client_t *client, uint16_t value);
modbus_result_t modbus_set_max_charge_current(modbus_client_t *client, uint16_t amps);
modbus_result_t modbus_set_bulk_charge_voltage(modbus_client_t *client, uint16_t decivolts);
modbus_result_t modbus_set_float_charge_voltage(modbus_client_t *client, uint16_t decivolts);
modbus_result_t modbus_set_bat_low_to_uti_voltage(modbus_client_t *client, uint16_t decivolts);
modbus_result_t modbus_set_ac_charge_current(modbus_client_t *client, uint16_t amps);
modbus_result_t modbus_set_battery_type(modbus_client_t *client, uint16_t type);
modbus_result_t modbus_set_com_address(modbus_client_t *client, uint16_t addr);
/* Diagnostic: send one small read request (01 04 00 00 00 01) and capture
 * every RX byte for capture_ms. Returns number of raw bytes seen. */
int modbus_raw_capture(modbus_client_t *client, uint32_t capture_ms);
/* Diagnostic with explicit slave, function, address and count. */
int modbus_raw_capture_ex(modbus_client_t *client, uint8_t slave_id, uint8_t function,
                          uint16_t address, uint16_t count, uint32_t capture_ms);
/* Diagnostic at a specific baud rate (switches UART baud, restores 9600). */
int modbus_raw_capture_baud_ex(modbus_client_t *client, uint32_t baud, uint8_t slave_id,
                               uint8_t function, uint16_t address, uint16_t count,
                               uint32_t capture_ms);
void modbus_set_baud(modbus_client_t *client, uint32_t baud);
