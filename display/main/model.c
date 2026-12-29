/* Device model: MQTT ingestion via a non-blocking queue and snapshot state. */

#include "model.h"

#include <math.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "ui_common.h"
#include "syslog_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

static const char *TAG = "model";

/* Throttle for syslog forwarding of parse_metrics diagnostics: at most
 * once per 10 s (parse_metrics runs on every MQTT poll). The ESP_LOGI
 * diagnostic itself is still emitted on every parse. */
static uint32_t s_last_metrics_syslog_ms = 0;
#define METRICS_SYSLOG_THROTTLE_MS 10000u

/* 1.3.1-rc10: s_dev moved from .bss (internal) to PSRAM heap allocation
 * in model_init() — 4 × device_live_t (~600 B each) frees ~2.4 KiB
 * internal heap used by LVGL/net_task readers. */
static device_live_t *s_dev = NULL;
static SemaphoreHandle_t s_lock;

static const char *STATUS_TEXT[] = {
    "Standby", "PV & Grid Supporting Loads", "Battery Discharging", "Fault", "Flash",
    "PV Charging", "Grid Charging", "PV & Grid Charging", "PV & Grid Charging + Bypass",
    "PV Charging + Bypass", "Grid Charging + Bypass", "Bypass", "PV Charging + Discharge"
};
static const char *OUTPUT_CFG[] = {
    "Solar battery utility (SBU)", "Solar first", "Utility first", "Solar utility battery (SUB)"
};
static const char *CHARGE_CFG[] = { "Solar first", "Solar and utility", "Only solar" };

/* Checks whether topic starts with prefix followed by '/' and sets *rest to the remainder. */
static bool prefix_match(const char *topic, const char *prefix, const char **rest)
{
    size_t n = strlen(prefix);
    if (!n || strncmp(topic, prefix, n) != 0 || topic[n] != '/') return false;
    *rest = topic + n + 1;
    return true;
}

/* Returns the numeric value of key from a JSON object, or 0 if missing/non-numeric. */
static float json_num(cJSON *root, const char *key)
{
    cJSON *item = cJSON_GetObjectItemCaseSensitive(root, key);
    return cJSON_IsNumber(item) ? (float)item->valuedouble : 0;
}

/* Parses a Growatt "metrics" JSON payload into the device state, stamping metrics_ms. */
static void parse_metrics(device_live_t *d, const char *payload)
{
    cJSON *root = cJSON_Parse(payload);
    if (!root) return;
    d->status_code = (int)lroundf(json_num(root, "System_Status") * 10.0f);
    d->pv_v = json_num(root, "Vpv1");
    d->pv_w = json_num(root, "Ppv1_H");
    d->pv_a = json_num(root, "Buck1Curr");
    d->load_w = json_num(root, "OP_Watt_H");
    d->load_pct = json_num(root, "LoadPercent");
    d->out_v = json_num(root, "OutputVolt");
    d->out_hz = json_num(root, "OutputFreq");
    d->grid_v = json_num(root, "Grid_Volt");
    d->grid_hz = json_num(root, "Line_Freq");
    d->ac_chg = json_num(root, "ACChr_Watt_H");
    d->ac_in = json_num(root, "AC_InWatt_H");
    d->inv_temp = json_num(root, "InvTemp");
    d->dcdc = json_num(root, "DcDc_Temp");
    d->buck = json_num(root, "Buck1_NTC");
    d->today_kwh = json_num(root, "Epv1_today_H");
    d->total_kwh = json_num(root, "Epv1_Total_H");
    /* Consumption today: the inverter's own Op discharge energy counter
     * (registers 85-86), not the battery + grid discharge sum — the sum
     * undercounts (e.g. 2.7 kWh vs 4.7 kWh on the Giordis device). */
    d->load_today_kwh = json_num(root, "Eop_dischrToday_H");
    /* GRID TODAY is total grid import today: Eac_chrToday_H (registers
     * 56-57) + Eac_dischrToday_H (registers 64-65). Per V0.26 energy
     * counters 56-59 and 64-67. Not Eac_dischrToday_H alone (pass-through
     * only) and not Eop_dischrToday_H (total output). */
    d->grid_chr_today_kwh = json_num(root, "Eac_chrToday_H");
    d->grid_today_kwh = d->grid_chr_today_kwh + json_num(root, "Eac_dischrToday_H");
    d->metrics_valid = true;
    d->metrics_ms = now_ms();
    /* Diagnostic: log the exact snapshot values that refresh_home() will
     * use for SELF-SUFFICIENCY and LOAD%, so a stale/wrong display value
     * can be traced to the parse (not to a later clobber). */
    float ss_diag = (d->load_today_kwh > 0) ? d->today_kwh / d->load_today_kwh * 100.0f : -1.0f;
    if (ss_diag > -1.0f && ss_diag < 0) ss_diag = 0;
    if (ss_diag > 100) ss_diag = 100;
    ESP_LOGI(TAG, "parse_metrics: load_pct=%.1f today=%.1f load_today=%.1f ss=%d%% metrics_ms=%" PRIu32,
              d->load_pct, d->today_kwh, d->load_today_kwh, (int)lroundf(ss_diag), d->metrics_ms);
    /* Forward the same diagnostic to syslog, throttled to once per 10 s. */
    if (now_ms() - s_last_metrics_syslog_ms >= METRICS_SYSLOG_THROTTLE_MS) {
        s_last_metrics_syslog_ms = now_ms();
        syslog_client_info("parse_metrics: load_pct=%.1f today=%.1f load_today=%.1f ss=%d%% metrics_ms=%" PRIu32,
                           d->load_pct, d->today_kwh, d->load_today_kwh, (int)lroundf(ss_diag), d->metrics_ms);
    }
    cJSON_Delete(root);
}

