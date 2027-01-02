#include "error_log.h"
#include "syslog_client.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>

static const char *TAG = "error_log";
static const char *NS = "errlog";

typedef struct {
    uint32_t epoch;
    char source[12];
    char text[ERROR_LOG_TEXT];
} stored_entry_t;

typedef struct {
    uint8_t version;
    uint8_t count;
    uint8_t head;
    uint8_t reserved;
    uint32_t last_jk_mask;
    uint8_t last_jk_seen;
    uint8_t last_growatt_seen;
    uint16_t reserved2;
    char last_growatt[ERROR_LOG_TEXT];
    stored_entry_t entries[ERROR_LOG_SIZE];
} stored_log_t;

static stored_log_t s_log;
static SemaphoreHandle_t s_lock;
static bool s_clock_started;
static void save_locked(void);

static const char *const JK_ERROR_NAMES[32] = {
    "Wire resistance", "MOSFET overtemperature", "Cell count is not equal to settings",
    "Current sensor anomaly", "Battery is fully charged", "Battery pack overvoltage",
    "Charge overcurrent", "Charge short circuit", "Charge overtemperature",
    "Charge undertemperature", "Coprocessor communication error", "Cell undervoltage",
    "Battery pack undervoltage", "Discharge overcurrent", "Discharge short circuit",
    "Discharge overtemperature", "Charging MOSFET abnormal", "Discharging MOSFET abnormal",
    "GPS disconnected", "Modify password in time", "Discharge on failed",
    "Battery overtemperature", "Temperature sensor anomaly", "PL module anomaly",
    "SCP release failed", "Discharge OCP II", "Discharge OCP III",
    "Discharge undertemperature alarm", "GPS remote lock", "", "", ""
};

static const char *const GROWATT_WARN_LOW[16] = {
    "Fan is locked", "Battery is over-charged", "Low battery", "Overload",
    "Output power derating", "Solar charger stops due to low battery",
    "Solar charger stops due to high PV voltage", "Solar charger stops due to overload",
    "Parallel input utility grid different", "Parallel input phase error",
    "Parallel output phase loss", "Over temperature", "Buck over current",
    "Battery disconnect", "BMS communication error", "PV power insufficient"
};

static const char *const GROWATT_WARN_HIGH[16] = {
    "Parallel forbidden without battery", "Parallel version different", "",
    "Parallel inverters capacity different", "Host loss", "BMS cell over voltage",
    "BMS total over voltage", "BMS discharge over-current", "BMS charge over-current",
    "BMS over-temperature", "Battery voltage consistent", "", "", "", "", ""
};

static void append_error_text(char *out, size_t cap, size_t *off, const char *text)
{
    if (!text || !text[0] || *off >= cap) return;
    int n = snprintf(out + *off, cap - *off, "%s%s", *off ? ", " : "", text);
    if (n < 0) return;
    if ((size_t)n >= cap - *off) *off = cap - 1;
    else *off += (size_t)n;
}

void error_format_jk(uint32_t mask, char *out, size_t cap)
{
    size_t off = 0;
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!mask) {
        snprintf(out, cap, "None");
        return;
    }
    for (int bit = 0; bit < 32; bit++) {
        if ((mask & (1u << bit)) == 0) continue;
        if (JK_ERROR_NAMES[bit][0]) append_error_text(out, cap, &off, JK_ERROR_NAMES[bit]);
        else {
            char bit_text[12];
            snprintf(bit_text, sizeof(bit_text), "Bit %d", bit);
            append_error_text(out, cap, &off, bit_text);
        }
    }
    if (!out[0]) snprintf(out, cap, "None");
}

static const char *growatt_fault_name(uint16_t code)
{
    switch (code) {
        case 1: return "Fan is locked";
        case 2: return "Over temperature";
        case 3: return "Battery voltage is too high";
        case 4: return "Battery voltage is too low";
        case 5: return "Output short circuited";
        case 6: return "Output voltage is too high";
        case 7: return "Overload time out";
        case 8: return "Bus voltage is too high";
        case 9: return "Bus soft start failed";
        case 51: return "Over current or surge";
        case 52: return "Bus voltage is too low";
        case 53: return "Inverter soft start failed";
        case 55: return "Over DC voltage in AC output";
        case 56: return "Battery connection is open";
        case 57: return "Current sensor failed";
        case 58: return "Output voltage is too low";
        case 60: return "Negative power fault";
        case 61: return "PV voltage is too high";
        case 62: return "Internal communication error";
        case 80: return "CAN fault";
        case 81: return "Host loss";
        default: return NULL;
    }
}

