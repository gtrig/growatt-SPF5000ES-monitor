#include "tcp_debug.h"
#include "config.h"
#include "state.h"
#include "esp_log.h"
#include "esp_system.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include <stdbool.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <unistd.h>

#define TCP_DEBUG_PORT 1234
#define TCP_DEBUG_STACK 8192
#define TCP_DEBUG_RECV_SIZE 512
/* Drop an idle/stuck debug client so it cannot hold a socket forever
 * and starve HTTP/MQTT of the lwIP table. Interactive sessions stay up
 * as long as the client keeps sending; a silent probe is closed. */
#define TCP_DEBUG_RECV_TIMEOUT_S 60

static const char *TAG = "tcp_debug";
static int s_tcp_client_sock = -1;
static bool s_tcp_server_ready = false;
static bool s_tcp_authed = false;

static void tcp_debug_send_line(int sock, const char *line)
{
    if (sock < 0 || line == NULL) {
        return;
    }
    const char *p = line;
    size_t remaining = strlen(line);
    while (remaining > 0) {
        ssize_t n = send(sock, p, remaining, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            /* Timed out or the client stopped reading. Drop the rest so
             * log writers are not blocked behind a stuck debug session. */
            return;
        }
        if (n == 0) {
            return;
        }
        p += n;
        remaining -= (size_t)n;
    }
}

void tcp_debug_send_log(const char *fmt, ...)
{
    if (s_tcp_client_sock < 0) {
        return;
    }
    va_list args;
    va_start(args, fmt);
    char buf[256];
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    tcp_debug_send_line(s_tcp_client_sock, buf);
    tcp_debug_send_line(s_tcp_client_sock, "\r\n");
}

static void tcp_debug_send_help(int sock)
{
    tcp_debug_send_line(sock, "Commands:\n");
    tcp_debug_send_line(sock, "  PING           -> PONG\n");
    tcp_debug_send_line(sock, "  STATUS         -> online/polls/failures/uptime/heap/last_error\n");
    tcp_debug_send_line(sock, "  REGISTERS      -> dump input 0-44 and holding 0-44\n");
    tcp_debug_send_line(sock, "  LOG            -> dump log ring (oldest first)\n");
    tcp_debug_send_line(sock, "  HEAP           -> free heap size\n");
    tcp_debug_send_line(sock, "  UPTIME         -> uptime in ms\n");
    tcp_debug_send_line(sock, "  POLL           -> request one poll cycle\n");
    tcp_debug_send_line(sock, "  START          -> enable Modbus polling\n");
    tcp_debug_send_line(sock, "  STOP           -> disable Modbus polling (UART idle)\n");
    tcp_debug_send_line(sock, "  POLLING        -> report polling enabled state\n");
    tcp_debug_send_line(sock, "  RAW            -> capture all RX bytes after one small read\n");
    tcp_debug_send_line(sock, "  RESET          -> restart ESP32\n");
    tcp_debug_send_line(sock, "  PIN <pin>      -> unlock START/STOP/POLL/RAW/RESET\n");
    tcp_debug_send_line(sock, "  HELP           -> this list\n");
}

static bool tcp_debug_require_pin(int sock)
{
    if (s_tcp_authed) {
        return true;
    }
    tcp_debug_send_line(sock, "PIN required\n");
    return false;
}

