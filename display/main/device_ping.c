/* device_ping.c: non-blocking ICMP ping and TCP 1234 restart worker.

 * LVGL callers snapshot ip/pin under the settings lock and enqueue a
 * request; the PSRAM worker task runs the network work. The internal
 * lwIP ping thread (esp_ping_new_session) does the ICMP echo/receive
 * with its own SO_RCVTIMEO, so the worker only waits for its completion
 * callback rather than blocking the LVGL task. Restart uses a plain TCP
 * socket to <ip>:1234 with SO_RCVTIMEO/SO_SNDTIMEO and reads lines until
 * "PIN accepted" / "Resetting...". All results are published through a
 * portMUX-guarded result slot, consumed by the LVGL refresh tick. */

#include "device_ping.h"

#include "settings.h"
#include "wifi_app.h"
#include "mqtt_mon.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_mac.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <errno.h>
#include "apps/ping/ping_sock.h"
#include "lwip/ip_addr.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"

static const char *TAG = "device_ping";

/* Local monotonic clock (mirrors ui_common.c now_ms()) so this module does
 * not depend on LVGL / ui_common.h. */
static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

#define DEVICE_PING_QUEUE_LEN 2
#define DEVICE_PING_POLL_MS 100
#define DEVICE_PING_TCP_RCV_TIMEOUT_MS 4000
#define DEVICE_PING_TCP_SND_TIMEOUT_MS 2000
#define DEVICE_PING_READ_BUF 512

typedef struct {
    int device_index;
    int action; /* 0 = ping, 1 = restart */
    char ip[DISPLAY_IP_LEN];
    char pin[DISPLAY_PIN_LEN];
} device_ping_request_t;

static QueueHandle_t s_req_queue;
static portMUX_TYPE s_result_mux = portMUX_INITIALIZER_UNLOCKED;
static device_ping_result_t s_last_result;
static bool s_result_ready;
static bool s_busy; /* worker is currently processing a request */

static void device_ping_store_result(const device_ping_result_t *result)
{
    portENTER_CRITICAL(&s_result_mux);
    s_last_result = *result;
    s_result_ready = true;
    portEXIT_CRITICAL(&s_result_mux);
}

bool device_ping_poll_result(device_ping_result_t *out)
{
    if (!out) return false;
    portENTER_CRITICAL(&s_result_mux);
    bool ready = s_result_ready;
    if (ready) {
        *out = s_last_result;
        s_result_ready = false;
    }
    portEXIT_CRITICAL(&s_result_mux);
    return ready;
}

const char *device_ping_status_text(device_ping_status_t status)
{
    switch (status) {
        case DEVICE_PING_OK: return "Ping OK";
        case DEVICE_PING_NO_IP: return "No IP configured";
        case DEVICE_PING_INVALID_IP: return "Invalid IP address";
        case DEVICE_PING_NO_WIFI: return "Wi-Fi not connected";
        case DEVICE_PING_NO_PIN: return "No PIN saved";
        case DEVICE_PING_UNREACHABLE: return "Unreachable";
        case DEVICE_PING_RESTART_SENT: return "Restart sent";
        case DEVICE_PING_RESTART_FAILED: return "Restart failed";
        case DEVICE_PING_BUSY: return "Already busy";
        case DEVICE_PING_PAUSED: return "Paused (OTA)";
        default: return "Unknown";
    }
}

/* Snapshot ip/pin for a device under the settings lock. */
static device_ping_status_t snapshot_device(int device_index, char *ip_out, char *pin_out)
{
    if (device_index < 0 || device_index >= DISPLAY_MAX_DEVICES) return DEVICE_PING_INVALID_IP;
    settings_take_lock();
    display_device_cfg_t *dev = &settings_get()->devices[device_index];
    strncpy(ip_out, dev->ip, DISPLAY_IP_LEN - 1);
    ip_out[DISPLAY_IP_LEN - 1] = '\0';
    strncpy(pin_out, dev->pin, DISPLAY_PIN_LEN - 1);
    pin_out[DISPLAY_PIN_LEN - 1] = '\0';
    settings_give_lock();
    if (!ip_out[0]) return DEVICE_PING_NO_IP;
    if (!settings_valid_ip(ip_out)) return DEVICE_PING_INVALID_IP;
    return DEVICE_PING_OK;
}

