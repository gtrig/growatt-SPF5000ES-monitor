/* NVS-backed settings storage: load, save, validate. */

#include "settings.h"

#include <stdio.h>
#include <string.h>
#include "nvs.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"

static display_settings_t s_cfg;
static SemaphoreHandle_t s_cfg_mutex;

void settings_take_lock(void)
{
    if (s_cfg_mutex) xSemaphoreTake(s_cfg_mutex, portMAX_DELAY);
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
    }
    memset(&s_cfg, 0, sizeof(s_cfg));
    s_cfg.mqtt_port = 1883;
    s_cfg.home_count = HOME_COUNT_DEFAULT;
    strncpy(s_cfg.devices[0].name, "Inverter 1", sizeof(s_cfg.devices[0].name) - 1);
    strncpy(s_cfg.devices[0].growatt, "growatt", sizeof(s_cfg.devices[0].growatt) - 1);
    strncpy(s_cfg.devices[0].jk, "jk-bms", sizeof(s_cfg.devices[0].jk) - 1);
    s_cfg.devices[0].enabled = true;

    nvs_handle_t h = 0;
    if (nvs_open("lcdmon", NVS_READONLY, &h) != ESP_OK) return;
    load_str(h, "wifi_ssid", s_cfg.wifi_ssid, sizeof(s_cfg.wifi_ssid));
    load_str(h, "wifi_pass", s_cfg.wifi_pass, sizeof(s_cfg.wifi_pass));
    load_str(h, "mqtt_host", s_cfg.mqtt_host, sizeof(s_cfg.mqtt_host));
    load_str(h, "mqtt_user", s_cfg.mqtt_user, sizeof(s_cfg.mqtt_user));
    load_str(h, "mqtt_pass", s_cfg.mqtt_pass, sizeof(s_cfg.mqtt_pass));
    int32_t port = 1883;
    if (nvs_get_i32(h, "mqtt_port", &port) == ESP_OK && port > 0) s_cfg.mqtt_port = port;
    uint8_t tls = 0;
    if (nvs_get_u8(h, "mqtt_tls", &tls) == ESP_OK) s_cfg.mqtt_tls = tls != 0;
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
        snprintf(key, sizeof(key), "d%d_en", i);
        uint8_t en = i == 0 ? 1 : 0;
        if (nvs_get_u8(h, key, &en) == ESP_OK) s_cfg.devices[i].enabled = en != 0;
        else if (i > 0) s_cfg.devices[i].enabled = false;
    }
    nvs_close(h);
}

/* Returns a pointer to the global settings. Only the LVGL task may
 * mutate this structure; other tasks read it and settings_save() snapshots
 * it under the settings mutex. Mutators in ui_setup.c take the mutex around
 * their writes, then release before calling settings_save(). */
display_settings_t *settings_get(void)
{
    return &s_cfg;
}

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
    if (nvs_open("lcdmon", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_str(h, "wifi_ssid", snapshot.wifi_ssid);
    nvs_set_str(h, "wifi_pass", snapshot.wifi_pass);
    nvs_set_str(h, "mqtt_host", snapshot.mqtt_host);
    nvs_set_str(h, "mqtt_user", snapshot.mqtt_user);
    nvs_set_str(h, "mqtt_pass", snapshot.mqtt_pass);
    nvs_set_i32(h, "mqtt_port", snapshot.mqtt_port);
    nvs_set_u8(h, "mqtt_tls", snapshot.mqtt_tls ? 1 : 0);
    nvs_set_i32(h, "home_count", home_count);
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
        snprintf(key, sizeof(key), "d%d_en", i);
        nvs_set_u8(h, key, snapshot.devices[i].enabled ? 1 : 0);
    }
    nvs_commit(h);
    nvs_close(h);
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