static void tcp_debug_handle_command(int sock, const char *line)
{
    if (sock < 0 || line == NULL || *line == '\0') {
        return;
    }

    if (strncmp(line, "PING", 4) == 0) {
        tcp_debug_send_line(sock, "PONG\n");
        return;
    }
    if (strncmp(line, "PIN ", 4) == 0) {
        if (device_pin_matches(line + 4)) {
            s_tcp_authed = true;
            tcp_debug_send_line(sock, "PIN accepted\n");
        } else {
            s_tcp_authed = false;
            tcp_debug_send_line(sock, "PIN rejected\n");
        }
        return;
    }
    if (strncmp(line, "HELP", 4) == 0) {
        tcp_debug_send_help(sock);
        return;
    }
    if (strncmp(line, "HEAP", 4) == 0) {
        char buf[128];
        snprintf(buf, sizeof(buf), "free_heap=%lu bytes, uptime=%llu ms\n",
                 (unsigned long)esp_get_free_heap_size(),
                 (unsigned long long)app_now_ms());
        tcp_debug_send_line(sock, buf);
        return;
    }
    if (strncmp(line, "UPTIME", 6) == 0) {
        char buf[128];
        snprintf(buf, sizeof(buf), "uptime=%llu ms, polls=%lu, failures=%lu\n",
                 (unsigned long long)app_now_ms(),
                 (unsigned long)g_state->growatt.poll_count,
                 (unsigned long)g_state->growatt.failure_count);
        tcp_debug_send_line(sock, buf);
        return;
    }
    if (strncmp(line, "STATUS", 6) == 0) {
        static char buf[1024];
        uint32_t last_poll_age = 0;
        bool online = false;
        uint32_t polls = 0;
        uint32_t failures = 0;
        char last_error[128] = {0};
        char last_req[64] = {0};
        char last_resp[384] = {0};

        app_state_take_lock();
        online = g_state->growatt.modbus_online;
        polls = g_state->growatt.poll_count;
        failures = g_state->growatt.failure_count;
        if (g_state->growatt.last_poll_ms > 0 && app_now_ms() >= g_state->growatt.last_poll_ms) {
            last_poll_age = (uint32_t)(app_now_ms() - g_state->growatt.last_poll_ms);
        }
        strncpy(last_error, g_state->growatt.last_error, sizeof(last_error) - 1);
        strncpy(last_req, g_state->modbus.last_request_hex, sizeof(last_req) - 1);
        strncpy(last_resp, g_state->modbus.last_response_hex, sizeof(last_resp) - 1);
        app_state_give_lock();

        snprintf(buf, sizeof(buf),
            "polling=%s online=%s polls=%lu failures=%lu last_poll=%lu ms ago "
            "uptime=%llu ms free_heap=%lu bytes\n",
            polling_is_enabled() ? "ENABLED" : "STOPPED",
            online ? "YES" : "NO",
            (unsigned long)polls,
            (unsigned long)failures,
            (unsigned long)last_poll_age,
            (unsigned long long)app_now_ms(),
            (unsigned long)esp_get_free_heap_size());
        tcp_debug_send_line(sock, buf);
        if (last_error[0] != '\0') {
            char line2[160];
            snprintf(line2, sizeof(line2), "last_error: %s\n", last_error);
            tcp_debug_send_line(sock, line2);
        }
        if (last_req[0] != '\0') {
            char line3[96];
            snprintf(line3, sizeof(line3), "last_request: %s\n", last_req);
            tcp_debug_send_line(sock, line3);
        }
        if (last_resp[0] != '\0') {
            char line4[420];
            snprintf(line4, sizeof(line4), "last_response: %s\n", last_resp);
            tcp_debug_send_line(sock, line4);
        }
        return;
    }
    if (strncmp(line, "REGISTERS", 9) == 0) {
        static uint16_t input_copy[45];
        static uint16_t holding_copy[GROWATT_HOLDING_COUNT];
        bool input_valid = false;
        bool holding_valid = false;

        app_state_take_lock();
        memcpy(input_copy, g_state->growatt.input, sizeof(input_copy));
        memcpy(holding_copy, g_state->growatt.holding, sizeof(holding_copy));
        input_valid = g_state->growatt.input_valid;
        holding_valid = g_state->growatt.holding_valid;
        app_state_give_lock();

        char buf[64];
        snprintf(buf, sizeof(buf), "input_valid=%s holding_valid=%s\n",
                 input_valid ? "YES" : "NO", holding_valid ? "YES" : "NO");
        tcp_debug_send_line(sock, buf);
        if (input_valid) {
            for (int i = 0; i < 45; i++) {
                snprintf(buf, sizeof(buf), "input[%d]=%u\n", i, input_copy[i]);
                tcp_debug_send_line(sock, buf);
            }
        }
        if (holding_valid) {
            for (int i = 0; i < GROWATT_HOLDING_COUNT; i++) {
                snprintf(buf, sizeof(buf), "holding[%d]=%u (0x%04x)\n", i, holding_copy[i], holding_copy[i]);
                tcp_debug_send_line(sock, buf);
            }
        }
        return;
    }
    if (strncmp(line, "LOG", 3) == 0) {
        static char lines[32][128];
        int count = 0;
        int head = 0;

        app_state_take_lock();
        count = g_state->log_count;
        head = g_state->log_head;
        for (int i = 0; i < count && i < MAX_LOG_LINES; i++) {
            int idx = (head - 1 - i + MAX_LOG_LINES) % MAX_LOG_LINES;
            if (idx < 0) idx += MAX_LOG_LINES;
            strncpy(lines[i], g_state->log_lines[idx], sizeof(lines[i]) - 1);
        }
        app_state_give_lock();

        tcp_debug_send_line(sock, "=== log (newest first) ===\n");
        for (int i = 0; i < count; i++) {
            tcp_debug_send_line(sock, lines[i]);
            tcp_debug_send_line(sock, "\n");
        }
        return;
    }
    if (strncmp(line, "POLL", 4) == 0 && strncmp(line, "POLLING", 7) != 0) {
        if (!tcp_debug_require_pin(sock)) return;
        polling_request_once();
        if (polling_is_enabled()) {
            tcp_debug_send_line(sock, "Poll requested\n");
        } else {
            tcp_debug_send_line(sock, "Polling is stopped; enable with START\n");
        }
        return;
    }
    if (strncmp(line, "START", 5) == 0) {
        if (!tcp_debug_require_pin(sock)) return;
        polling_start();
        tcp_debug_send_line(sock, "Polling started\n");
        return;
    }
    if (strncmp(line, "STOP", 4) == 0) {
        if (!tcp_debug_require_pin(sock)) return;
        polling_stop();
        tcp_debug_send_line(sock, "Polling stopped (UART idle)\n");
        return;
    }
    if (strncmp(line, "POLLING", 7) == 0) {
        tcp_debug_send_line(sock, polling_is_enabled() ? "polling=ENABLED\n" : "polling=STOPPED\n");
        return;
    }
    if (strncmp(line, "RAW", 3) == 0) {
        if (!tcp_debug_require_pin(sock)) return;
        polling_pause();
        int count = modbus_raw_capture(&g_state->modbus, 1500);
        polling_resume();
        char buf[512];
        snprintf(buf, sizeof(buf), "RAW: %d bytes: %s\n", count, g_state->modbus.last_raw_hex);
        tcp_debug_send_line(sock, buf);
        return;
    }
    if (strncmp(line, "RESET", 5) == 0) {
        if (!tcp_debug_require_pin(sock)) return;
        tcp_debug_send_line(sock, "Resetting...\n");
        esp_restart();
        return;
    }
    tcp_debug_send_line(sock, "Unknown command\n");
    tcp_debug_send_help(sock);
}