static device_ping_status_t enqueue_request(int device_index, int action)
{
    if (!s_req_queue) return DEVICE_PING_BUSY;
    char ip[DISPLAY_IP_LEN] = {0};
    char pin[DISPLAY_PIN_LEN] = {0};
    device_ping_status_t st = snapshot_device(device_index, ip, pin);
    if (st != DEVICE_PING_OK) return st;
    if (action == 1 && !pin[0]) return DEVICE_PING_NO_PIN;
    if (!wifi_app_connected()) return DEVICE_PING_NO_WIFI;
    if (mqtt_mon_is_paused()) return DEVICE_PING_PAUSED;
    device_ping_request_t req = { .device_index = device_index, .action = action };
    strncpy(req.ip, ip, sizeof(req.ip) - 1);
    strncpy(req.pin, pin, sizeof(req.pin) - 1);
    if (xQueueSend(s_req_queue, &req, 0) != pdPASS) return DEVICE_PING_BUSY;
    return DEVICE_PING_OK;
}

device_ping_status_t device_ping_ping(int device_index)
{
    return enqueue_request(device_index, 0);
}

device_ping_status_t device_ping_restart(int device_index)
{
    return enqueue_request(device_index, 1);
}

/* --- Ping (ICMP echo via esp_ping_new_session) --- */

static volatile bool s_ping_done;
static volatile uint32_t s_ping_rtt_ms;
static volatile int s_ping_received;
static volatile int s_ping_requested;

static void on_ping_success(esp_ping_handle_t hdl, void *args)
{
    uint32_t rtt = 0;
    uint32_t sent = 0;
    uint32_t recv = 0;
    esp_ping_get_profile(hdl, ESP_PING_PROF_TIMEGAP, &rtt, sizeof(rtt));
    esp_ping_get_profile(hdl, ESP_PING_PROF_REQUEST, &sent, sizeof(sent));
    esp_ping_get_profile(hdl, ESP_PING_PROF_REPLY, &recv, sizeof(recv));
    s_ping_rtt_ms = rtt;
    s_ping_received = (int)recv;
    s_ping_requested = (int)sent;
    (void)args;
}

static void on_ping_timeout(esp_ping_handle_t hdl, void *args)
{
    (void)hdl;
    (void)args;
    s_ping_received = 0;
}

static void on_ping_end(esp_ping_handle_t hdl, void *args)
{
    (void)hdl;
    (void)args;
    s_ping_done = true;
}

