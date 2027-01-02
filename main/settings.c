#include "settings.h"
#include "mqtt_client_app.h"
#include "syslog_client.h"
#include "state.h"
#include "config.h"
#include "nvs.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "settings";
static const char *NS = "settings";

static void settings_get_str(nvs_handle_t handle, const char *key, char *dst, size_t dst_size)
{
    size_t len = 0;
    if (dst_size == 0) return;
    if (nvs_get_str(handle, key, NULL, &len) != ESP_OK || len == 0) {
        return;
    }
    if (len > dst_size) {
        /* Keep as much of the stored value as the destination can hold. */
        char stored[128];
        size_t stored_len = sizeof(stored);
        if (nvs_get_str(handle, key, stored, &stored_len) != ESP_OK) return;
        memcpy(dst, stored, dst_size - 1);
        dst[dst_size - 1] = '\0';
        return;
    }
    nvs_get_str(handle, key, dst, &len);
    dst[dst_size - 1] = '\0';
}

static void settings_set_str(nvs_handle_t handle, const char *key, const char *value)
{
    if (value) nvs_set_str(handle, key, value);
}

static void settings_get_i32(nvs_handle_t handle, const char *key, int *out, int fallback)
{
    int32_t v = fallback;
    if (nvs_get_i32(handle, key, &v) == ESP_OK) *out = (int)v;
}

static void settings_get_u32(nvs_handle_t handle, const char *key, uint32_t *out, uint32_t fallback)
{
    uint32_t v = fallback;
    if (nvs_get_u32(handle, key, &v) == ESP_OK) *out = v;
}

static void settings_get_u8(nvs_handle_t handle, const char *key, uint8_t *out, uint8_t fallback)
{
    uint8_t v = fallback;
    if (nvs_get_u8(handle, key, &v) == ESP_OK) *out = v;
}