static void tcp_debug_task(void *arg)
{
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(TCP_DEBUG_PORT);

    int server = -1;
    while (true) {
        server = socket(AF_INET, SOCK_STREAM, 0);
        if (server < 0) {
            ESP_LOGE(TAG, "Failed to create socket: %d", errno);
            vTaskDelay(1000 / portTICK_PERIOD_MS);
            continue;
        }
        if (bind(server, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
            ESP_LOGE(TAG, "Failed to bind port %d: %d", TCP_DEBUG_PORT, errno);
            close(server);
            vTaskDelay(1000 / portTICK_PERIOD_MS);
            continue;
        }
        if (listen(server, 1) != 0) {
            ESP_LOGE(TAG, "Failed to listen: %d", errno);
            close(server);
            vTaskDelay(1000 / portTICK_PERIOD_MS);
            continue;
        }
        ESP_LOGI(TAG, "TCP debug listening on port %d", TCP_DEBUG_PORT);
        s_tcp_server_ready = true;

        while (true) {
            int client = accept(server, NULL, NULL);
            if (client < 0) {
                if (errno == EINTR) {
                    continue;
                }
                vTaskDelay(100 / portTICK_PERIOD_MS);
                continue;
            }
            ESP_LOGI(TAG, "TCP client connected");
            struct timeval send_timeout = { .tv_sec = 0, .tv_usec = 200000 };
            setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &send_timeout, sizeof(send_timeout));
            struct timeval recv_timeout = { .tv_sec = TCP_DEBUG_RECV_TIMEOUT_S, .tv_usec = 0 };
            setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &recv_timeout, sizeof(recv_timeout));
            s_tcp_client_sock = client;
            s_tcp_authed = false;
            tcp_debug_send_line(client, "ESPGrowatt TCP debug ready.\n");
            tcp_debug_send_help(client);

            char buf[TCP_DEBUG_RECV_SIZE];
            ssize_t n;
            while (true) {
                n = recv(client, buf, sizeof(buf) - 1, 0);
                if (n < 0) {
                    if (errno == EINTR) {
                        continue;
                    }
                    if (errno == EAGAIN || errno == EWOULDBLOCK) {
                        ESP_LOGW(TAG, "TCP client idle timeout");
                    }
                    break;
                }
                if (n == 0) {
                    break;
                }
                buf[n] = '\0';
                ESP_LOGI(TAG, "TCP cmd: %s", buf);
                /* Handle multiple lines in one packet */
                char *ptr = buf;
                while (*ptr != '\0') {
                    char *newline = strchr(ptr, '\n');
                    char *line_end = newline ? newline : ptr + strlen(ptr);
                    char saved = *line_end;
                    *line_end = '\0';
                    /* Strip trailing CR */
                    char *end = line_end;
                    while (end > ptr && *(end - 1) == '\r') {
                        *--end = '\0';
                    }
                    if (*ptr != '\0') {
                        tcp_debug_handle_command(client, ptr);
                    }
                    saved = saved; /* avoid unused warning */
                    if (newline == NULL) {
                        break;
                    }
                    ptr = newline + 1;
                }
            }
            ESP_LOGI(TAG, "TCP client disconnected");
            if (s_tcp_client_sock == client) {
                s_tcp_client_sock = -1;
                s_tcp_authed = false;
            }
            close(client);
        }
    }
}

void tcp_debug_start(void)
{
    xTaskCreate(tcp_debug_task, "tcp_debug", TCP_DEBUG_STACK, NULL, 10, NULL);
}
