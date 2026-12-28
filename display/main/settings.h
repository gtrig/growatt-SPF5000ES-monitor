#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DISPLAY_MAX_DEVICES 4
#define DISPLAY_NAME_LEN 24
#define DISPLAY_PREFIX_LEN 32
#define DISPLAY_PIN_LEN 32
#define DISPLAY_IP_LEN 16

/* Home display count: how many devices to show per home page (1, 2, or 4).
 * The default shows all devices (4), preserving pre-1.1.0 layouts. */
#define HOME_COUNT_DEFAULT 4
#define HOME_COUNT_MIN 1
#define HOME_COUNT_MAX 4

typedef struct {
    char name[DISPLAY_NAME_LEN];
    char growatt[DISPLAY_PREFIX_LEN];
    char jk[DISPLAY_PREFIX_LEN];
    char pin[DISPLAY_PIN_LEN];
    /* IPv4 dotted-quad for ping / TCP 1234 restart. Empty means no IP
     * configured; only valid dotted-quads are accepted (see
     * settings_valid_ip()). */
    char ip[DISPLAY_IP_LEN];
    bool enabled;
} display_device_cfg_t;

typedef struct {
    char wifi_ssid[33];
    char wifi_pass[65];
    /* 1.3.1-rc5: last good AP BSSID ("xx:xx:..." hex string, empty = no
     * lock) and its channel (0 = no lock). Persisted in NVS "lcdmon"
     * (wifi_bssid / wifi_channel) so a reboot can restore the lock; the
     * runtime lock itself lives in wifi_app.c and is updated on GOT_IP. */
    char wifi_bssid[18];
    int wifi_channel;
    char mqtt_host[64];
    int mqtt_port;
    char mqtt_user[32];
    char mqtt_pass[64];
    bool mqtt_tls;
    /* Number of devices to show on one home page: 1, 2, or 4. */
    int home_count;
    /* Syslog (RFC 5424 UDP, v1.1.22): runtime config, defaults in
     * ui_common.h (SYSLOG_DEFAULT_*). Stored in NVS "lcdmon". */
    bool syslog_enabled;
    char syslog_host[64];
    int syslog_port;
    char syslog_tag[32];
    int syslog_level;
    display_device_cfg_t devices[DISPLAY_MAX_DEVICES];
} display_settings_t;

/* Loads settings from NVS (with defaults) into the global config. */
void boot_diag_persist_boot_count(uint32_t boot_count);
uint32_t boot_diag_load_boot_count(void);
void boot_diag_persist_rollback_count(uint32_t rollback_count);
uint32_t boot_diag_load_rollback_count(void);
void boot_diag_persist_last_running(const char *partition, bool mark_valid_done);
void boot_diag_load_last_running(char *out, size_t out_size, bool *mark_valid_done);
void boot_diag_persist_health(bool health_ok, const char *reason, uint64_t last_mark_valid_ms);
void boot_diag_load_health(bool *health_ok, char *reason, size_t reason_size, uint64_t *last_mark_valid_ms);

void settings_init(void);
/* Takes the settings mutex (no-op if not yet created). Only the LVGL
 * task may mutate settings_get(); non-LVGL tasks must use settings_save()
 * / settings_set_home_count() or read a snapshot under the lock. */
void settings_take_lock(void);
/* Releases the settings mutex. */
void settings_give_lock(void);
/* Returns a pointer to the global settings. */
display_settings_t *settings_get(void);
/* Writes all settings to NVS and commits. */
void settings_save(void);
/* 1.3.1-rc6: clear the persisted Wi-Fi BSSID/channel lock and commit it
 * immediately. Unlike clear_last_good()/settings_save()'s preserve-stored
 * fallback, this must write wifi_bssid="" / wifi_channel=0 so the next
 * boot does not restore a stale lock. Safe to call from non-LVGL tasks
 * (takes the lock, releases before NVS I/O). */
void settings_clear_wifi_lock(void);
/* Counts enabled devices with a Growatt prefix. */
int settings_enabled_count(void);
/* Returns the normalized home_count (1, 2, or 4; anything else -> default). */
int settings_home_count(void);
/* Sets home_count to a valid value (1, 2, or 4) and persists it to NVS.
 * Returns false if the value is not one of 1, 2, or 4. */
bool settings_set_home_count(int count);
/* Validates that enabled devices have names and unique Growatt/JK prefixes. */
bool settings_prefixes_unique(const display_settings_t *cfg, char *err, size_t err_len);
/* Returns true if ip is empty or a valid IPv4 dotted-quad (four octets
 * 0-255, decimal digits only, no leading zeros except the octet 0 itself).
 * Empty is allowed. */
bool settings_valid_ip(const char *ip);
