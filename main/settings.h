#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Persistent settings (NVS namespace "settings").
 * Survive reboot / power loss. Defaults are applied in app_state_init()
 * before settings_load() overwrites them with stored values. */
typedef struct {
    char wifi_ssid[64];
    char wifi_password[64];
    int wifi_channel;
    int wifi_max_sta;
    bool wifi_enabled;

    char mqtt_host[64];
    char mqtt_user[32];
    char mqtt_password[64];
    char mqtt_topic[64];
    int mqtt_port;
    bool mqtt_enabled;
    bool mqtt_use_tls;

    char jk_bms_mac[18];
    char jk_bms_topic[64];      /* JK-BMS MQTT topic prefix, default "jk-bms" */
    bool jk_bms_enabled;

    bool polling_enabled;
    uint32_t poll_interval_ms;
    char device_id[32];
    /* Syslog (RFC 5424 UDP, v1.1.15): runtime config, defaults in
     * config.h (SYSLOG_DEFAULT_*). Stored in g_state, not this struct. */
    bool syslog_enabled;
    char syslog_host[64];
    int syslog_port;
    char syslog_tag[32];
    int syslog_level;
} persisted_settings_t;

void settings_load(void);
void settings_save_all(void);
void settings_save_mqtt(void);
void settings_save_polling(void);
void settings_save_jk_bms(void);
void settings_save_wifi(void);
void settings_save_device_id(void);
void settings_save_pin(void);
void settings_save_syslog(void);
