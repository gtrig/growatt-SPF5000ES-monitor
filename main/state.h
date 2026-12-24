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
    int log_head;
    int log_count;
    jk_bms_ble_t jk_bms;
    mqtt_client_t mqtt_client;
    char mqtt_host[64];
    char mqtt_user[32];
    char mqtt_password[32];
    char mqtt_topic[64];        /* Growatt topic prefix (default "growatt") */
    char jk_bms_topic[64];      /* JK-BMS topic prefix (default "jk-bms") */
    bool mqtt_enabled;
    bool mqtt_connected;
    /* Persistent Wi-Fi AP settings (defaults from config.h) */
    char wifi_ssid[64];
    char wifi_password[32];
    int wifi_channel;
    int wifi_max_sta;
    bool wifi_enabled;
    /* Poll interval (persisted, default POLL_INTERVAL_MS) */
    uint32_t poll_interval_ms;
} app_state_t;

extern app_state_t *g_state;

/* Polling control: set false to halt UART/Modbus activity (e.g. during OTA).
 * The polling task checks this every 100 ms and poll_once() refuses to run. */
extern volatile bool s_polling_enabled;
extern volatile bool s_poll_requested;

void polling_start(void);
void polling_stop(void);
void polling_request_once(void);
bool polling_is_enabled(void);

void app_state_init(void);
void app_state_log(const char *fmt, ...);
void app_state_take_lock(void);
void app_state_give_lock(void);