static device_ping_status_t do_ping(const device_ping_request_t *req)
{
    esp_ping_config_t config = ESP_PING_DEFAULT_CONFIG();
    config.count = 1;
    config.interval_ms = 0;
    config.timeout_ms = DEVICE_PING_TIMEOUT_MS;
    config.data_size = 32;
    config.ttl = 64;
    config.tos = 0;
    config.interface = 0;
    config.task_stack_size = 4096;
    config.task_prio = 2;
    ip_addr_t target = {0};
    target.u_addr.ip4.addr = inet_addr(req->ip);
    target.type = IPADDR_TYPE_V4;
    config.target_addr = target;

    s_ping_done = false;
    s_ping_rtt_ms = 0;
    s_ping_received = 0;
    s_ping_requested = 0;

    esp_ping_handle_t hdl = NULL;
    esp_ping_callbacks_t cbs = {
        .on_ping_end = on_ping_end,
        .on_ping_success = on_ping_success,
        .on_ping_timeout = on_ping_timeout,
    };
    if (esp_ping_new_session(&config, &cbs, &hdl) != ESP_OK) {
        ESP_LOGE(TAG, "esp_ping_new_session failed for %s", req->ip);
        device_ping_result_t result = {
            .device_index = req->device_index,
            .status = DEVICE_PING_UNREACHABLE,
            .rtt_ms = 0, .sent = 1, .received = 0, .loss_pct = 100,
        };
        device_ping_store_result(&result);
        return DEVICE_PING_UNREACHABLE;
    }
    if (esp_ping_start(hdl) != ESP_OK) {
        ESP_LOGE(TAG, "esp_ping_start failed for %s", req->ip);
        esp_ping_delete_session(hdl);
        device_ping_result_t result = {
            .device_index = req->device_index,
            .status = DEVICE_PING_UNREACHABLE,
            .rtt_ms = 0, .sent = 1, .received = 0, .loss_pct = 100,
        };
        device_ping_store_result(&result);
        return DEVICE_PING_UNREACHABLE;
    }
    /* Wait (in this worker task only) for the internal ping thread. */
    uint32_t deadline = now_ms() + DEVICE_PING_TIMEOUT_MS + 2000;
    while (!s_ping_done && now_ms() <= deadline) {
        vTaskDelay(pdMS_TO_TICKS(DEVICE_PING_POLL_MS));
    }
    if (!s_ping_done) {
        ESP_LOGW(TAG, "ping timeout (no end callback) for %s", req->ip);
        esp_ping_stop(hdl);
        esp_ping_delete_session(hdl);
        device_ping_result_t result = {
            .device_index = req->device_index,
            .status = DEVICE_PING_UNREACHABLE,
            .rtt_ms = 0, .sent = 1, .received = 0, .loss_pct = 100,
        };
        device_ping_store_result(&result);
        return DEVICE_PING_UNREACHABLE;
    }
    uint32_t sent = s_ping_requested;
    if (sent == 0) sent = 1;
    int received = s_ping_received;
    int loss = (sent - received) * 100 / sent;
    if (loss < 0) loss = 0;
    if (received > 0) {
        device_ping_result_t result = {
            .device_index = req->device_index,
            .status = DEVICE_PING_OK,
            .rtt_ms = s_ping_rtt_ms,
            .sent = (int)sent,
            .received = received,
            .loss_pct = loss,
        };
        device_ping_store_result(&result);
        return DEVICE_PING_OK;
    }
    device_ping_result_t result = {
        .device_index = req->device_index,
        .status = DEVICE_PING_UNREACHABLE,
        .rtt_ms = 0,
        .sent = (int)sent,
        .received = 0,
        .loss_pct = 100,
    };
    device_ping_store_result(&result);
    return DEVICE_PING_UNREACHABLE;
}

/* --- Restart (TCP 1234: PIN then RESET) --- */

static int tcp_send_line(int sock, const char *line)
{
    return send(sock, line, strlen(line), 0);
}

