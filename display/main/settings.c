/* NVS-backed settings storage: load, save, validate. */

#include "settings.h"
#include "syslog_client.h"
#include "ui_common.h"

#include <stdio.h>
#include <string.h>
#include "nvs.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"

static display_settings_t s_cfg;
static SemaphoreHandle_t s_cfg_mutex;

/* Boot diagnostics: separate keys in lcdmon, never overwritten by
 * settings_save(). Best-effort: failures are logged, boot continues. */
static uint32_t read_u32_key(const char *key, uint32_t fallback)
{
    nvs_handle_t handle = 0;
    if (nvs_open("lcdmon", NVS_READONLY, &handle) != ESP_OK) return fallback;
    uint32_t v = fallback;
    if (nvs_get_u32(handle, key, &v) != ESP_OK) v = fallback;
    nvs_close(handle);
    return v;
}
static void write_u32_key(const char *key, uint32_t value)
{
    nvs_handle_t handle = 0;
    if (nvs_open("lcdmon", NVS_READWRITE, &handle) != ESP_OK) return;
    nvs_set_u32(handle, key, value);
    nvs_commit(handle);
    nvs_close(handle);
}
void boot_diag_persist_boot_count(uint32_t boot_count) { write_u32_key("boot_count", boot_count); }
uint32_t boot_diag_load_boot_count(void) { return read_u32_key("boot_count", 0); }
void boot_diag_persist_rollback_count(uint32_t rollback_count) { write_u32_key("rollback_count", rollback_count); }
uint32_t boot_diag_load_rollback_count(void) { return read_u32_key("rollback_count", 0); }
void boot_diag_persist_last_running(const char *partition, bool mark_valid_done)
{
    if (!partition) return;
    nvs_handle_t handle = 0;
    if (nvs_open("lcdmon", NVS_READWRITE, &handle) != ESP_OK) return;
    nvs_set_str(handle, "last_running", partition);
    nvs_set_u8(handle, "last_mark_valid", mark_valid_done ? 1 : 0);
    nvs_commit(handle);
    nvs_close(handle);
}
void boot_diag_load_last_running(char *out, size_t out_size, bool *mark_valid_done)
{
    if (mark_valid_done) *mark_valid_done = false;
    if (!out || out_size == 0) return;
    nvs_handle_t handle = 0;
    if (nvs_open("lcdmon", NVS_READONLY, &handle) != ESP_OK) { out[0] = '\0'; return; }
    size_t len = 0;
    nvs_get_str(handle, "last_running", NULL, &len);
    if (len > 0 && nvs_get_str(handle, "last_running", out, &len) == ESP_OK) {
        out[len > out_size - 1 ? out_size - 1 : len] = '\0';
    } else {
        out[0] = '\0';
    }
    uint8_t mv = 0;
    if (nvs_get_u8(handle, "last_mark_valid", &mv) == ESP_OK && mark_valid_done) *mark_valid_done = (mv != 0);
    nvs_close(handle);
}
void boot_diag_persist_health(bool health_ok, const char *reason, uint64_t last_mark_valid_ms)
{
    nvs_handle_t handle = 0;
    if (nvs_open("lcdmon", NVS_READWRITE, &handle) != ESP_OK) return;
    nvs_set_u8(handle, "health_ok", health_ok ? 1 : 0);
    if (reason) nvs_set_str(handle, "health_reason", reason);
    nvs_set_u64(handle, "last_mark_valid_ms", last_mark_valid_ms);
    nvs_commit(handle);
    nvs_close(handle);
}
void boot_diag_load_health(bool *health_ok, char *reason, size_t reason_size, uint64_t *last_mark_valid_ms)
{
    if (health_ok) *health_ok = false;
    if (reason) reason[0] = '\0';
    if (last_mark_valid_ms) *last_mark_valid_ms = 0;
    nvs_handle_t handle = 0;
    if (nvs_open("lcdmon", NVS_READONLY, &handle) != ESP_OK) return;
    if (health_ok) {
        uint8_t v = 0;
        if (nvs_get_u8(handle, "health_ok", &v) == ESP_OK) *health_ok = (v != 0);
    }
    if (reason && reason_size > 0) {
        size_t len = 0;
        nvs_get_str(handle, "health_reason", NULL, &len);
        if (len > 0 && nvs_get_str(handle, "health_reason", reason, &len) == ESP_OK) {
            reason[len > reason_size - 1 ? reason_size - 1 : len] = '\0';
        }
    }
    if (last_mark_valid_ms) {
        uint64_t v = 0;
        if (nvs_get_u64(handle, "last_mark_valid_ms", &v) == ESP_OK) *last_mark_valid_ms = v;
    }
    nvs_close(handle);
}