void settings_load(void)
{
    if (!g_state) return;
    nvs_handle_t handle = 0;
    if (nvs_open(NS, NVS_READONLY, &handle) != ESP_OK) {
        ESP_LOGW(TAG, "NVS open failed, using defaults");
        syslog_client_warn("NVS open failed, using defaults");
        return;
    }
    settings_get_str(handle, "wifi_ssid", g_state->wifi_ssid, sizeof(g_state->wifi_ssid));
    settings_get_str(handle, "wifi_password", g_state->wifi_password, sizeof(g_state->wifi_password));
    settings_get_i32(handle, "wifi_channel", &g_state->wifi_channel, AP_CHANNEL);
    settings_get_i32(handle, "wifi_max_sta", &g_state->wifi_max_sta, AP_MAX_STA);
    uint8_t wifi_en = 0;
    settings_get_u8(handle, "wifi_enabled", &wifi_en, 0);
    g_state->wifi_enabled = (wifi_en != 0);
    /* Legacy AP SSID stored by old firmware: treat as no STA config, fall back to AP. */
    if (g_state->wifi_ssid[0] && strcmp(g_state->wifi_ssid, AP_SSID) == 0) {
        g_state->wifi_ssid[0] = '\0';
        g_state->wifi_password[0] = '\0';
        g_state->wifi_enabled = false;
    }

    settings_get_str(handle, "mqtt_host", g_state->mqtt_host, sizeof(g_state->mqtt_host));
    settings_get_str(handle, "mqtt_user", g_state->mqtt_user, sizeof(g_state->mqtt_user));
    settings_get_str(handle, "mqtt_password", g_state->mqtt_password, sizeof(g_state->mqtt_password));
    settings_get_str(handle, "mqtt_topic", g_state->mqtt_topic, sizeof(g_state->mqtt_topic));
    if (!g_state->mqtt_topic[0]) strncpy(g_state->mqtt_topic, "growatt", sizeof(g_state->mqtt_topic) - 1);
    settings_get_i32(handle, "mqtt_port", &g_state->mqtt_client.port, 1883);
    uint8_t mqtt_en = 0;
    settings_get_u8(handle, "mqtt_enabled", &mqtt_en, 0);
    g_state->mqtt_enabled = (mqtt_en != 0);
    g_state->mqtt_client.enabled = g_state->mqtt_enabled;
    uint8_t tls = 0;
    settings_get_u8(handle, "mqtt_use_tls", &tls, 0);
    g_state->mqtt_client.use_tls = (tls != 0);

    settings_get_str(handle, "jk_bms_mac", g_state->jk_bms.mac, sizeof(g_state->jk_bms.mac));
    settings_get_str(handle, "jk_bms_topic", g_state->jk_bms_topic, sizeof(g_state->jk_bms_topic));
    if (!g_state->jk_bms_topic[0]) strncpy(g_state->jk_bms_topic, "jk-bms", sizeof(g_state->jk_bms_topic) - 1);
    /* Sync the live mqtt_client struct from the loaded g_state so a boot
     * start uses the persisted host/user/password/topic_base/jk_topic_base
     * instead of the pre-load defaults left by mqtt_client_init. */
    strncpy(g_state->mqtt_client.host, g_state->mqtt_host, sizeof(g_state->mqtt_client.host) - 1);
    g_state->mqtt_client.host[sizeof(g_state->mqtt_client.host) - 1] = '\0';
    strncpy(g_state->mqtt_client.user, g_state->mqtt_user, sizeof(g_state->mqtt_client.user) - 1);
    g_state->mqtt_client.user[sizeof(g_state->mqtt_client.user) - 1] = '\0';
    strncpy(g_state->mqtt_client.password, g_state->mqtt_password, sizeof(g_state->mqtt_client.password) - 1);
    g_state->mqtt_client.password[sizeof(g_state->mqtt_client.password) - 1] = '\0';
    strncpy(g_state->mqtt_client.topic_base, g_state->mqtt_topic, sizeof(g_state->mqtt_client.topic_base) - 1);
    g_state->mqtt_client.topic_base[sizeof(g_state->mqtt_client.topic_base) - 1] = '\0';
    strncpy(g_state->mqtt_client.jk_topic_base, g_state->jk_bms_topic, sizeof(g_state->mqtt_client.jk_topic_base) - 1);
    g_state->mqtt_client.jk_topic_base[sizeof(g_state->mqtt_client.jk_topic_base) - 1] = '\0';
    uint8_t jk_en = 1;
    settings_get_u8(handle, "jk_bms_enabled", &jk_en, 1);
    g_state->jk_bms.enabled = (jk_en != 0);

    uint8_t poll_en = 1;
    settings_get_u8(handle, "polling_enabled", &poll_en, 1);
    s_polling_enabled = (poll_en != 0);
    uint32_t interval = POLL_INTERVAL_MS;
    settings_get_u32(handle, "poll_interval_ms", &interval, POLL_INTERVAL_MS);
    if (interval < 2000) interval = 2000;
    if (interval > 60000) interval = 60000;
    g_state->poll_interval_ms = interval;
    settings_get_str(handle, "device_id", g_state->device_id, sizeof(g_state->device_id));
    settings_get_str(handle, "device_pin", g_state->device_pin, sizeof(g_state->device_pin));
    /* Syslog (v1.1.15): defaults when SYSLOG_ENABLED is on, forced off
     * when the compile-time flag is 0. */
    uint8_t syslog_en = SYSLOG_ENABLED ? 1 : 0;
    settings_get_u8(handle, "syslog_enabled", &syslog_en, SYSLOG_ENABLED ? 1 : 0);
    g_state->syslog_enabled = (SYSLOG_ENABLED && syslog_en != 0);
    settings_get_str(handle, "syslog_host", g_state->syslog_host, sizeof(g_state->syslog_host));
    bool syslog_host_migrated = false;
    if (!g_state->syslog_host[0]) {
        strncpy(g_state->syslog_host, SYSLOG_DEFAULT_HOST, sizeof(g_state->syslog_host) - 1);
        g_state->syslog_host[sizeof(g_state->syslog_host) - 1] = '\0';
    } else if (strcmp(g_state->syslog_host, SYSLOG_LEGACY_DEFAULT_HOST) == 0) {
        /* v1.2.2 migration: devices that stored the pre-v1.2.2 default
         * host get the new default. Custom hosts are untouched. */
        strncpy(g_state->syslog_host, SYSLOG_DEFAULT_HOST, sizeof(g_state->syslog_host) - 1);
        g_state->syslog_host[sizeof(g_state->syslog_host) - 1] = '\0';
        syslog_host_migrated = true;
    }
    settings_get_i32(handle, "syslog_port", &g_state->syslog_port, SYSLOG_DEFAULT_PORT);
    if (g_state->syslog_port <= 0 || g_state->syslog_port > 65535) g_state->syslog_port = SYSLOG_DEFAULT_PORT;
    settings_get_str(handle, "syslog_tag", g_state->syslog_tag, sizeof(g_state->syslog_tag));
    if (!g_state->syslog_tag[0]) strncpy(g_state->syslog_tag, SYSLOG_DEFAULT_TAG, sizeof(g_state->syslog_tag) - 1);
    settings_get_i32(handle, "syslog_level", &g_state->syslog_level, SYSLOG_DEFAULT_LEVEL);
    if (g_state->syslog_level < 0 || g_state->syslog_level > 3) g_state->syslog_level = SYSLOG_DEFAULT_LEVEL;
    uint8_t syslog_dbg = SYSLOG_DEFAULT_DEBUG_ENABLED;
    settings_get_u8(handle, "syslog_dbg", &syslog_dbg, SYSLOG_DEFAULT_DEBUG_ENABLED);
    g_state->syslog_debug_enabled = (syslog_dbg != 0);
    uint8_t syslog_dev = SYSLOG_DEFAULT_DEVICE_ENABLED;
    settings_get_u8(handle, "syslog_dev", &syslog_dev, SYSLOG_DEFAULT_DEVICE_ENABLED);
    g_state->syslog_device_enabled = (syslog_dev != 0);
    settings_get_i32(handle, "syslog_dlvl", &g_state->syslog_device_level, SYSLOG_DEFAULT_DEVICE_LEVEL);
    if (g_state->syslog_device_level < 1) g_state->syslog_device_level = 1;
    if (g_state->syslog_device_level > 3) g_state->syslog_device_level = 3;
    /* Warn, do not auto-rename: bare defaults (growatt/jk-bms) are kept for
     * backward compatibility with existing .231/.232 subscribers. */
    mqtt_log_topic_prefix_warning(g_state->mqtt_topic, g_state->jk_bms_topic);
    if (mqtt_password_is_default(g_state->mqtt_password))
        ESP_LOGW(TAG, "Loaded MQTT password is the insecure default (test1234); change it on first setup");

    nvs_close(handle);
    if (syslog_host_migrated) {
        ESP_LOGW(TAG, "Migrated stored syslog host %s -> %s (v1.2.2 default)",
                 SYSLOG_LEGACY_DEFAULT_HOST, SYSLOG_DEFAULT_HOST);
        syslog_client_warn("Migrated stored syslog host to %s", SYSLOG_DEFAULT_HOST);
        /* Persist the migrated host so the next boot uses it, not the
         * legacy value still in NVS. settings_save_syslog() snapshots
         * the loaded g_state under the app_state lock, so only call it
         * once the mutex exists (app_state_init() creates it before
         * settings_load(), mirroring the display settings_init()).
         * Custom hosts are untouched (see the migration branch above). */
        if (app_state_mutex_created()) {
            settings_save_syslog();
        } else {
            ESP_LOGW(TAG, "Skipping syslog host migration persist: app_state mutex not created");
        }
    }
    ESP_LOGI(TAG, "Loaded settings: wifi=%s mqtt=%s/%s port=%d enabled=%d jk_mac=%s enabled=%d polling=%d interval=%u device=%s",
             g_state->wifi_ssid[0] ? g_state->wifi_ssid : "(default)",
             g_state->mqtt_host[0] ? g_state->mqtt_host : "(default)",
             g_state->mqtt_topic[0] ? g_state->mqtt_topic : "(default)",
             g_state->mqtt_client.port, g_state->mqtt_enabled,
             g_state->jk_bms.mac[0] ? g_state->jk_bms.mac : "(none)",
             g_state->jk_bms.enabled, s_polling_enabled, g_state->poll_interval_ms,
             g_state->device_id[0] ? g_state->device_id : "(none)");
    /* No Wi-Fi/MQTT passwords or device PIN in syslog (host/topic only). */
    syslog_client_info("Loaded settings: wifi=%s mqtt=%s/%s port=%d enabled=%d jk_mac=%s enabled=%d polling=%d interval=%u device=%s",
                       g_state->wifi_ssid[0] ? g_state->wifi_ssid : "(default)",
                       g_state->mqtt_host[0] ? g_state->mqtt_host : "(default)",
                       g_state->mqtt_topic[0] ? g_state->mqtt_topic : "(default)",
                       g_state->mqtt_client.port, g_state->mqtt_enabled,
                       g_state->jk_bms.mac[0] ? g_state->jk_bms.mac : "(none)",
                       g_state->jk_bms.enabled, s_polling_enabled, g_state->poll_interval_ms,
                       g_state->device_id[0] ? g_state->device_id : "(none)");
}