void error_format_growatt(uint16_t fault, uint16_t warn_low, uint16_t warn_high, char *out, size_t cap)
{
    size_t off = 0;
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (fault) {
        const char *name = growatt_fault_name(fault);
        char fault_text[48];
        if (name) snprintf(fault_text, sizeof(fault_text), "%s (%02u)", name, (unsigned)fault);
        else snprintf(fault_text, sizeof(fault_text), "Unknown fault (%02u)", (unsigned)fault);
        append_error_text(out, cap, &off, fault_text);
    }
    for (int bit = 0; bit < 16; bit++) {
        if (warn_low & (1u << bit)) append_error_text(out, cap, &off, GROWATT_WARN_LOW[bit]);
        if (warn_high & (1u << bit)) {
            if (GROWATT_WARN_HIGH[bit][0]) append_error_text(out, cap, &off, GROWATT_WARN_HIGH[bit]);
            else {
                char bit_text[24];
                snprintf(bit_text, sizeof(bit_text), "Warning bit high %d", bit);
                append_error_text(out, cap, &off, bit_text);
            }
        }
    }
    if (!out[0]) snprintf(out, cap, "None");
}

static bool time_valid(time_t now)
{
    return now >= 1700000000;
}

bool error_clock_synced(void)
{
    return time_valid(time(NULL));
}

void error_clock_now(char *out, size_t cap)
{
    if (!out || cap == 0) return;
    time_t now = time(NULL);
    if (!time_valid(now)) {
        snprintf(out, cap, "Clock not set");
        return;
    }
    struct tm local;
    localtime_r(&now, &local);
    strftime(out, cap, "%Y-%m-%d %H:%M:%S", &local);
}

static void format_epoch(uint32_t epoch, char *out, size_t cap)
{
    if (!epoch) {
        snprintf(out, cap, "Clock not set");
        return;
    }
    time_t when = (time_t)epoch;
    struct tm local;
    localtime_r(&when, &local);
    strftime(out, cap, "%Y-%m-%d %H:%M:%S", &local);
}

static void fill_unsynced_locked(void)
{
    time_t now = time(NULL);
    bool filled = false;
    if (!time_valid(now)) return;
    for (int i = 0; i < s_log.count; i++) {
        int idx = (int)s_log.head - 1 - i;
        while (idx < 0) idx += ERROR_LOG_SIZE;
        if (s_log.entries[idx].epoch == 0) {
            s_log.entries[idx].epoch = (uint32_t)now;
            filled = true;
        }
    }
    if (filled) save_locked();
}

void error_clock_start(void)
{
    if (s_clock_started) return;
    setenv("TZ", "EET-2EEST,M3.5.0/3,M10.5.0/4", 1);
    tzset();
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(
        2, ESP_SNTP_SERVER_LIST("pool.ntp.org", "time.google.com"));
    config.start = true;
    config.wait_for_sync = false;
    esp_err_t err = esp_netif_sntp_init(&config);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SNTP start failed: %s", esp_err_to_name(err));
        return;
    }
    s_clock_started = true;
    ESP_LOGI(TAG, "SNTP started");
}

static void save_locked(void)
{
    nvs_handle_t handle = 0;
    if (nvs_open(NS, NVS_READWRITE, &handle) != ESP_OK) {
        ESP_LOGW(TAG, "NVS open failed");
        return;
    }
    esp_err_t err = nvs_set_blob(handle, "log", &s_log, sizeof(s_log));
    if (err == ESP_OK) err = nvs_commit(handle);
    if (err != ESP_OK) ESP_LOGW(TAG, "NVS save failed: %s", esp_err_to_name(err));
    nvs_close(handle);
}