/* Parses a Growatt "holding"/"controls" JSON payload into config fields. */
static void parse_holding(device_live_t *d, const char *payload)
{
    cJSON *root = cJSON_Parse(payload);
    if (!root) return;
    cJSON *item;
    if ((item = cJSON_GetObjectItem(root, "holding_0")) && cJSON_IsNumber(item)) d->holding_0 = item->valueint;
    if ((item = cJSON_GetObjectItem(root, "output_config")) && cJSON_IsNumber(item)) d->output_config = item->valueint;
    if ((item = cJSON_GetObjectItem(root, "charge_config")) && cJSON_IsNumber(item)) d->charge_config = item->valueint;
    if ((item = cJSON_GetObjectItem(root, "battery_type")) && cJSON_IsNumber(item)) d->battery_type = item->valueint;
    cJSON_Delete(root);
}

/* Returns true if the rest string exactly matches the wanted leaf name. */
static bool topic_is(const char *rest, const char *want)
{
    return strcmp(rest, want) == 0;
}

/* Parses a single JK-BMS topic/payload into the device state (SOC, voltages, cells, switches). */
static void parse_jk(device_live_t *d, const char *rest, const char *payload)
{
    d->jk_seen = true;
    d->jk_ms = now_ms();
    if (topic_is(rest, "status")) {
        d->jk_online = strcmp(payload, "online") == 0;
        return;
    }
    if (strstr(rest, "jk-bms_state_of_charge")) {
        d->soc = strtof(payload, NULL);
        d->soc_seen = true;
        d->soc_ms = now_ms();
    }
    else if (strstr(rest, "jk-bms_time_to_full")) {
        d->time_to_full_h = strtof(payload, NULL);
        d->estimate_valid = true;
        d->estimate_ms = now_ms();
    }
    else if (strstr(rest, "jk-bms_time_to_empty")) {
        d->time_to_empty_h = strtof(payload, NULL);
        d->estimate_valid = true;
        d->estimate_ms = now_ms();
    }
    else if (strstr(rest, "jk-bms_total_voltage")) d->batt_v = strtof(payload, NULL);
    else if (strstr(rest, "jk-bms_current/")) d->batt_a = strtof(payload, NULL);
    else if (strstr(rest, "jk-bms_power/")) d->batt_w = strtof(payload, NULL);
    else if (strstr(rest, "power_tube_temperature")) d->mos_temp = strtof(payload, NULL);
    else if (strstr(rest, "average_cell_voltage")) d->avg_cell = strtof(payload, NULL);
    else if (strstr(rest, "delta_cell_voltage")) d->delta = strtof(payload, NULL);
    else if (strstr(rest, "min_cell_voltage")) d->min_cell = strtof(payload, NULL);
    else if (strstr(rest, "max_cell_voltage")) d->max_cell = strtof(payload, NULL);
    else if (strstr(rest, "jk-bms_errors/")) strncpy(d->bms_errors, payload, sizeof(d->bms_errors) - 1);
    else if (strstr(rest, "switch/jk-bms_charging/")) {
        d->charge_sw = strcmp(payload, "ON") == 0;
        d->charge_sw_seen = true;
    } else if (strstr(rest, "switch/jk-bms_discharging/")) {
        d->discharge_sw = strcmp(payload, "ON") == 0;
        d->discharge_sw_seen = true;
    } else if (strstr(rest, "switch/jk-bms_emergency/")) {
        d->emergency_sw = strcmp(payload, "ON") == 0;
        d->emergency_sw_seen = true;
    } else if (strstr(rest, "jk-bms_charging/")) d->charging = strcmp(payload, "ON") == 0;
    else if (strstr(rest, "jk-bms_discharging/")) d->discharging = strcmp(payload, "ON") == 0;
    else if (strstr(rest, "jk-bms_balancing/")) d->balancing = strcmp(payload, "ON") == 0;
    else if (strstr(rest, "cell_count")) d->cell_count = (int)strtof(payload, NULL);
    else {
        for (int i = 1; i <= 16; i++) {
            char key[32];
            snprintf(key, sizeof(key), "cell_voltage_%d/", i);
            if (strstr(rest, key)) {
                d->cell_v[i - 1] = strtof(payload, NULL);
                if (d->cell_count < i) d->cell_count = i;
                break;
            }
        }
    }
}