static void settings_save_internal(void)
{
    if (!g_state) return;
    /* Snapshot g_state under app_state_lock, then release before NVS I/O.
     * Callers that mutate g_state must release the lock before calling
     * settings_save_*(), so save takes the lock itself and never deadlocks. */
    app_state_t snapshot;
    bool polling_enabled;
    app_state_take_lock();
    memcpy(&snapshot, g_state, sizeof(snapshot));
    polling_enabled = s_polling_enabled;
    app_state_give_lock();
    nvs_handle_t handle = 0;
    if (nvs_open(NS, NVS_READWRITE, &handle) != ESP_OK) {
        ESP_LOGE(TAG, "NVS open (write) failed");
        syslog_client_error("NVS open (write) failed");
        return;
    }
    settings_set_str(handle, "wifi_ssid", snapshot.wifi_ssid);
    settings_set_str(handle, "wifi_password", snapshot.wifi_password);
    nvs_set_i32(handle, "wifi_channel", snapshot.wifi_channel);
    nvs_set_i32(handle, "wifi_max_sta", snapshot.wifi_max_sta);
    nvs_set_u8(handle, "wifi_enabled", snapshot.wifi_enabled ? 1 : 0);

    settings_set_str(handle, "mqtt_host", snapshot.mqtt_host);
    settings_set_str(handle, "mqtt_user", snapshot.mqtt_user);
    settings_set_str(handle, "mqtt_password", snapshot.mqtt_password);
    settings_set_str(handle, "mqtt_topic", snapshot.mqtt_topic);
    nvs_set_i32(handle, "mqtt_port", snapshot.mqtt_client.port);
    nvs_set_u8(handle, "mqtt_enabled", snapshot.mqtt_enabled ? 1 : 0);
    nvs_set_u8(handle, "mqtt_use_tls", snapshot.mqtt_client.use_tls ? 1 : 0);

    settings_set_str(handle, "jk_bms_mac", snapshot.jk_bms.mac);
    settings_set_str(handle, "jk_bms_topic", snapshot.jk_bms_topic);
    nvs_set_u8(handle, "jk_bms_enabled", snapshot.jk_bms.enabled ? 1 : 0);

    nvs_set_u8(handle, "polling_enabled", polling_enabled ? 1 : 0);
    nvs_set_u32(handle, "poll_interval_ms", snapshot.poll_interval_ms);
    settings_set_str(handle, "device_id", snapshot.device_id);
    settings_set_str(handle, "device_pin", snapshot.device_pin);
    nvs_set_u8(handle, "syslog_enabled", snapshot.syslog_enabled ? 1 : 0);
    settings_set_str(handle, "syslog_host", snapshot.syslog_host);
    nvs_set_i32(handle, "syslog_port", snapshot.syslog_port);
    settings_set_str(handle, "syslog_tag", snapshot.syslog_tag);
    nvs_set_i32(handle, "syslog_level", snapshot.syslog_level);
    nvs_set_u8(handle, "syslog_dbg", snapshot.syslog_debug_enabled ? 1 : 0);
    nvs_set_u8(handle, "syslog_dev", snapshot.syslog_device_enabled ? 1 : 0);
    nvs_set_i32(handle, "syslog_dlvl", snapshot.syslog_device_level);

    nvs_commit(handle);
    nvs_close(handle);
    ESP_LOGI(TAG, "Settings saved to NVS");
    syslog_client_info("Settings saved to NVS");
}

