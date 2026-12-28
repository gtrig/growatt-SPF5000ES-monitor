#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Initialises MQTT monitor state. MQTT connection failures are logged
 * (MQTT_EVENT_ERROR / DISCONNECTED / esp_mqtt_client_init/start failures)
 * in mqtt_mon.c so connectivity is diagnosable from serial logs. In
 * v1.1.10, init/start failures log free_internal/free_heap before and
 * after the call and back off 5 s -> 10 s -> 30 s instead of retrying
 * every 500 ms; poll() is a no-op until the backoff expires. */
void mqtt_mon_init(void);
/* Releases the client and resets all devices (called on settings save). */
void mqtt_mon_apply(void);
/* Starts the MQTT client if not already started, when Wi-Fi/host are configured. */
void mqtt_mon_poll(void);
/* Returns whether the MQTT client is currently connected. */
bool mqtt_mon_connected(void);
/* Returns the last MQTT error/status string. */
const char *mqtt_mon_error(void);
/* Sends a Growatt command via mqtt_mon_publish_cmd. */
bool mqtt_mon_send(int device_index, const char *leaf, const char *command);
/* Sends a JK-BMS command via mqtt_mon_publish_cmd. */
bool mqtt_mon_send_jk(int device_index, const char *leaf, const char *command);
/* Pauses MQTT polling and releases the client (used before OTA flash writes). */
void mqtt_mon_pause_polling(void);
/* Resumes MQTT polling (used after an aborted OTA upload). */
void mqtt_mon_resume_polling(void);
/* Returns whether MQTT polling is paused (OTA), so syslog and other
 * non-MQTT workers can defer delivery while flash is being written. */
bool mqtt_mon_is_paused(void);
/* Diagnostic counters for publish / disconnect activity, cumulative
 * since boot. Used for logging and diagnostics only. */
typedef struct {
    uint32_t publish_attempts;
    uint32_t publish_success;
    uint32_t publish_failed;
    uint32_t publish_dropped_disconnected;
    uint32_t disconnects;
    uint32_t errors;
    uint64_t last_connect_ms;
    uint64_t last_disconnect_ms;
} mqtt_mon_stats_t;
void mqtt_mon_get_stats(mqtt_mon_stats_t *out);