/* --- Message queue (non-blocking ingress) ------------------------------ */
/* The MQTT event callback runs in the esp_mqtt_client task. It must never
 * take the model lock or parse JSON — that would stall the LVGL task
 * (which copies snapshots under the same lock) and glitch the screen on
 * every poll. Instead, the callback appends the raw message here and
 * returns; a worker task drains the queue and does the parsing. */

#define MODEL_QUEUE_DEPTH 32 /* 8 dropped JK bursts (16 cells + voltage/current/
                               * power/switches) before the SOC message was seen */

typedef struct {
    char topic[160];
    char payload[6144];
    int topic_len;
    int payload_len;
} model_msg_t;

static model_msg_t *s_queue = NULL;
static SemaphoreHandle_t s_queue_lock;
static int s_queue_head;
static int s_queue_count;
/* 1.3.1-rc10: PSRAM scratch buffers for model_apply_topic() and
 * model_process_queue() (see model_init()). */
static char *s_topic_buf = NULL;
static char *s_payload_buf = NULL;
static model_msg_t *s_msg = NULL;

/* Initialises the model mutexes, the PSRAM message queue, and resets all devices.
 * If a mutex creation fails, bail crash-safely: model_lock()/model_unlock()
 * become no-ops, model_enqueue_topic()/model_dequeue() drop messages, and
 * the device state is still reset below so no caller dereferences an
 * uninitialised s_dev array. */
void model_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    s_queue_lock = xSemaphoreCreateMutex();
    if (!s_lock || !s_queue_lock) {
        ESP_LOGE(TAG, "model_init: semaphore creation failed (s_lock=%p, s_queue_lock=%p)",
                  (void *)s_lock, (void *)s_queue_lock);
        if (s_dev) memset(s_dev, 0, sizeof(device_live_t) * DISPLAY_MAX_DEVICES);
        for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) model_reset_device(i);
        return;
    }
    /* Allocate the queue in PSRAM: a static .bss array exhausts internal
     * DMA-capable SRAM, causing the LCD bounce buffer allocation
     * (MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL) to fail and boot-loop. */
    s_queue = heap_caps_malloc(sizeof(model_msg_t) * MODEL_QUEUE_DEPTH,
                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_queue) {
        ESP_LOGE(TAG, "model_init: queue allocation failed");
        if (s_dev) memset(s_dev, 0, sizeof(device_live_t) * DISPLAY_MAX_DEVICES);
        for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) model_reset_device(i);
        return;
    }
    memset(s_queue, 0, sizeof(model_msg_t) * MODEL_QUEUE_DEPTH);
    s_queue_head = 0;
    s_queue_count = 0;
    /* 1.3.1-rc10: move s_dev (4 × device_live_t) and the model_apply_topic /
     * model_process_queue scratch buffers from .bss (internal) to PSRAM.
     * model_apply_topic() and model_process_queue() run on the PSRAM
     * net_task, so PSRAM allocations are safe and free ~12 KiB internal. */
    if (!s_dev) {
        s_dev = heap_caps_malloc(sizeof(device_live_t) * DISPLAY_MAX_DEVICES,
                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_dev) {
            ESP_LOGE(TAG, "model_init: PSRAM s_dev allocation failed");
            return;
        }
    }
    if (!s_topic_buf) {
        s_topic_buf = heap_caps_malloc(160, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_topic_buf) ESP_LOGE(TAG, "model_init: PSRAM topic_buf allocation failed");
    }
    if (!s_payload_buf) {
        s_payload_buf = heap_caps_malloc(6144, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_payload_buf) ESP_LOGE(TAG, "model_init: PSRAM payload_buf allocation failed");
    }
    if (!s_msg) {
        s_msg = heap_caps_malloc(sizeof(model_msg_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_msg) ESP_LOGE(TAG, "model_init: PSRAM model_msg allocation failed");
    }
    memset(s_dev, 0, sizeof(device_live_t) * DISPLAY_MAX_DEVICES);
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) model_reset_device(i);
}