void settings_save_all(void) { settings_save_internal(); }
void settings_save_mqtt(void) { settings_save_internal(); }
void settings_save_polling(void) { settings_save_internal(); }
void settings_save_jk_bms(void) { settings_save_internal(); }
void settings_save_wifi(void) { settings_save_internal(); }
void settings_save_device_id(void) { settings_save_internal(); }
void settings_save_pin(void) { settings_save_internal(); }
void settings_save_syslog(void) { settings_save_internal(); }

bool ui_favorites_valid(const char *list)
{
    if (!list || strlen(list) > UI_FAVS_MAX_LEN) return false;
    if (!list[0]) return true;
    size_t count = 0;
    for (const char *key = list; ; ) {
        size_t len = strcspn(key, ",");
        if (len < 2 || len > UI_FAV_KEY_MAX || ++count > UI_FAVS_MAX_COUNT) return false;
        if (key[0] < 'a' || key[0] > 'z') return false;
        for (size_t i = 1; i < len; i++) {
            char c = key[i];
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
        }
        for (const char *seen = list; seen < key; seen += strcspn(seen, ",") + 1) {
            if (strcspn(seen, ",") == len && memcmp(seen, key, len) == 0) return false;
        }
        if (!key[len]) return true;
        key += len + 1;
    }
}