/* Validates an IPv4 dotted-quad string: four decimal octets, each 0-255,
 * digits only, no leading zeros except the octet 0 itself. Empty is valid. */
bool settings_valid_ip(const char *ip)
{
    if (!ip) return false;
    if (ip[0] == '\0') return true;
    int octets = 0;
    size_t i = 0;
    while (ip[i]) {
        int value = 0;
        size_t start = i;
        while (ip[i] && ip[i] != '.') {
            if (ip[i] < '0' || ip[i] > '9') return false;
            value = value * 10 + (ip[i] - '0');
            if (value > 255) return false;
            i++;
        }
        if (i == start) return false; /* empty octet */
        if (i - start > 1 && ip[start] == '0') return false; /* leading zero */
        if (ip[i] == '.') {
            if (octets > 2) return false;
            octets++;
            i++;
        } else {
            return octets == 3;
        }
    }
    return false;
}

/* 1.3.1-rc1: bound the settings mutex wait to 2 s. POST /syslog_config
 * (httpd task) previously blocked indefinitely on portMAX_DELAY if the
 * LVGL task held the lock, starving HTTP. Callers that time out log and
 * proceed unlocked (the lock is only held for short strncpy snapshots);
 * a timeout does not corrupt settings because settings_save() snapshots
 * under the same timeout. */
#define SETTINGS_LOCK_TIMEOUT_MS 2000
void settings_take_lock(void)
{
    if (s_cfg_mutex && xSemaphoreTake(s_cfg_mutex, pdMS_TO_TICKS(SETTINGS_LOCK_TIMEOUT_MS)) != pdPASS) {
        ESP_LOGW("settings", "settings_take_lock timed out after %d ms", (int)SETTINGS_LOCK_TIMEOUT_MS);
        syslog_client_warn("settings_take_lock timed out after %d ms", (int)SETTINGS_LOCK_TIMEOUT_MS);
    }
}

void settings_give_lock(void)
{
    if (s_cfg_mutex) xSemaphoreGive(s_cfg_mutex);
}

/* Loads a string key from NVS into dst (leaves dst untouched on failure).
 * Mirrors main/settings.c: probes length first, then truncates into a
 * 128-byte scratch buffer if the stored value exceeds dst_len. */
static void load_str(nvs_handle_t h, const char *key, char *dst, size_t dst_len)
{
    if (dst_len == 0) return;
    size_t len = 0;
    if (nvs_get_str(h, key, NULL, &len) != ESP_OK || len == 0) return;
    if (len > dst_len) {
        char stored[128];
        size_t stored_len = sizeof(stored);
        if (nvs_get_str(h, key, stored, &stored_len) != ESP_OK) return;
        memcpy(dst, stored, dst_len - 1);
        dst[dst_len - 1] = '\0';
        return;
    }
    nvs_get_str(h, key, dst, &len);
    dst[dst_len - 1] = '\0';
}