/* Takes the model mutex (blocks until free). No-op if the mutex was not
 * created (see model_init() failure path) so callers never dereference NULL. */
void model_lock(void) { if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY); }
/* Releases the model mutex. No-op if the mutex was not created. */
void model_unlock(void) { if (s_lock) xSemaphoreGive(s_lock); }

/* Returns the device_live_t pointer for index, or NULL if the index is invalid. */
device_live_t *model_device(int index)
{
    if (!s_dev || index < 0 || index >= DISPLAY_MAX_DEVICES) return NULL;
    return &s_dev[index];
}

/* Clears one device to its default state (status -1, no data). */
void model_reset_device(int index)
{
    if (!s_dev || index < 0 || index >= DISPLAY_MAX_DEVICES) return;
    memset(&s_dev[index], 0, sizeof(s_dev[index]));
    s_dev[index].time_to_full_h = -1.0f;
    s_dev[index].time_to_empty_h = -1.0f;
    s_dev[index].status_code = -1;
    s_dev[index].output_config = -1;
    s_dev[index].charge_config = -1;
    strncpy(s_dev[index].errors, "No MQTT data", sizeof(s_dev[index].errors) - 1);
    strncpy(s_dev[index].bms_errors, "None", sizeof(s_dev[index].bms_errors) - 1);
    strncpy(s_dev[index].last_cmd, "None", sizeof(s_dev[index].last_cmd) - 1);
}

/* Non-blocking: copies a raw MQTT message into the queue; drops it if full or contended. */
void model_enqueue_topic(const char *topic, int topic_len, const char *payload, int payload_len)
{
    if (!topic || !payload || !s_queue || topic_len <= 0 || payload_len <= 0) return;
    if (s_queue_lock == NULL) return;
    if (xSemaphoreTake(s_queue_lock, 0) != pdTRUE) return; /* contended: drop, keep callback non-blocking */
    if (s_queue_count >= MODEL_QUEUE_DEPTH) {
        xSemaphoreGive(s_queue_lock);
        return; /* full: drop new message, keep callback non-blocking */
    }
    int tail = (s_queue_head + s_queue_count) % MODEL_QUEUE_DEPTH;
    /* Store the truncated lengths actually copied, not the original
     * lengths: model_apply_topic() compares them against its buffers, and
     * storing an original length larger than the copy would cause a
     * legitimate message to be dropped on a length mismatch. */
    int topic_copy_len = (int)((size_t)topic_len < sizeof(s_queue[tail].topic) ? (size_t)topic_len : sizeof(s_queue[tail].topic) - 1);
    int payload_copy_len = (int)((size_t)payload_len < sizeof(s_queue[tail].payload) ? (size_t)payload_len : sizeof(s_queue[tail].payload) - 1);
    memcpy(s_queue[tail].topic, topic, (size_t)topic_copy_len);
    s_queue[tail].topic_len = topic_copy_len;
    memcpy(s_queue[tail].payload, payload, (size_t)payload_copy_len);
    s_queue[tail].payload_len = payload_copy_len;
    s_queue_count++;
    xSemaphoreGive(s_queue_lock);
}

/* Pops the next queued message into out; returns false if empty or contended. */
static bool model_dequeue(model_msg_t *out)
{
    if (!out || !s_queue || s_queue_lock == NULL) return false;
    if (xSemaphoreTake(s_queue_lock, 0) != pdTRUE) return false;
    if (s_queue_count == 0) {
        xSemaphoreGive(s_queue_lock);
        return false;
    }
    *out = s_queue[s_queue_head];
    s_queue_head = (s_queue_head + 1) % MODEL_QUEUE_DEPTH;
    s_queue_count--;
    xSemaphoreGive(s_queue_lock);
    return true;
}