void error_log_init(void)
{
    memset(&s_log, 0, sizeof(s_log));
    s_log.version = 1;
    s_lock = xSemaphoreCreateMutex();
    nvs_handle_t handle = 0;
    if (nvs_open(NS, NVS_READONLY, &handle) != ESP_OK) return;
    size_t len = sizeof(s_log);
    stored_log_t loaded;
    if (nvs_get_blob(handle, "log", &loaded, &len) == ESP_OK && len == sizeof(loaded) && loaded.version == 1) {
        s_log = loaded;
        if (s_log.count > ERROR_LOG_SIZE) s_log.count = ERROR_LOG_SIZE;
        if (s_log.head >= ERROR_LOG_SIZE) s_log.head = 0;
    }
    nvs_close(handle);
}

static void append_locked(const char *source, const char *text)
{
    stored_entry_t *entry = &s_log.entries[s_log.head];
    memset(entry, 0, sizeof(*entry));
    time_t now = time(NULL);
    entry->epoch = time_valid(now) ? (uint32_t)now : 0;
    snprintf(entry->source, sizeof(entry->source), "%s", source);
    snprintf(entry->text, sizeof(entry->text), "%s", text);
    s_log.head = (uint8_t)((s_log.head + 1) % ERROR_LOG_SIZE);
    if (s_log.count < ERROR_LOG_SIZE) s_log.count++;
    save_locked();
    ESP_LOGI(TAG, "%s: %s", source, text);
}

void error_log_note_growatt(uint16_t fault, uint16_t warn_low, uint16_t warn_high)
{
    char text[ERROR_LOG_TEXT];
    error_format_growatt(fault, warn_low, warn_high, text, sizeof(text));
    if (!s_lock) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool had_prev = s_log.last_growatt_seen && strcmp(s_log.last_growatt, "None") != 0;
    bool changed = !s_log.last_growatt_seen || strcmp(s_log.last_growatt, text) != 0;
    if (changed) {
        snprintf(s_log.last_growatt, sizeof(s_log.last_growatt), "%s", text);
        s_log.last_growatt_seen = 1;
        if (strcmp(text, "None") != 0) append_locked("Growatt", text);
    }
    xSemaphoreGive(s_lock);
    if (!changed) return;
    if (fault != 0) syslog_client_device_error("Growatt fault: %s", text);
    else if (strcmp(text, "None") != 0) syslog_client_device_warn("Growatt warning: %s", text);
    else if (had_prev) syslog_client_device_info("Growatt faults/warnings cleared");
}

void error_log_note_jk(uint32_t mask)
{
    /* Bit 4 is "Battery is fully charged", which is a status, not a fault. */
    uint32_t faults = mask & ~(1u << 4);
    char text[ERROR_LOG_TEXT];
    if (!s_lock) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool had_prev = s_log.last_jk_seen && s_log.last_jk_mask != 0;
    bool changed = !s_log.last_jk_seen || s_log.last_jk_mask != faults;
    if (changed) {
        s_log.last_jk_mask = faults;
        s_log.last_jk_seen = 1;
        if (faults) {
            error_format_jk(faults, text, sizeof(text));
            append_locked("JK-BMS", text);
        }
    }
    xSemaphoreGive(s_lock);
    if (!changed) return;
    if (faults) syslog_client_device_error("JK-BMS alarm: %s", text);
    else if (had_prev) syslog_client_device_info("JK-BMS alarms cleared");
}

int error_log_copy(error_log_entry_t *out, int max)
{
    if (!out || max <= 0 || !s_lock) return 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    fill_unsynced_locked();
    int count = s_log.count < max ? s_log.count : max;
    for (int i = 0; i < count; i++) {
        int idx = (int)s_log.head - 1 - i;
        while (idx < 0) idx += ERROR_LOG_SIZE;
        const stored_entry_t *src = &s_log.entries[idx];
        out[i].epoch = src->epoch;
        snprintf(out[i].source, sizeof(out[i].source), "%s", src->source);
        snprintf(out[i].text, sizeof(out[i].text), "%s", src->text);
        format_epoch(src->epoch, out[i].when, sizeof(out[i].when));
    }
    xSemaphoreGive(s_lock);
    return count;
}