/* Loads settings from NVS (with defaults) into the global config. */
void settings_init(void)
{
    s_cfg_mutex = xSemaphoreCreateMutex();
    if (!s_cfg_mutex) {
        ESP_LOGE("settings", "Failed to create settings mutex");
        syslog_client_error("Failed to create settings mutex");
    }
    memset(&s_cfg, 0, sizeof(s_cfg));
    s_cfg.mqtt_port = 1883;
    s_cfg.home_count = HOME_COUNT_DEFAULT;
    /* Syslog defaults (v1.1.22): enabled when SYSLOG_ENABLED, host/port/tag/
     * level from ui_common.h; NVS overwrites below. */
    s_cfg.syslog_enabled = SYSLOG_ENABLED ? true : false;
    strncpy(s_cfg.syslog_host, SYSLOG_DEFAULT_HOST, sizeof(s_cfg.syslog_host) - 1);
    s_cfg.syslog_host[sizeof(s_cfg.syslog_host) - 1] = '\0';
    s_cfg.syslog_port = SYSLOG_DEFAULT_PORT;
    strncpy(s_cfg.syslog_tag, SYSLOG_DEFAULT_TAG, sizeof(s_cfg.syslog_tag) - 1);
    s_cfg.syslog_tag[sizeof(s_cfg.syslog_tag) - 1] = '\0';
    s_cfg.syslog_level = SYSLOG_DEFAULT_LEVEL;
    strncpy(s_cfg.devices[0].name, "Inverter 1", sizeof(s_cfg.devices[0].name) - 1);
    strncpy(s_cfg.devices[0].growatt, "growatt", sizeof(s_cfg.devices[0].growatt) - 1);
    strncpy(s_cfg.devices[0].jk, "jk-bms", sizeof(s_cfg.devices[0].jk) - 1);
    s_cfg.devices[0].enabled = true;

    nvs_handle_t h = 0;
    if (nvs_open("lcdmon", NVS_READONLY, &h) != ESP_OK) return;
    load_str(h, "wifi_ssid", s_cfg.wifi_ssid, sizeof(s_cfg.wifi_ssid));
    load_str(h, "wifi_pass", s_cfg.wifi_pass, sizeof(s_cfg.wifi_pass));
    /* 1.3.1-rc5: restore the last good BSSID/channel lock (if stored). */
    load_str(h, "wifi_bssid", s_cfg.wifi_bssid, sizeof(s_cfg.wifi_bssid));
    int32_t stored_channel = 0;
    if (nvs_get_i32(h, "wifi_channel", &stored_channel) == ESP_OK && stored_channel > 0)
        s_cfg.wifi_channel = (int)stored_channel;
    load_str(h, "mqtt_host", s_cfg.mqtt_host, sizeof(s_cfg.mqtt_host));
    load_str(h, "mqtt_user", s_cfg.mqtt_user, sizeof(s_cfg.mqtt_user));
    load_str(h, "mqtt_pass", s_cfg.mqtt_pass, sizeof(s_cfg.mqtt_pass));
    int32_t port = 1883;
    if (nvs_get_i32(h, "mqtt_port", &port) == ESP_OK && port > 0) s_cfg.mqtt_port = port;
    uint8_t tls = 0;
    if (nvs_get_u8(h, "mqtt_tls", &tls) == ESP_OK) s_cfg.mqtt_tls = tls != 0;
    /* Syslog (v1.1.22): defaults when SYSLOG_ENABLED is on, forced off
     * when the compile-time flag is 0. */
    uint8_t syslog_en = SYSLOG_ENABLED ? 1 : 0;
    if (nvs_get_u8(h, "syslog_enabled", &syslog_en) == ESP_OK) s_cfg.syslog_enabled = SYSLOG_ENABLED && (syslog_en != 0);
    load_str(h, "syslog_host", s_cfg.syslog_host, sizeof(s_cfg.syslog_host));
    bool syslog_host_migrated = false;
    if (!s_cfg.syslog_host[0]) {
        strncpy(s_cfg.syslog_host, SYSLOG_DEFAULT_HOST, sizeof(s_cfg.syslog_host) - 1);
        s_cfg.syslog_host[sizeof(s_cfg.syslog_host) - 1] = '\0';
    } else if (strcmp(s_cfg.syslog_host, SYSLOG_LEGACY_DEFAULT_HOST) == 0) {
        /* v1.2.2 migration: devices that stored the pre-v1.2.2 default
         * host get the new default. Custom hosts are untouched. */
        strncpy(s_cfg.syslog_host, SYSLOG_DEFAULT_HOST, sizeof(s_cfg.syslog_host) - 1);
        s_cfg.syslog_host[sizeof(s_cfg.syslog_host) - 1] = '\0';
        syslog_host_migrated = true;
    }
    int32_t syslog_port = SYSLOG_DEFAULT_PORT;
    if (nvs_get_i32(h, "syslog_port", &syslog_port) == ESP_OK && syslog_port > 0 && syslog_port <= 65535) s_cfg.syslog_port = syslog_port;
    load_str(h, "syslog_tag", s_cfg.syslog_tag, sizeof(s_cfg.syslog_tag));
    if (!s_cfg.syslog_tag[0]) strncpy(s_cfg.syslog_tag, SYSLOG_DEFAULT_TAG, sizeof(s_cfg.syslog_tag) - 1);
    int32_t syslog_level = SYSLOG_DEFAULT_LEVEL;
    if (nvs_get_i32(h, "syslog_level", &syslog_level) == ESP_OK && syslog_level >= 0 && syslog_level <= 3) s_cfg.syslog_level = syslog_level;
    int32_t home_count = HOME_COUNT_DEFAULT;
    if (nvs_get_i32(h, "home_count", &home_count) == ESP_OK) {
        s_cfg.home_count = (home_count == 1 || home_count == 2 || home_count == 4)
            ? (int)home_count : HOME_COUNT_DEFAULT;
    }
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        char key[16];
        snprintf(key, sizeof(key), "d%d_name", i);
        load_str(h, key, s_cfg.devices[i].name, sizeof(s_cfg.devices[i].name));
        snprintf(key, sizeof(key), "d%d_g", i);
        load_str(h, key, s_cfg.devices[i].growatt, sizeof(s_cfg.devices[i].growatt));
        snprintf(key, sizeof(key), "d%d_jk", i);
        load_str(h, key, s_cfg.devices[i].jk, sizeof(s_cfg.devices[i].jk));
        snprintf(key, sizeof(key), "d%d_pin", i);
        load_str(h, key, s_cfg.devices[i].pin, sizeof(s_cfg.devices[i].pin));
        snprintf(key, sizeof(key), "d%d_ip", i);
        load_str(h, key, s_cfg.devices[i].ip, sizeof(s_cfg.devices[i].ip));
        if (s_cfg.devices[i].ip[0] && !settings_valid_ip(s_cfg.devices[i].ip)) {
            ESP_LOGW("settings", "Ignoring invalid stored ip %s for device %d", s_cfg.devices[i].ip, i);
            s_cfg.devices[i].ip[0] = '\0';
        }
        snprintf(key, sizeof(key), "d%d_en", i);
        uint8_t en = i == 0 ? 1 : 0;
        if (nvs_get_u8(h, key, &en) == ESP_OK) s_cfg.devices[i].enabled = en != 0;
        else if (i > 0) s_cfg.devices[i].enabled = false;
    }
    nvs_close(h);
    if (syslog_host_migrated) {
        ESP_LOGW("settings", "Migrated stored syslog host %s -> %s (v1.2.2 default)",
                 SYSLOG_LEGACY_DEFAULT_HOST, SYSLOG_DEFAULT_HOST);
        syslog_client_warn("Migrated stored syslog host to %s", SYSLOG_DEFAULT_HOST);
        /* Persist the migrated host so the next boot uses it, not the
         * legacy value still in NVS. settings_save() snapshots s_cfg
         * under the settings mutex and writes all settings. */
        settings_save();
    }
}