static bool tcp_read_line(int sock, char *buf, size_t buf_len, uint32_t timeout_ms)
{
    uint32_t deadline = now_ms() + timeout_ms;
    size_t offset = 0;
    while (now_ms() <= deadline && offset < buf_len - 1) {
        char ch;
        ssize_t n = recv(sock, &ch, 1, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        if (ch == '\n') break;
        buf[offset++] = ch;
    }
    buf[offset] = '\0';
    return offset > 0;
}

static device_ping_status_t do_restart(const device_ping_request_t *req)
{
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(DEVICE_PING_TCP_PORT);
    addr.sin_addr.s_addr = inet_addr(req->ip);
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        ESP_LOGE(TAG, "socket failed for %s: %d", req->ip, errno);
        device_ping_result_t r = { .device_index = req->device_index, .status = DEVICE_PING_RESTART_FAILED };
        device_ping_store_result(&r);
        return DEVICE_PING_RESTART_FAILED;
    }
    struct timeval rcv_timeout = { .tv_sec = DEVICE_PING_TCP_RCV_TIMEOUT_MS / 1000,
        .tv_usec = (DEVICE_PING_TCP_RCV_TIMEOUT_MS % 1000) * 1000 };
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &rcv_timeout, sizeof(rcv_timeout));
    struct timeval snd_timeout = { .tv_sec = DEVICE_PING_TCP_SND_TIMEOUT_MS / 1000,
        .tv_usec = (DEVICE_PING_TCP_SND_TIMEOUT_MS % 1000) * 1000 };
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &snd_timeout, sizeof(snd_timeout));
    if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        ESP_LOGW(TAG, "connect to %s:%d failed: %d", req->ip, DEVICE_PING_TCP_PORT, errno);
        close(sock);
        device_ping_result_t r = { .device_index = req->device_index, .status = DEVICE_PING_RESTART_FAILED };
        device_ping_store_result(&r);
        return DEVICE_PING_RESTART_FAILED;
    }
    char cmd[DISPLAY_PIN_LEN + 16];
    snprintf(cmd, sizeof(cmd), "PIN %s\n", req->pin);
    if (tcp_send_line(sock, cmd) < 0) {
        ESP_LOGW(TAG, "send PIN failed: %d", errno);
        close(sock);
        device_ping_result_t r = { .device_index = req->device_index, .status = DEVICE_PING_RESTART_FAILED };
        device_ping_store_result(&r);
        return DEVICE_PING_RESTART_FAILED;
    }
    char resp[DEVICE_PING_READ_BUF];
    /* Drain the server greeting (help text) first, then wait for PIN accepted.
     * The tcp_debug server sends "ESPGrowatt TCP debug ready.\n" + HELP on
     * connect, then "PIN accepted" after PIN. */
    uint32_t deadline = now_ms() + DEVICE_PING_TCP_RCV_TIMEOUT_MS;
    bool pin_ok = false;
    while (now_ms() <= deadline && !pin_ok) {
        if (!tcp_read_line(sock, resp, sizeof(resp), 1000)) {
            break;
        }
        if (strstr(resp, "PIN accepted") != NULL) pin_ok = true;
        if (strstr(resp, "PIN rejected") != NULL) break;
    }
    if (!pin_ok) {
        ESP_LOGW(TAG, "PIN not accepted (resp: %s)", resp);
        close(sock);
        device_ping_result_t r = { .device_index = req->device_index, .status = DEVICE_PING_RESTART_FAILED };
        device_ping_store_result(&r);
        return DEVICE_PING_RESTART_FAILED;
    }
    if (tcp_send_line(sock, "RESET\n") < 0) {
        ESP_LOGW(TAG, "send RESET failed: %d", errno);
        close(sock);
        device_ping_result_t r = { .device_index = req->device_index, .status = DEVICE_PING_RESTART_FAILED };
        device_ping_store_result(&r);
        return DEVICE_PING_RESTART_FAILED;
    }
    deadline = now_ms() + DEVICE_PING_TCP_RCV_TIMEOUT_MS;
    bool reset_ok = false;
    while (now_ms() <= deadline && !reset_ok) {
        if (!tcp_read_line(sock, resp, sizeof(resp), 1000)) break;
        if (strstr(resp, "Resetting") != NULL) reset_ok = true;
    }
    close(sock);
    device_ping_result_t result = {
        .device_index = req->device_index,
        .status = reset_ok ? DEVICE_PING_RESTART_SENT : DEVICE_PING_RESTART_FAILED,
        .rtt_ms = 0,
        .sent = 0,
        .received = 0,
        .loss_pct = 0,
    };
    device_ping_store_result(&result);
    return result.status;
}

static void device_ping_task(void *arg)
{
    (void)arg;
    while (true) {
        device_ping_request_t req;
        if (xQueueReceive(s_req_queue, &req, portMAX_DELAY) != pdPASS) continue;
        if (!wifi_app_connected()) {
            device_ping_result_t r = { .device_index = req.device_index, .status = DEVICE_PING_NO_WIFI };
            device_ping_store_result(&r);
            continue;
        }
        if (mqtt_mon_is_paused()) {
            device_ping_result_t r = { .device_index = req.device_index, .status = DEVICE_PING_PAUSED };
            device_ping_store_result(&r);
            continue;
        }
        if (s_busy) {
            device_ping_result_t r = { .device_index = req.device_index, .status = DEVICE_PING_BUSY };
            device_ping_store_result(&r);
            continue;
        }
        s_busy = true;
        if (req.action == 0) {
            (void)do_ping(&req);
        } else {
            (void)do_restart(&req);
        }
        s_busy = false;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

void device_ping_init(void)
{
    s_req_queue = xQueueCreate(DEVICE_PING_QUEUE_LEN, sizeof(device_ping_request_t));
    if (!s_req_queue) {
        ESP_LOGE(TAG, "Failed to create request queue");
        return;
    }
    BaseType_t ret = xTaskCreateWithCaps(device_ping_task, "device_ping",
                                          DEVICE_PING_TASK_STACK, NULL,
                                          DEVICE_PING_TASK_PRIORITY, NULL,
                                          MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (ret != pdPASS) {
        ESP_LOGE(TAG, "device_ping task creation failed: %d", (int)ret);
    } else {
        ESP_LOGI(TAG, "device_ping worker created");
    }
}