/* Routes a dequeued message to its device: snapshot under lock, parse outside, publish via brief lock. */
static void model_apply_topic(const char *topic, int topic_len, const char *payload, int payload_len)
{
    /* 1.3.1-rc10: PSRAM scratch buffers (allocated in model_init()) —
     * not .bss (internal) and not stack. The worker task's 4 KB stack
     * cannot hold both the queue entry and a 6 KB payload buffer at once. */
    if (!s_topic_buf || !s_payload_buf || !s_dev) return;
    if (topic_len >= 160 || payload_len >= 6144) return;
    memcpy(s_topic_buf, topic, (size_t)topic_len);
    s_topic_buf[topic_len] = '\0';
    memcpy(s_payload_buf, payload, (size_t)payload_len);
    s_payload_buf[payload_len] = '\0';
    const char *topic_buf = s_topic_buf;
    const char *payload_buf = s_payload_buf;

    display_settings_t *cfg = settings_get();
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        if (!cfg->devices[i].enabled) continue;
        const char *rest = NULL;
        if (cfg->devices[i].growatt[0] && prefix_match(topic_buf, cfg->devices[i].growatt, &rest)) {
            /* Snapshot under lock, parse outside the lock, publish in a
             * second brief lock — LVGL readers never wait on parsing. */
            device_live_t temp;
            model_lock();
            temp = s_dev[i];
            model_unlock();
            if (topic_is(rest, "status")) strncpy(temp.mqtt_status, payload_buf, sizeof(temp.mqtt_status) - 1);
            else if (topic_is(rest, "metrics")) {
                parse_metrics(&temp, payload_buf);
                if (temp.metrics_valid) {
                    ESP_LOGI(TAG, "metrics received for device %d (%s)", i, cfg->devices[i].name);
                    syslog_client_debug("metrics received for device %d (%s)", i, cfg->devices[i].name);
                }
            }
            else if (topic_is(rest, "errors")) strncpy(temp.errors, payload_buf, sizeof(temp.errors) - 1);
            else if (topic_is(rest, "holding") || topic_is(rest, "controls")) parse_holding(&temp, payload_buf);
            model_lock();
            s_dev[i] = temp;
            model_unlock();
            return;
        }
        if (cfg->devices[i].jk[0] && prefix_match(topic_buf, cfg->devices[i].jk, &rest)) {
            device_live_t temp;
            model_lock();
            temp = s_dev[i];
            model_unlock();
            parse_jk(&temp, rest, payload_buf);
            model_lock();
            s_dev[i] = temp;
            model_unlock();
            return;
        }
    }
}

/* Drains the message queue, applying each message in order. */
void model_process_queue(void)
{
    /* 1.3.1-rc10: PSRAM scratch (allocated in model_init()), not .bss. */
    if (!s_msg) return;
    while (model_dequeue(s_msg)) {
        model_apply_topic(s_msg->topic, s_msg->topic_len, s_msg->payload, s_msg->payload_len);
    }
}

/* Classifies a device as OFFLINE/STALE/FAULT/LIVE from snapshot age and status. */
device_view_state_t model_view_state(int index, uint32_t now)
{
    model_lock();
    device_live_t *d = model_device(index);
    if (!d) {
        model_unlock();
        return DEV_VIEW_OFFLINE;
    }
    device_live_t snap = *d;
    model_unlock();
    if (!snap.metrics_valid) return DEV_VIEW_OFFLINE;
    if (now - snap.metrics_ms > METRICS_STALE_MS) return DEV_VIEW_STALE;
    if (snap.status_code == 3 || (snap.errors[0] && strcmp(snap.errors, "None") != 0 && strcmp(snap.errors, "No MQTT data") != 0)) {
        return DEV_VIEW_FAULT;
    }
    return DEV_VIEW_LIVE;
}

/* Maps a status code to its human-readable string. */
const char *model_status_text(int code)
{
    if (code < 0 || code > 12) return "Unknown";
    return STATUS_TEXT[code];
}

/* Maps an output_config value to its human-readable string. */
const char *model_output_cfg(int code)
{
    if (code < 0 || code > 3) return "Unknown";
    return OUTPUT_CFG[code];
}

/* Maps a charge_config value to its human-readable string. */
const char *model_charge_cfg(int code)
{
    if (code < 0 || code > 2) return "Unknown";
    return CHARGE_CFG[code];
}