/* Missing keys are defaults (no favorites, diagnostics off), not errors. */
static esp_err_t read_ui_prefs(nvs_handle_t handle, char *favorites, size_t size, bool *diagnostics)
{
    uint8_t diag = 0;
    esp_err_t err = nvs_get_str(handle, "ui_favs", favorites, &size);
    if (err == ESP_ERR_NVS_NOT_FOUND) favorites[0] = '\0';
    else if (err != ESP_OK) return err;
    if (!ui_favorites_valid(favorites)) favorites[0] = '\0';
    err = nvs_get_u8(handle, "ui_diag", &diag);
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) return err;
    *diagnostics = diag != 0;
    return ESP_OK;
}

esp_err_t settings_load_ui_prefs(char *favorites, size_t size, bool *diagnostics)
{
    favorites[0] = '\0';
    *diagnostics = false;
    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(NS, NVS_READONLY, &handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;
    err = read_ui_prefs(handle, favorites, size, diagnostics);
    nvs_close(handle);
    return err;
}

esp_err_t settings_save_ui_prefs(const char *favorites, const bool *diagnostics)
{
    char *old = heap_caps_malloc(UI_FAVS_MAX_LEN + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!old) return ESP_ERR_NO_MEM;
    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        heap_caps_free(old);
        return err;
    }
    bool old_diag = false;
    /* An unreadable old value must not block saving a new one. */
    bool known = read_ui_prefs(handle, old, UI_FAVS_MAX_LEN + 1, &old_diag) == ESP_OK;
    bool changed = false;
    if (favorites && (!known || strcmp(old, favorites) != 0)) {
        err = nvs_set_str(handle, "ui_favs", favorites);
        changed = true;
    }
    if (err == ESP_OK && diagnostics && (!known || old_diag != *diagnostics)) {
        err = nvs_set_u8(handle, "ui_diag", *diagnostics ? 1 : 0);
        changed = true;
    }
    if (err == ESP_OK && changed) err = nvs_commit(handle);
    nvs_close(handle);
    heap_caps_free(old);
    return err;
}

/* Boot diagnostics: separate keys, never overwritten by settings_save_*().
 * Best-effort: failures are logged, boot continues. */
static uint32_t read_u32_key(const char *key, uint32_t fallback)
{
    nvs_handle_t handle = 0;
    if (nvs_open(NS, NVS_READONLY, &handle) != ESP_OK) return fallback;
    uint32_t v = fallback;
    if (nvs_get_u32(handle, key, &v) != ESP_OK) v = fallback;
    nvs_close(handle);
    return v;
}
static void write_u32_key(const char *key, uint32_t value)
{
    nvs_handle_t handle = 0;
    if (nvs_open(NS, NVS_READWRITE, &handle) != ESP_OK) return;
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
    if (nvs_open(NS, NVS_READWRITE, &handle) != ESP_OK) return;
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
    if (nvs_open(NS, NVS_READONLY, &handle) != ESP_OK) { out[0] = '\0'; return; }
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
    if (nvs_open(NS, NVS_READWRITE, &handle) != ESP_OK) return;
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
    if (nvs_open(NS, NVS_READONLY, &handle) != ESP_OK) return;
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