/* Returns a pointer to the global settings. Only the LVGL task may
 * mutate this structure; other tasks read it and settings_save() snapshots
 * it under the settings mutex. Mutators in ui_setup.c take the mutex around
 * their writes, then release before calling settings_save(). */
display_settings_t *settings_get(void)
{
    return &s_cfg;
}

/* 1.3.1-rc6: set by settings_clear_wifi_lock() to bypass the preserve-stored
 * BSSID fallback in the next settings_save(). Cleared after the save. */
static bool s_wifi_lock_clear_pending = false;

/* Writes all settings to NVS and commits. Takes the settings mutex,
 * snapshots s_cfg, then releases before NVS I/O, so LVGL mutations are
 * not clobbered while a save is in flight. Callers must not hold the
 * lock when calling settings_save(). */
void settings_save(void)
{
    display_settings_t snapshot;
    settings_take_lock();
    memcpy(&snapshot, &s_cfg, sizeof(snapshot));
    int home_count = snapshot.home_count;
    if (home_count != 1 && home_count != 2 && home_count != 4) home_count = HOME_COUNT_DEFAULT;
    settings_give_lock();
    nvs_handle_t h = 0;
    if (nvs_open("lcdmon", NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGW("settings", "settings_save: nvs_open failed");
        syslog_client_warn("settings_save: nvs_open failed");
        return;
    }
    /* 1.3.1-rc4: guard against empty wifi_ssid/wifi_pass overwriting a
     * stored value (e.g. join_wifi on reselect with an unentered
     * password, or an unrelated save after a UI state reset). Preserve
     * the previously stored credential when the snapshot is empty. */
    char stored_ssid[33] = {0};
    char stored_pass[65] = {0};
    if (!snapshot.wifi_ssid[0]) {
        load_str(h, "wifi_ssid", stored_ssid, sizeof(stored_ssid));
        if (stored_ssid[0]) {
            strncpy(snapshot.wifi_ssid, stored_ssid, sizeof(snapshot.wifi_ssid) - 1);
            snapshot.wifi_ssid[sizeof(snapshot.wifi_ssid) - 1] = '\0';
            ESP_LOGI("settings", "settings_save: preserving stored wifi_ssid '%s' (snapshot empty)", snapshot.wifi_ssid);
            syslog_client_info("settings_save: preserving stored wifi_ssid '%s' (snapshot empty)", snapshot.wifi_ssid);
        }
    }
    if (!snapshot.wifi_pass[0]) {
        load_str(h, "wifi_pass", stored_pass, sizeof(stored_pass));
        if (stored_pass[0]) {
            strncpy(snapshot.wifi_pass, stored_pass, sizeof(snapshot.wifi_pass) - 1);
            snapshot.wifi_pass[sizeof(snapshot.wifi_pass) - 1] = '\0';
            ESP_LOGI("settings", "settings_save: preserving stored wifi_pass (len=%d, snapshot empty)", (int)strlen(snapshot.wifi_pass));
            syslog_client_info("settings_save: preserving stored wifi_pass (len=%d, snapshot empty)", (int)strlen(snapshot.wifi_pass));
        }
    }
    /* 1.3.1-rc5: preserve the last good BSSID/channel lock when the
     * snapshot has no BSSID (e.g. an unrelated save after a UI reset),
     * but only if the SSID is the same as the stored one — a new SSID
     * must clear the stale lock. */
    if (!s_wifi_lock_clear_pending && !snapshot.wifi_bssid[0] && snapshot.wifi_ssid[0] && stored_ssid[0]
        && strcmp(snapshot.wifi_ssid, stored_ssid) == 0) {
        char stored_bssid[18] = {0};
        load_str(h, "wifi_bssid", stored_bssid, sizeof(stored_bssid));
        if (stored_bssid[0]) {
            strncpy(snapshot.wifi_bssid, stored_bssid, sizeof(snapshot.wifi_bssid) - 1);
            snapshot.wifi_bssid[sizeof(snapshot.wifi_bssid) - 1] = '\0';
            int32_t stored_chan = 0;
            if (nvs_get_i32(h, "wifi_channel", &stored_chan) == ESP_OK && stored_chan > 0)
                snapshot.wifi_channel = (int)stored_chan;
            ESP_LOGI("settings", "settings_save: preserving stored wifi_bssid '%s' channel=%d (snapshot empty)",
                     snapshot.wifi_bssid, snapshot.wifi_channel);
            syslog_client_info("settings_save: preserving stored wifi_bssid '%s' channel=%d (snapshot empty)",
                               snapshot.wifi_bssid, snapshot.wifi_channel);
        }
    }
    nvs_set_str(h, "wifi_ssid", snapshot.wifi_ssid);
    nvs_set_str(h, "wifi_pass", snapshot.wifi_pass);
    nvs_set_str(h, "wifi_bssid", snapshot.wifi_bssid);
    nvs_set_i32(h, "wifi_channel", snapshot.wifi_channel > 0 ? snapshot.wifi_channel : 0);
    nvs_set_str(h, "mqtt_host", snapshot.mqtt_host);
    nvs_set_str(h, "mqtt_user", snapshot.mqtt_user);
    nvs_set_str(h, "mqtt_pass", snapshot.mqtt_pass);
    nvs_set_i32(h, "mqtt_port", snapshot.mqtt_port);
    nvs_set_u8(h, "mqtt_tls", snapshot.mqtt_tls ? 1 : 0);
    nvs_set_i32(h, "home_count", home_count);
    nvs_set_u8(h, "syslog_enabled", snapshot.syslog_enabled ? 1 : 0);
    nvs_set_str(h, "syslog_host", snapshot.syslog_host);
    nvs_set_i32(h, "syslog_port", snapshot.syslog_port);
    nvs_set_str(h, "syslog_tag", snapshot.syslog_tag);
    nvs_set_i32(h, "syslog_level", snapshot.syslog_level);
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        char key[16];
        snprintf(key, sizeof(key), "d%d_name", i);
        nvs_set_str(h, key, snapshot.devices[i].name);
        snprintf(key, sizeof(key), "d%d_g", i);
        nvs_set_str(h, key, snapshot.devices[i].growatt);
        snprintf(key, sizeof(key), "d%d_jk", i);
        nvs_set_str(h, key, snapshot.devices[i].jk);
        snprintf(key, sizeof(key), "d%d_pin", i);
        nvs_set_str(h, key, snapshot.devices[i].pin);
        snprintf(key, sizeof(key), "d%d_ip", i);
        nvs_set_str(h, key, snapshot.devices[i].ip);
        snprintf(key, sizeof(key), "d%d_en", i);
        nvs_set_u8(h, key, snapshot.devices[i].enabled ? 1 : 0);
    }
    esp_err_t commit_err = nvs_commit(h);
    nvs_close(h);
    if (commit_err != ESP_OK) {
        ESP_LOGW("settings", "settings_save: nvs_commit failed err=%d (%s) wifi_ssid=%s",
                 (int)commit_err, esp_err_to_name(commit_err), snapshot.wifi_ssid);
        syslog_client_warn("settings_save: nvs_commit failed err=%d (%s) wifi_ssid=%s",
                           (int)commit_err, esp_err_to_name(commit_err), snapshot.wifi_ssid);
    } else {
        ESP_LOGI("settings", "settings_save: committed wifi_ssid=%s wifi_pass_len=%d",
                 snapshot.wifi_ssid, (int)strlen(snapshot.wifi_pass));
        syslog_client_info("settings_save: committed wifi_ssid=%s wifi_pass_len=%d",
                           snapshot.wifi_ssid, (int)strlen(snapshot.wifi_pass));
    }
    s_wifi_lock_clear_pending = false;
}

