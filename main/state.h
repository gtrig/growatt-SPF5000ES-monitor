#pragma once
#include "growatt_decode.h"
#include "growatt_modbus.h"
#include "jk_bms_ble.h"
#include "mqtt_client_app.h"
#include "settings.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define MAX_LOG_LINES 32

typedef struct {
    growatt_state_t growatt;
    modbus_client_t modbus;
    SemaphoreHandle_t mutex;
    char log_lines[MAX_LOG_LINES][128];
    uint32_t log_head;
    int log_count;
    jk_bms_ble_t jk_bms;
    mqtt_client_t mqtt_client;
    char mqtt_host[64];
    char mqtt_user[32];
    char mqtt_password[64];
    char mqtt_topic[64];        /* Growatt topic prefix (default "growatt") */
    char jk_bms_topic[64];      /* JK-BMS topic prefix (default "jk-bms") */
    bool mqtt_enabled;
    bool mqtt_connected;
    /* Wi-Fi STA settings (client mode). When wifi_enabled and ssid/password
     * are non-empty, the ESP joins that network as a client. Otherwise it
     * starts as AP (AP_SSID/AP_PASSWORD from config.h). */
    char wifi_ssid[64];
    char wifi_password[64];
    int wifi_channel;       /* AP channel when falling back */
    int wifi_max_sta;        /* AP max stations when falling back */
    bool wifi_enabled;       /* true = try STA; false = AP fallback */
    /* Runtime Wi-Fi mode (set by init_wifi) */
    char wifi_mode[8];       /* "AP" or "STA" */
    bool wifi_sta_connected;
    char wifi_sta_ip[16];
    /* Poll interval (persisted, default POLL_INTERVAL_MS) */
    uint32_t poll_interval_ms;
    /* Short name shown in the page header. Empty keeps the header as ESPGrowatt. */
    char device_id[32];
    /* Device PIN for state-changing HTTP, MQTT, and TCP commands. Empty until set. */
    char device_pin[32];
    /* Syslog (RFC 5424 UDP, v1.1.15). Runtime flag + host/port/tag/level,
     * persisted in NVS "settings"; compile-time gate is SYSLOG_ENABLED
     * in config.h. Never store credentials in these fields. */
    bool syslog_enabled;
    char syslog_host[64];
    int syslog_port;
    char syslog_tag[32];
    int syslog_level;
    /* Per-channel switches; syslog_level filters the debug channel only. */
    bool syslog_debug_enabled;
    bool syslog_device_enabled;
    int syslog_device_level;    /* 1..3 (INFO/WARN/ERROR) */
} app_state_t;

bool device_pin_is_set(void);
bool device_pin_matches(const char *pin);
bool device_pin_store(const char *pin);

extern app_state_t *g_state;

/* Polling control: set false to halt UART/Modbus activity (e.g. during OTA).
 * The polling task checks this every 100 ms and poll_once() refuses to run. */
extern volatile bool s_polling_enabled;
extern volatile bool s_poll_requested;

void polling_start(void);
void polling_stop(void);
/* Temporary UART pause for OTA and raw diagnostics. Does not write NVS. */
void polling_pause(void);
void polling_resume(void);
void polling_uart_begin(void);
void polling_uart_end(void);
void polling_request_once(void);
bool polling_is_enabled(void);
bool polling_is_paused(void);
uint64_t app_now_ms(void);

/* Queue a holding-register write for the polling task, which owns UART1.
 * Blocks until the write finishes or timeout_ms expires. */
bool inverter_write_holding(uint16_t addr, uint16_t value, uint32_t timeout_ms, modbus_result_t *result);
/* Queue a write and return immediately. Used by MQTT so the event task is not blocked. */
bool inverter_write_holding_async(uint16_t addr, uint16_t value);
/* True if a write is queued / in flight (s_write_pending under s_write_mutex).
 * Used by the Wi-Fi failsafe to avoid double-queueing. */
bool write_is_pending(void);
void inverter_write_service(void);

void app_state_init(void);
bool app_state_mutex_created(void);
void app_state_log(const char *fmt, ...);
void app_state_take_lock(void);
void app_state_give_lock(void);
