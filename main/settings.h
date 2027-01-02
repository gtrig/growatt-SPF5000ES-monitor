#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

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
    /* Per-channel switches; syslog_level filters the debug channel only. */
    bool syslog_debug_enabled;
    bool syslog_device_enabled;
    int syslog_device_level;    /* 1..3 (INFO/WARN/ERROR) */
} persisted_settings_t;

/* Boot diagnostics / panic persistence (separate NVS keys, not overwritten
 * by settings_save_*(). See boot_diag.h). */
void boot_diag_persist_boot_count(uint32_t boot_count);
uint32_t boot_diag_load_boot_count(void);
void boot_diag_persist_rollback_count(uint32_t rollback_count);
uint32_t boot_diag_load_rollback_count(void);
void boot_diag_persist_last_running(const char *partition, bool mark_valid_done);
void boot_diag_load_last_running(char *out, size_t out_size, bool *mark_valid_done);
void boot_diag_persist_health(bool health_ok, const char *reason, uint64_t last_mark_valid_ms);
void boot_diag_load_health(bool *health_ok, char *reason, size_t reason_size, uint64_t *last_mark_valid_ms);

void settings_load(void);
void settings_save_all(void);
void settings_save_mqtt(void);
void settings_save_polling(void);
void settings_save_jk_bms(void);
void settings_save_wifi(void);
void settings_save_device_id(void);
void settings_save_pin(void);
void settings_save_syslog(void);

/* Web UI preferences (keys "ui_favs", "ui_diag"), read and written only by
 * /ui_prefs and kept out of g_state. Favorites are comma-separated control
 * keys: a lowercase letter, then lowercase letters, digits or '-'. All
 * current controls together need about 600 bytes. */
#define UI_FAVS_MAX_LEN 1024
#define UI_FAVS_MAX_COUNT 128
#define UI_FAV_KEY_MAX 15
bool ui_favorites_valid(const char *list);
esp_err_t settings_load_ui_prefs(char *favorites, size_t size, bool *diagnostics);
/* NULL leaves a value alone; unchanged values are not rewritten. */
esp_err_t settings_save_ui_prefs(const char *favorites, const bool *diagnostics);