/* 1.3.1-rc6: clear the persisted Wi-Fi BSSID/channel lock and commit it
 * immediately. Unlike clear_last_good()/settings_save()'s preserve-stored
 * fallback, this must write wifi_bssid="" / wifi_channel=0 so the next
 * boot does not restore a stale lock. Safe to call from non-LVGL tasks
 * (takes the lock, releases before NVS I/O). */
void settings_clear_wifi_lock(void)
{
    settings_take_lock();
    s_cfg.wifi_bssid[0] = '\0';
    s_cfg.wifi_channel = 0;
    settings_give_lock();
    s_wifi_lock_clear_pending = true;
    settings_save();
}

/* Counts enabled devices with a Growatt prefix. */
int settings_enabled_count(void)
{
    int n = 0;
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        if (s_cfg.devices[i].enabled && s_cfg.devices[i].growatt[0]) n++;
    }
    return n;
}

/* Returns the normalized home_count (1, 2, or 4; anything else -> default). */
int settings_home_count(void)
{
    if (s_cfg.home_count == 1 || s_cfg.home_count == 2 || s_cfg.home_count == 4)
        return s_cfg.home_count;
    return HOME_COUNT_DEFAULT;
}

/* Sets home_count to a valid value (1, 2, or 4) and persists it to NVS.
 * Returns false if the value is not one of 1, 2, or 4. */
