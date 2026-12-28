/* Ping and TCP-1234 restart for configured devices.

 * The LVGL task only queues requests; a dedicated PSRAM-stack worker task
 * (device_ping_task) performs ICMP ping and the TCP restart sequence, so
 * neither the LVGL task, net_task, nor mqtt_mon_poll() block. Results are
 * published via device_ping_poll_result() for the LVGL task to consume on
 * the 400 ms refresh tick (refresh_device). */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DEVICE_PING_TCP_PORT 1234
#define DEVICE_PING_TIMEOUT_MS 4000
#define DEVICE_PING_TASK_STACK 16384
#define DEVICE_PING_TASK_PRIORITY 6

typedef enum {
    DEVICE_PING_OK,
    DEVICE_PING_NO_IP,
    DEVICE_PING_INVALID_IP,
    DEVICE_PING_NO_WIFI,
    DEVICE_PING_NO_PIN,
    DEVICE_PING_UNREACHABLE,
    DEVICE_PING_RESTART_SENT,
    DEVICE_PING_RESTART_FAILED,
    DEVICE_PING_BUSY,
    DEVICE_PING_PAUSED,
} device_ping_status_t;

typedef struct {
    int device_index;
    device_ping_status_t status;
    uint32_t rtt_ms;
    int sent;
    int received;
    int loss_pct;
} device_ping_result_t;

/* Initialises the worker task. Call after settings_init()/wifi_app_start()
 * so the worker can gate on wifi_app_connected() and mqtt_mon_is_paused(). */
void device_ping_init(void);
/* Queues an ICMP echo ping for the given device. Snapshots ip/pin under the
 * settings lock; returns an immediate validation status (NO_IP, INVALID_IP,
 * NO_WIFI, NO_PIN, BUSY, PAUSED, or OK when queued). The final ping result
 * arrives via device_ping_poll_result(). */
device_ping_status_t device_ping_ping(int device_index);
/* Queues a TCP 1234 restart for the given device. Snapshots ip/pin under the
 * settings lock; returns an immediate validation status. The final result
 * arrives via device_ping_poll_result(). */
device_ping_status_t device_ping_restart(int device_index);
/* Non-blocking: if a worker result is ready, copies it into *out and
 * returns true (the result is consumed). Returns false if no result yet. */
bool device_ping_poll_result(device_ping_result_t *out);
/* Human-readable status text for a result status (for the toast/status line). */
const char *device_ping_status_text(device_ping_status_t status);