bool settings_set_home_count(int count)
{
    if (count != 1 && count != 2 && count != 4) return false;
    settings_take_lock();
    s_cfg.home_count = count;
    settings_give_lock();
    settings_save();
    return true;
}

/* Validates that enabled devices have names and unique Growatt/JK prefixes. */
bool settings_prefixes_unique(const display_settings_t *cfg, char *err, size_t err_len)
{
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        if (!cfg->devices[i].enabled) continue;
        if (!cfg->devices[i].name[0] || !cfg->devices[i].growatt[0]) {
            snprintf(err, err_len, "Each enabled device needs a name and Growatt prefix.");
            return false;
        }
        for (int j = i + 1; j < DISPLAY_MAX_DEVICES; j++) {
            if (!cfg->devices[j].enabled) continue;
            if (strcmp(cfg->devices[i].growatt, cfg->devices[j].growatt) == 0) {
                snprintf(err, err_len, "Growatt prefix '%s' is used twice.", cfg->devices[i].growatt);
                return false;
            }
            if (cfg->devices[i].jk[0] && strcmp(cfg->devices[i].jk, cfg->devices[j].jk) == 0) {
                snprintf(err, err_len, "JK-BMS prefix '%s' is used twice.", cfg->devices[i].jk);
                return false;
            }
        }
    }
    err[0] = '\0';
    return true;
}
