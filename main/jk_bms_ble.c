#include "jk_bms_ble.h"
#include "boot_diag.h"
#include "syslog_client.h"
#include "state.h"
#include "settings.h"
#include "error_log.h"
#include "esp_log.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_hs_adv.h"
#include "host/ble_hs_id.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs_mbuf.h"
#include "nimble/ble.h"
#include "services/gap/ble_svc_gap.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <stdarg.h>
#include <math.h>

static const char *TAG = "jk_bms_ble";
static jk_bms_ble_t *s_ble = NULL;
static uint8_t s_scan_state = 0;
static volatile bool s_manual_scan = false;
static volatile bool s_ota_paused = false;

void jk_bms_ble_pause_ota(void)
{
    if (s_ota_paused) return;
    s_ota_paused = true;
    ESP_LOGI(TAG, "JK-BMS OTA paused: deferring BLE scan/handshake (connected=%d)", s_ble ? (int)s_ble->connected : -1);
    syslog_client_info("JK-BMS OTA paused: deferring BLE scan/handshake");
}

void jk_bms_ble_resume_ota(void)
{
    if (!s_ota_paused) return;
    s_ota_paused = false;
    ESP_LOGI(TAG, "JK-BMS OTA resumed: BLE scan/handshake may proceed");
    syslog_client_info("JK-BMS OTA resumed: BLE scan/handshake may proceed");
}

bool jk_bms_ble_is_ota_paused(void) { return s_ota_paused; }
static uint8_t s_counter = 0;
static jk_bms_scan_entry_t s_scan_devices[JK_BMS_MAX_SCAN_DEVICES];
static uint8_t s_scan_count = 0;

static ble_uuid16_t JK_SVC_UUID = BLE_UUID16_INIT(0xFFE0);

static volatile bool s_connecting = false;
static volatile bool s_notify_ready = false;
static volatile bool s_handshake_sent = false;
/* v1.1.11: guard against repeated ble_gap_terminate() calls from the
 * 1 s task loop while the DISCONNECT event is still pending. Terminating
 * every loop iteration queues repeated disconnects in the NimBLE host
 * task, starving the watchdog heartbeat. Clear on reset/disconnect. */
static volatile bool s_terminating = false;
static uint8_t s_handshake_tries = 0;
static uint64_t s_connected_at_ms = 0;
static uint64_t s_notify_ready_at_ms = 0;
/* v1.1.9: a connection that never reaches CCCD/notify readiness loops
 * forever connected with no handshake. Time it out and rescan instead. */
#define JK_NOTIFY_TIMEOUT_MS 10000ULL
#define JK_HANDSHAKE_MAX_TRIES 5
#define JK_HANDSHAKE_RETRY_MS 15000ULL
#define JK_HANDSHAKE_GIVE_UP_MS 60000ULL
static uint16_t s_write_handle = 0;
static uint16_t s_notify_handle = 0;
static uint16_t s_svc_end = 0;
static uint8_t s_frame[320];
static size_t s_frame_len = 0;
static uint64_t s_handshake_ms = 0;
static bool s_dsc_started = false;
/* Parse off the NimBLE host task. Cell frames arrive often, and the host
 * stack is only 4 KB. */
#define JK_READY_MAX 8
typedef struct {
    uint64_t received_ms;
    uint8_t data[300];
} jk_ready_frame_t;
static jk_ready_frame_t s_ready[JK_READY_MAX];
static volatile uint8_t s_ready_count = 0;
static uint64_t s_last_cell_log_ms = 0;
static portMUX_TYPE s_ready_mux = portMUX_INITIALIZER_UNLOCKED;

static void jk_bms_copy_name(char *dst, size_t dst_size, const uint8_t *name, uint8_t name_len);
static void jk_bms_queue_frame_locked(const uint8_t *frame, uint64_t received_ms);
static int jk_bms_gap_event(struct ble_gap_event *event, void *arg);
static int jk_bms_disc_svc_cb(uint16_t conn_handle, const struct ble_gatt_error *error, const struct ble_gatt_svc *svc, void *arg);
static int jk_bms_disc_chr_cb(uint16_t conn_handle, const struct ble_gatt_error *error, const struct ble_gatt_chr *chr, void *arg);
static int jk_bms_disc_dsc_cb(uint16_t conn_handle, const struct ble_gatt_error *error, uint16_t chr_val_handle, const struct ble_gatt_dsc *dsc, void *arg);

uint8_t jk_bms_crc8(const uint8_t *data, size_t len)
{
    uint8_t crc = 0;
    for (size_t i = 0; i < len; i++) crc += data[i];
    return crc;
}

static void jk_bms_log(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    char buf[256];
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    app_state_log("[JK-BMS] %s", buf);
    /* Forward curated JK-BMS milestones (settings/device/cell throttled above). */
    syslog_client_info("[JK-BMS] %s", buf);
}

/* Caller holds app_state lock. Mutate live state in place — no full
 * jk_bms_state_t copy on the 8192-byte jk_bms_ble task stack. */
static void jk_bms_mark_updated_locked(jk_bms_state_t *bms)
{
    if (!bms) return;
    bms->online = true;
    bms->last_update_ms = app_now_ms();
}

/* 1.3.2-rc1: trend-only SOC estimate. RAM-only ring buffer, no NVS.
 * 1.3.2-rc3: ring lives in PSRAM (inverter already uses SPIRAM malloc)
 * so the 4096-byte buffer is not in internal .bss. */
#define JK_TREND_MAX_SAMPLES 256
#define JK_TREND_MIN_INTERVAL_MS 30000ULL
#define JK_TREND_MIN_SAMPLES 10
#define JK_TREND_MIN_SPAN_MS 300000ULL
#define JK_TREND_MIN_SLOPE_PCT_PER_H 0.1f
#define JK_TREND_FRESH_MS 15000ULL
/* Provisional ETA for GET /jk_bms, the web UI, and MQTT: a slope from
 * the samples already collected. Hours require the same minimum
 * |slope| as trend_valid (0.1 %/h) so a near-zero slope cannot
 * produce absurd (100-soc)/slope results. trend_valid remains the
 * strict confidence flag (10 samples, 5 min span, 0.1 %/h). */
#define JK_TREND_PROVISIONAL_MIN_SAMPLES 2
/* 100 % / 0.1 %/h. Hours above this, or non-finite, are rejected. */
#define JK_TREND_MAX_ETA_H 1000.0f

typedef struct {
    uint64_t timestamp_ms;
    uint8_t soc;
    float current;
} jk_trend_sample_t;

static jk_trend_sample_t *s_trend_samples = NULL;
static size_t s_trend_count = 0;
static size_t s_trend_next = 0;
static uint64_t s_last_trend_sample_ms = 0;

static bool jk_bms_trend_ensure_ring(void)
{
    if (s_trend_samples) return true;
    size_t bytes = JK_TREND_MAX_SAMPLES * sizeof(*s_trend_samples);
    s_trend_samples = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_trend_samples) {
        /* Last resort if PSRAM is unavailable; estimator still works. */
        s_trend_samples = heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (!s_trend_samples) {
        ESP_LOGE(TAG, "JK trend ring alloc failed (%u bytes)", (unsigned)bytes);
        return false;
    }
    memset(s_trend_samples, 0, bytes);
    return true;
}

static void jk_bms_trend_reset(void)
{
    s_trend_count = 0;
    s_trend_next = 0;
    s_last_trend_sample_ms = 0;
    if (s_trend_samples) {
        memset(s_trend_samples, 0, JK_TREND_MAX_SAMPLES * sizeof(*s_trend_samples));
    }
}

static void jk_bms_trend_update(jk_bms_state_t *bms, uint64_t now_ms)
{
    if (!jk_bms_trend_ensure_ring()) {
        bms->time_to_full_h = -1.0f;
        bms->time_to_empty_h = -1.0f;
        bms->trend_valid = false;
        return;
    }
    if (s_last_trend_sample_ms != 0 && now_ms - s_last_trend_sample_ms < JK_TREND_MIN_INTERVAL_MS) {
        return;
    }
    s_last_trend_sample_ms = now_ms;
    s_trend_samples[s_trend_next].timestamp_ms = now_ms;
    s_trend_samples[s_trend_next].soc = bms->soc;
    s_trend_samples[s_trend_next].current = bms->battery_current;
    if (s_trend_count < JK_TREND_MAX_SAMPLES) {
        s_trend_count++;
    }
    s_trend_next = (s_trend_next + 1) % JK_TREND_MAX_SAMPLES;
    bms->trend_sample_count = (uint16_t)s_trend_count;

    double sum_x = 0.0;
    double sum_y = 0.0;
    double sum_xy = 0.0;
    double sum_x2 = 0.0;
    uint64_t min_ts = UINT64_MAX;
    uint64_t max_ts = 0;
    for (size_t i = 0; i < s_trend_count; i++) {
        const jk_trend_sample_t *s = &s_trend_samples[i];
        double x = (double)s->timestamp_ms / 3600000.0;
        double y = (double)s->soc;
        sum_x += x;
        sum_y += y;
        sum_xy += x * y;
        sum_x2 += x * x;
        if (s->timestamp_ms < min_ts) min_ts = s->timestamp_ms;
        if (s->timestamp_ms > max_ts) max_ts = s->timestamp_ms;
    }
    double denom = (double)s_trend_count * sum_x2 - sum_x * sum_x;
    float slope = 0.0f;
    if (denom != 0.0) {
        slope = (float)(((double)s_trend_count * sum_xy - sum_x * sum_y) / denom);
    }
    if (!isfinite(slope)) {
        slope = 0.0f;
    }
    uint64_t span_ms = (max_ts > min_ts) ? (max_ts - min_ts) : 0;
    bool fresh = bms->last_update_ms != 0 && now_ms >= bms->last_update_ms &&
                 (now_ms - bms->last_update_ms) < JK_TREND_FRESH_MS;
    bool slope_usable = isfinite(slope) &&
                        fabsf(slope) >= JK_TREND_MIN_SLOPE_PCT_PER_H;
    bool valid = s_trend_count >= JK_TREND_MIN_SAMPLES &&
                 span_ms >= JK_TREND_MIN_SPAN_MS &&
                 slope_usable && fresh;
    bool provisional = s_trend_count >= JK_TREND_PROVISIONAL_MIN_SAMPLES &&
                       span_ms > 0 && slope_usable && fresh;
    bms->soc_slope_pct_per_h = slope;
    bms->time_to_full_h = -1.0f;
    bms->time_to_empty_h = -1.0f;
    bms->trend_valid = false;
    /* Fill hour fields as soon as a usable slope exists so the web UI
     * and MQTT can show an improving estimate. Inactive direction stays
     * -1. Reject non-finite or absurd hours. trend_valid stays the
     * strict confidence flag. */
    if (provisional) {
        float hours = -1.0f;
        if (slope > 0.0f) {
            hours = (100.0f - (float)bms->soc) / slope;
            if (isfinite(hours) && hours >= 0.0f && hours <= JK_TREND_MAX_ETA_H) {
                bms->time_to_full_h = hours;
            }
        } else if (slope < 0.0f) {
            hours = (float)bms->soc / fabsf(slope);
            if (isfinite(hours) && hours >= 0.0f && hours <= JK_TREND_MAX_ETA_H) {
                bms->time_to_empty_h = hours;
            }
        }
    }
    if (valid) {
        bms->trend_valid = true;
    }
}

void jk_bms_ble_init(jk_bms_ble_t *ble)
{
    ble->conn_handle = 0xFFFF;
    ble->char_handle = 0;
    ble->cccd_handle = 0;
    ble->counter = 0;
    ble->enabled = true;
    ble->connected = false;
    /* Preserve persisted MAC if already set (settings_load runs after init). */
    memset(&ble->bms, 0, sizeof(ble->bms));
    /* memset leaves hour fields at 0.0, which is a valid 100%/0% ETA.
     * -1.0 means "no estimate" so MQTT/HTTP do not publish 0 h before
     * the first cell-info trend update. */
    ble->bms.time_to_full_h = -1.0f;
    ble->bms.time_to_empty_h = -1.0f;
    jk_bms_trend_ensure_ring();
    jk_bms_trend_reset();
    s_ble = ble;
}

static void jk_bms_parse_cell_info(jk_bms_ble_t *ble, const uint8_t *f, size_t len, uint64_t received_ms)
{
    if (len < 300 || !ble) return;
    uint8_t log_soc = 0;
    float log_v = 0.0f, log_i = 0.0f, log_avg = 0.0f, log_delta = 0.0f;
    uint32_t log_errors = 0;
    bool have_errors = false;
    bool do_log = false;
    uint64_t now = 0;

    app_state_take_lock();
    jk_bms_state_t *bms = &ble->bms;
    /* cell_count comes from the settings frame (0x96). Until it arrives,
     * fall back to JK_BMS_MAX_CELLS; once set, never parse beyond it, so
     * unused trailing cells read 0.000 V and do not win MIN/MAX. */
    int cell_count = bms->cell_count;
    if (cell_count <= 0 || cell_count > JK_BMS_MAX_CELLS) {
        cell_count = JK_BMS_MAX_CELLS;
    }
    // cell voltages 6-69, 2 bytes each, 0.001 V
    for (int i = 0; i < cell_count && 6 + i*2 + 1 < len; i++) {
        bms->cell_voltages[i] = ((uint16_t)f[6+i*2] | ((uint16_t)f[6+i*2+1] << 8)) * 0.001f;
    }
    for (int i = cell_count; i < JK_BMS_MAX_CELLS; i++) {
        bms->cell_voltages[i] = 0.0f;
        bms->cell_resistances[i] = 0.0f;
    }
    if (len > 73) {
        bms->avg_cell_voltage = ((uint16_t)f[74] | ((uint16_t)f[75] << 8)) * 0.001f;
        bms->delta_cell_voltage = ((uint16_t)f[76] | ((uint16_t)f[77] << 8)) * 0.001f;
        bms->max_cell_num = f[78];
        bms->min_cell_num = f[79];
        /* Clamp 1-based min/max to the reported cell count. */
        if (bms->max_cell_num > (uint8_t)cell_count) bms->max_cell_num = (uint8_t)cell_count;
        if (bms->min_cell_num > (uint8_t)cell_count) bms->min_cell_num = (uint8_t)cell_count;
    }
    if (len > 144) {
        for (int i = 0; i < cell_count && 80 + i*2 + 1 < len; i++) {
            bms->cell_resistances[i] = ((uint16_t)f[80+i*2] | ((uint16_t)f[80+i*2+1] << 8)) * 0.001f;
        }
    }
    if (len > 145) bms->mos_temp = ((int16_t)(f[144] | ((uint16_t)f[145] << 8))) * 0.1f;
    if (len > 153) {
        bms->battery_voltage = (uint32_t)(f[150] | ((uint32_t)f[151] << 8) | ((uint32_t)f[152] << 16) | ((uint32_t)f[153] << 24)) * 0.001f;
    }
    if (len > 161) {
        bms->battery_current = (int32_t)(f[158] | ((uint32_t)f[159] << 8) | ((uint32_t)f[160] << 16) | ((uint32_t)f[161] << 24)) * 0.001f;
    }
    bms->battery_power = bms->battery_voltage * bms->battery_current;
    if (len > 163) {
        bms->temp_sensors[0] = ((int16_t)(f[162] | ((uint16_t)f[163] << 8))) * 0.1f;
    }
    if (len > 165) {
        bms->temp_sensors[1] = ((int16_t)(f[164] | ((uint16_t)f[165] << 8))) * 0.1f;
    }
    if (len > 169) {
        bms->errors_bitmask = (int32_t)(f[166] | ((uint32_t)f[167] << 8) | ((uint32_t)f[168] << 16) | ((uint32_t)f[169] << 24));
        have_errors = true;
        log_errors = (uint32_t)bms->errors_bitmask;
    }
    if (len > 171) {
        bms->balance_current_mA = (int16_t)(f[170] | ((uint16_t)f[171] << 8));
    }
    if (len > 172) bms->balancing_action = f[172];
    if (len > 173) bms->soc = f[173];
    if (len > 181) {
        bms->remaining_capacity_mAh = (uint32_t)(f[174] | ((uint32_t)f[175] << 8) | ((uint32_t)f[176] << 16) | ((uint32_t)f[177] << 24));
        bms->nominal_capacity_mAh = (uint32_t)(f[178] | ((uint32_t)f[179] << 8) | ((uint32_t)f[180] << 16) | ((uint32_t)f[181] << 24));
    }
    if (len > 185) {
        bms->cycle_count = (uint32_t)(f[182] | ((uint32_t)f[183] << 8) | ((uint32_t)f[184] << 16) | ((uint32_t)f[185] << 24));
    }
    if (len > 189) bms->soh = f[190];
    if (len > 197) {
        bms->total_runtime_s = (uint32_t)(f[194] | ((uint32_t)f[195] << 8) | ((uint32_t)f[196] << 16) | ((uint32_t)f[197] << 24));
    }
    if (len > 198) {
        bms->charge_mosfet = f[198] != 0;
        bms->discharge_mosfet = f[199] != 0;
    }
    if (len > 257) {
        bms->temp_sensors[3] = ((int16_t)(f[256] | ((uint16_t)f[257] << 8))) * 0.1f;
    }
    if (len > 259) {
        bms->temp_sensors[2] = ((int16_t)(f[258] | ((uint16_t)f[259] << 8))) * 0.1f;
    }
    if (len > 219) {
        bms->emergency_countdown_s = (uint16_t)f[218] | ((uint16_t)f[219] << 8);
        bms->emergency_enabled = bms->emergency_countdown_s > 0;
    }
    bms->last_frame_type = 2;
    now = app_now_ms();
    bms->last_update_ms = now;
    /* A frame already dequeued at disconnect may finish parsing after
     * reconnect. Never count it as a new session's balancer reading. */
    bms->last_cell_ms = ble->connected && received_ms > s_connected_at_ms ? received_ms : 0;
    jk_bms_trend_update(bms, now);
    jk_bms_mark_updated_locked(bms);
    log_soc = bms->soc;
    log_v = bms->battery_voltage;
    log_i = bms->battery_current;
    log_avg = bms->avg_cell_voltage;
    log_delta = bms->delta_cell_voltage;
    log_errors = (uint32_t)bms->errors_bitmask;
    if (now - s_last_cell_log_ms >= 5000) {
        s_last_cell_log_ms = now;
        do_log = true;
    }
    app_state_give_lock();

    if (have_errors) error_log_note_jk(log_errors);
    if (do_log) {
        jk_bms_log("Cell info: SOC=%u%% V=%.2fV I=%.2fA avg=%.3fV delta=%.3fV errors=0x%08x",
                   log_soc, log_v, log_i, log_avg, log_delta, log_errors);
    }
}

static uint32_t jk_u32(const uint8_t *f, int off)
{
    return (uint32_t)f[off] | ((uint32_t)f[off + 1] << 8) | ((uint32_t)f[off + 2] << 16) | ((uint32_t)f[off + 3] << 24);
}

static int32_t jk_i32(const uint8_t *f, int off)
{
    return (int32_t)jk_u32(f, off);
}

static void jk_bms_parse_settings(jk_bms_ble_t *ble, const uint8_t *f, size_t len)
{
    if (len < 300 || !ble) return;
    uint8_t log_cells = 0;
    float log_chg = 0.0f, log_dis = 0.0f, log_uvp = 0.0f, log_ovp = 0.0f, log_nom = 0.0f;

    app_state_take_lock();
    jk_bms_state_t *bms = &ble->bms;
    bms->smart_sleep_voltage = jk_u32(f, 6) * 0.001f;
    bms->cell_uvp = jk_u32(f, 10) * 0.001f;
    bms->cell_uvpr = jk_u32(f, 14) * 0.001f;
    bms->cell_ovp = jk_u32(f, 18) * 0.001f;
    bms->cell_ovpr = jk_u32(f, 22) * 0.001f;
    bms->balance_trigger = jk_u32(f, 26) * 0.001f;
    bms->soc100_voltage = jk_u32(f, 30) * 0.001f;
    bms->soc0_voltage = jk_u32(f, 34) * 0.001f;
    bms->request_charge_voltage = jk_u32(f, 38) * 0.001f;
    bms->request_float_voltage = jk_u32(f, 42) * 0.001f;
    bms->power_off_voltage = jk_u32(f, 46) * 0.001f;
    bms->max_charge_current = jk_u32(f, 50) * 0.001f;
    bms->charge_ocp_delay_s = (float)jk_u32(f, 54);
    bms->charge_ocp_recovery_s = (float)jk_u32(f, 58);
    bms->max_discharge_current = jk_u32(f, 62) * 0.001f;
    bms->discharge_ocp_delay_s = (float)jk_u32(f, 66);
    bms->discharge_ocp_recovery_s = (float)jk_u32(f, 70);
    bms->scp_recovery_s = (float)jk_u32(f, 74);
    bms->max_balance_current = jk_u32(f, 78) * 0.001f;
    bms->charge_otp = jk_u32(f, 82) * 0.1f;
    bms->charge_otpr = jk_u32(f, 86) * 0.1f;
    bms->discharge_otp = jk_u32(f, 90) * 0.1f;
    bms->discharge_otpr = jk_u32(f, 94) * 0.1f;
    bms->charge_utp = jk_i32(f, 98) * 0.1f;
    bms->charge_utpr = jk_i32(f, 102) * 0.1f;
    bms->mosfet_otp = jk_i32(f, 106) * 0.1f;
    bms->mosfet_otpr = jk_i32(f, 110) * 0.1f;
    bms->cell_count_clamped = f[114] > JK_BMS_MAX_CELLS;
    bms->cell_count = bms->cell_count_clamped ? JK_BMS_MAX_CELLS : f[114];
    bms->charge_enabled = f[118] != 0;
    bms->discharge_enabled = f[122] != 0;
    bms->balancer_enabled = f[126] != 0;
    bms->nominal_capacity_ah = jk_u32(f, 130) * 0.001f;
    bms->scp_delay_us = (float)jk_u32(f, 134);
    bms->balance_start = jk_u32(f, 138) * 0.001f;
    bms->precharge_time_s = (float)jk_u32(f, 274);
    bms->heating_enabled = (f[282] & 0x01) != 0;
    bms->disable_temp_sensors = (f[282] & 0x02) != 0;
    bms->display_always_on = (f[282] & 0x10) != 0;
    bms->smart_sleep_enabled = (f[282] & 0x40) != 0;
    bms->disable_pcl_module = (f[282] & 0x80) != 0;
    bms->timed_stored_data = (f[283] & 0x01) != 0;
    bms->charging_float_mode = (f[283] & 0x02) != 0;
    bms->emergency_button_trigger = (f[283] & 0x04) != 0;
    bms->dry_contact_intermittent = (f[283] & 0x08) != 0;
    bms->discharge_ocp2_enabled = (f[283] & 0x10) != 0;
    bms->discharge_ocp3_enabled = (f[283] & 0x20) != 0;
    bms->gps_locked_charging = (f[283] & 0x40) != 0;
    bms->gps_locked_discharging = (f[283] & 0x80) != 0;
    bms->heating_start_temp = (float)(int8_t)f[284];
    bms->heating_stop_temp = (float)(int8_t)f[285];
    bms->smart_sleep_hours = (float)f[286];
    bms->discharge_utp = (float)(int8_t)f[296];
    bms->discharge_utpr = (float)(int8_t)f[297];
    bms->settings_valid = true;
    bms->last_frame_type = 1;
    jk_bms_mark_updated_locked(bms);
    log_cells = bms->cell_count;
    log_chg = bms->max_charge_current;
    log_dis = bms->max_discharge_current;
    log_uvp = bms->cell_uvp;
    log_ovp = bms->cell_ovp;
    log_nom = bms->nominal_capacity_ah;
    app_state_give_lock();
    jk_bms_log("Settings: cells=%u, maxChg=%.2fA maxDis=%.2fA UVP=%.3fV OVP=%.3fV nom=%.1fAh",
               log_cells, log_chg, log_dis, log_uvp, log_ovp, log_nom);
}

static void jk_bms_parse_device_info(jk_bms_ble_t *ble, const uint8_t *f, size_t len)
{
    if (len < 300 || !ble) return;
    char name[32] = {0};
    char hw[16] = {0};
    char sw[16] = {0};
    jk_bms_copy_name(name, sizeof(name), f + 46, 16);
    memcpy(hw, f + 22, 8); hw[8] = '\0';
    memcpy(sw, f + 30, 8); sw[8] = '\0';

    app_state_take_lock();
    jk_bms_state_t *bms = &ble->bms;
    strncpy(bms->name, name, sizeof(bms->name) - 1);
    strncpy(bms->hw_version, hw, sizeof(bms->hw_version) - 1);
    strncpy(bms->sw_version, sw, sizeof(bms->sw_version) - 1);
    memcpy(bms->supported_commands, f + 150, sizeof(bms->supported_commands));
    bms->request_charge_time_h = f[266] * 0.1f;
    bms->request_float_time_h = f[267] * 0.1f;
    bms->emergency_duration_min = (float)f[269];
    bms->rebulk_soc = (float)f[278];
    bms->device_info_valid = true;
    bms->last_frame_type = 3;
    jk_bms_mark_updated_locked(bms);
    app_state_give_lock();
    jk_bms_log("Device info: name=%s hw=%s sw=%s", name, hw, sw);
}

void jk_bms_ble_parse_frame(const uint8_t *data, size_t len, uint64_t received_ms)
{
    if (!s_ble || len < 5) return;
    if (data[0] != 0x55 || data[1] != 0xAA || data[2] != 0xEB || data[3] != 0x90) return;
    uint8_t type = data[4];
    ESP_LOGI(TAG, "Received JK frame type=0x%02x len=%zu", type, len);
    if (type == 0x01) jk_bms_parse_settings(s_ble, data, len);
    else if (type == 0x02) jk_bms_parse_cell_info(s_ble, data, len, received_ms);
    else if (type == 0x03) jk_bms_parse_device_info(s_ble, data, len);
    else ESP_LOGW(TAG, "Unknown JK frame type=0x%02x len=%zu", type, len);
}

static void jk_bms_copy_name(char *dst, size_t dst_size, const uint8_t *name, uint8_t name_len)
{
    size_t o = 0;
    if (!dst || dst_size == 0) return;
    dst[0] = '\0';
    if (!name) return;
    for (uint8_t i = 0; i < name_len && o + 1 < dst_size; i++) {
        unsigned char c = name[i];
        if (c < 0x20 || c == 0x7f) continue;
        dst[o++] = (char)c;
    }
    dst[o] = '\0';
}

static void jk_bms_addr_to_mac(const ble_addr_t *addr, char *out, size_t size)
{
    if (!addr || !out || size < 18) return;
    /* NimBLE stores the address least-significant byte first. */
    snprintf(out, size, "%02X:%02X:%02X:%02X:%02X:%02X",
             addr->val[5], addr->val[4], addr->val[3],
             addr->val[2], addr->val[1], addr->val[0]);
}

static void jk_bms_reverse_mac(const char *in, char *out, size_t size)
{
    unsigned b[6] = {0};
    if (!in || !out || size < 18) return;
    if (sscanf(in, "%02x:%02x:%02x:%02x:%02x:%02x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) != 6) {
        out[0] = '\0';
        return;
    }
    snprintf(out, size, "%02X:%02X:%02X:%02X:%02X:%02X", b[5], b[4], b[3], b[2], b[1], b[0]);
}

static bool jk_bms_mac_matches(const char *configured, const char *seen)
{
    char reversed[18] = {0};
    if (!configured || !configured[0] || !seen || !seen[0]) return false;
    if (strcasecmp(configured, seen) == 0) return true;
    jk_bms_reverse_mac(configured, reversed, sizeof(reversed));
    return reversed[0] && strcasecmp(reversed, seen) == 0;
}

static void jk_bms_reset_session(void)
{
    s_terminating = false;
    s_notify_ready = false;
    s_handshake_sent = false;
    s_handshake_tries = 0;
    s_write_handle = 0;
    s_notify_handle = 0;
    s_svc_end = 0;
    s_frame_len = 0;
    s_notify_ready_at_ms = 0;
    portENTER_CRITICAL(&s_ready_mux);
    s_ready_count = 0;
    portEXIT_CRITICAL(&s_ready_mux);
    s_handshake_ms = 0;
    s_dsc_started = false;
    if (s_ble) {
        s_ble->char_handle = 0;
        s_ble->cccd_handle = 0;
    }
}

static void jk_bms_queue_frame_locked(const uint8_t *frame, uint64_t received_ms)
{
    uint8_t type = frame[4];
    if (s_ready_count >= JK_READY_MAX) {
        if (type != 0x01 && type != 0x03) {
            return;
        }
        int drop = -1;
        for (uint8_t i = 0; i < s_ready_count; i++) {
            if (s_ready[i].data[4] == 0x02) {
                drop = (int)i;
                break;
            }
        }
        if (drop < 0) drop = 0;
        if (drop + 1 < s_ready_count) {
            memmove(&s_ready[drop], &s_ready[drop + 1], sizeof(*s_ready) * (s_ready_count - drop - 1));
        }
        s_ready_count--;
    }
    s_ready[s_ready_count].received_ms = received_ms;
    memcpy(s_ready[s_ready_count].data, frame, 300);
    s_ready_count++;
}

static void jk_bms_feed_notify(const uint8_t *data, uint16_t len)
{
    if (!data || len == 0) return;
    for (uint16_t i = 0; i < len; i++) {
        if (s_frame_len < sizeof(s_frame)) {
            s_frame[s_frame_len++] = data[i];
        } else {
            memmove(s_frame, s_frame + 1, sizeof(s_frame) - 1);
            s_frame[sizeof(s_frame) - 1] = data[i];
            s_frame_len = sizeof(s_frame);
        }

        /* Frames are 300 bytes and usually arrive split across notifications.
         * Drop leading bytes, AT keepalives, and 20-byte command acks until
         * the JK header is at the front of the buffer. */
        while (s_frame_len >= 4 &&
               !(s_frame[0] == 0x55 && s_frame[1] == 0xAA && s_frame[2] == 0xEB && s_frame[3] == 0x90)) {
            size_t start = 1;
            for (; start + 3 < s_frame_len; start++) {
                if (s_frame[start] == 0x55 && s_frame[start + 1] == 0xAA &&
                    s_frame[start + 2] == 0xEB && s_frame[start + 3] == 0x90) {
                    break;
                }
            }
            if (start + 3 < s_frame_len) {
                memmove(s_frame, s_frame + start, s_frame_len - start);
                s_frame_len -= start;
            } else {
                size_t keep = s_frame_len < 3 ? s_frame_len : 3;
                memmove(s_frame, s_frame + (s_frame_len - keep), keep);
                s_frame_len = keep;
                break;
            }
        }

        if (s_frame_len >= 300 &&
            s_frame[0] == 0x55 && s_frame[1] == 0xAA && s_frame[2] == 0xEB && s_frame[3] == 0x90) {
            uint8_t computed_crc = jk_bms_crc8(s_frame, 299);
            if (computed_crc == s_frame[299]) {
                uint64_t received_ms = app_now_ms();
                portENTER_CRITICAL(&s_ready_mux);
                jk_bms_queue_frame_locked(s_frame, received_ms);
                portEXIT_CRITICAL(&s_ready_mux);
            } else {
                ESP_LOGW(TAG, "Frame CRC mismatch: type=0x%02x computed=0x%02x expected=0x%02x len=%u",
                         s_frame[4], computed_crc, s_frame[299], (unsigned)s_frame_len);
                syslog_client_warn("JK frame CRC mismatch: type=0x%02x computed=0x%02x expected=0x%02x",
                                    s_frame[4], computed_crc, s_frame[299]);
            }
            if (s_frame_len > 300) {
                memmove(s_frame, s_frame + 300, s_frame_len - 300);
            }
            s_frame_len -= 300;
        }
    }
}

static void jk_bms_record_scan_device(const struct ble_hs_adv_fields *fields, const ble_addr_t *addr, int8_t rssi)
{
    char mac[18] = {0};
    jk_bms_addr_to_mac(addr, mac, sizeof(mac));
    if (!mac[0]) return;

    app_state_take_lock();
    for (uint8_t i = 0; i < s_scan_count; i++) {
        if (strcmp(s_scan_devices[i].mac, mac) == 0) {
            s_scan_devices[i].rssi = rssi;
            s_scan_devices[i].last_seen_ms = app_now_ms();
            if (fields && fields->num_uuids16 > 0) s_scan_devices[i].has_ffe0 = true;
            if (fields && fields->name_len > 0) {
                jk_bms_copy_name(s_scan_devices[i].name, sizeof(s_scan_devices[i].name), fields->name, fields->name_len);
            }
            app_state_give_lock();
            ESP_LOGI(TAG, "Scan updated %s rssi=%d ffe0=%d", mac, rssi, s_scan_devices[i].has_ffe0);
            syslog_client_info("Scan updated %s rssi=%d ffe0=%d", mac, rssi, s_scan_devices[i].has_ffe0);
            return;
        }
    }
    if (s_scan_count < JK_BMS_MAX_SCAN_DEVICES) {
        jk_bms_scan_entry_t *e = &s_scan_devices[s_scan_count++];
        memset(e, 0, sizeof(*e));
        e->addr = *addr;
        strncpy(e->mac, mac, sizeof(e->mac) - 1);
        if (fields && fields->name_len > 0) {
            jk_bms_copy_name(e->name, sizeof(e->name), fields->name, fields->name_len);
        }
        e->rssi = rssi;
        e->last_seen_ms = app_now_ms();
        e->has_ffe0 = fields && fields->num_uuids16 > 0;
        ESP_LOGI(TAG, "Scan found %s rssi=%d ffe0=%d name=%s", mac, rssi, e->has_ffe0, e->name);
        syslog_client_info("Scan found %s rssi=%d ffe0=%d name=%s", mac, rssi, e->has_ffe0, e->name);
    } else {
        ESP_LOGW(TAG, "Scan list full (%d devices), ignoring %s", JK_BMS_MAX_SCAN_DEVICES, mac);
    }
    app_state_give_lock();
}

static void jk_bms_scan(void)
{
    uint8_t own_addr_type;
    struct ble_gap_disc_params params = {0};
    params.filter_duplicates = s_manual_scan ? 0 : 1;
    params.passive = 1;
    /* NimBLE treats 0/0 as 30 ms / 30 ms (100% duty), which starves SoftAP
     * association and beacons. Keep BLE scan well below Wi-Fi airtime. */
    params.itvl = BLE_GAP_SCAN_ITVL_MS(100);
    params.window = BLE_GAP_SCAN_WIN_MS(30);
    params.filter_policy = 0;
    params.limited = 0;
    if (ble_hs_id_infer_auto(0, &own_addr_type) != 0) {
        ESP_LOGW(TAG, "Failed to infer own address type");
        return;
    }
    if (ble_gap_disc_active()) {
        return;
    }
    ble_gap_disc(own_addr_type, BLE_HS_FOREVER, &params, jk_bms_gap_event, NULL);
}

static int jk_bms_gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
        case BLE_GAP_EVENT_DISC: {
            struct ble_hs_adv_fields fields = {0};
            bool has_ffe0 = false;
            if (event->disc.length_data > 0 &&
                ble_hs_adv_parse_fields(&fields, event->disc.data, event->disc.length_data) == 0) {
                for (int i = 0; i < fields.num_uuids16; i++) {
                    if (ble_uuid_u16(&fields.uuids16[i].u) == 0xFFE0) has_ffe0 = true;
                }
            }
            if (s_manual_scan) {
                /* Discovery mode: record every advertisement, never auto-connect. */
                jk_bms_record_scan_device(&fields, &event->disc.addr, event->disc.rssi);
                break;
            }
            if (has_ffe0 && !s_connecting && s_ble && s_ble->enabled && !s_ble->connected) {
                char seen[18] = {0};
                jk_bms_addr_to_mac(&event->disc.addr, seen, sizeof(seen));
                /* Connect only to the configured MAC. Do not auto-bind the first
                 * 0xFFE0 advertiser or write NVS from the GAP callback. */
                if (!s_ble->mac[0] || !jk_bms_mac_matches(s_ble->mac, seen)) {
                    break;
                }
                uint8_t own_addr_type;
                ble_hs_id_infer_auto(0, &own_addr_type);
                s_connecting = true;
                ble_gap_disc_cancel();
                if (ble_gap_connect(own_addr_type, &event->disc.addr, 30000, NULL, jk_bms_gap_event, NULL) != 0) {
                    s_connecting = false;
                }
            }
            break;
        }
        case BLE_GAP_EVENT_DISC_COMPLETE:
            /* Cancelling discovery to start a connection also raises this event.
             * Restarting the scan here races the connection and makes the BMS beep. */
            if (s_ble && !s_ble->connected && !s_connecting && !s_manual_scan) {
                if (s_ble->enabled && s_ble->mac[0]) jk_bms_scan();
            }
            break;
        case BLE_GAP_EVENT_CONNECT:
            s_connecting = false;
            if (event->connect.status != 0) {
                ESP_LOGW(TAG, "Connect failed status=%d", event->connect.status);
                break;
            }
            ESP_LOGI(TAG, "Connected conn_handle=%d", event->connect.conn_handle);
            syslog_client_info("JK connected conn_handle=%d", (int)event->connect.conn_handle);
            if (s_ble) {
                jk_bms_reset_session();
                app_state_take_lock();
                s_connected_at_ms = app_now_ms();
                s_ble->bms.last_cell_ms = 0;
                s_ble->conn_handle = event->connect.conn_handle;
                s_ble->connected = true;
                app_state_give_lock();
                ble_gattc_exchange_mtu(event->connect.conn_handle, NULL, NULL);
                ble_gattc_disc_svc_by_uuid(event->connect.conn_handle, (ble_uuid_t *)&JK_SVC_UUID, jk_bms_disc_svc_cb, NULL);
            }
            break;
        case BLE_GAP_EVENT_DISCONNECT:
            ESP_LOGI(TAG, "Disconnected conn_handle=%d reason=%d", event->disconnect.conn.conn_handle, event->disconnect.reason);
            syslog_client_info("JK disconnected conn_handle=%d reason=%d", (int)event->disconnect.conn.conn_handle, (int)event->disconnect.reason);
            s_connecting = false;
            jk_bms_reset_session();
            if (s_ble) {
                app_state_take_lock();
                s_connected_at_ms = 0;
                s_ble->bms.last_cell_ms = 0;
                s_ble->conn_handle = 0xFFFF;
                s_ble->connected = false;
                s_ble->bms.online = false;
                s_ble->bms.settings_valid = false;
                s_ble->bms.device_info_valid = false;
                app_state_give_lock();
            }
            break;
        case BLE_GAP_EVENT_NOTIFY_RX: {
            uint8_t buf[256] = {0};
            uint16_t len = 0;
            ble_hs_mbuf_to_flat(event->notify_rx.om, buf, sizeof(buf), &len);
            jk_bms_feed_notify(buf, len);
            break;
        }
        case BLE_GAP_EVENT_MTU:
            break;
        default:
            break;
    }
    return 0;
}

static int jk_bms_cccd_write_cb(uint16_t conn_handle, const struct ble_gatt_error *error, struct ble_gatt_attr *attr, void *arg)
{
    (void)conn_handle;
    (void)attr;
    (void)arg;
    if (error && error->status == 0) {
        s_notify_ready = true;
        s_notify_ready_at_ms = app_now_ms();
        ESP_LOGI(TAG, "Notifications enabled");
        syslog_client_info("JK notifications enabled");
    } else {
        ESP_LOGE(TAG, "Enable notify failed status=%d", error ? error->status : -1);
    }
    return 0;
}

static int jk_bms_disc_svc_cb(uint16_t conn_handle, const struct ble_gatt_error *error, const struct ble_gatt_svc *svc, void *arg)
{
    (void)arg;
    if (svc != NULL && error && error->status == 0) {
        ESP_LOGI(TAG, "Service discovered start=%u end=%u", svc->start_handle, svc->end_handle);
        syslog_client_info("JK service discovered start=%u end=%u", (unsigned)svc->start_handle, (unsigned)svc->end_handle);
        s_svc_end = svc->end_handle;
        ble_gattc_disc_all_chrs(conn_handle, svc->start_handle, svc->end_handle, jk_bms_disc_chr_cb, NULL);
        return 0;
    }
    if (svc == NULL && error && error->status != 0 && error->status != BLE_HS_EDONE) {
        ESP_LOGE(TAG, "Service discovery failed status=%d (no 0xFFE0 service)", error->status);
        syslog_client_error("JK service discovery failed status=%d", error->status);
    } else if (svc == NULL) {
        ESP_LOGW(TAG, "Service discovery completed with no service (status=%d)",
                 error ? error->status : -1);
    }
    return 0;
}

static int jk_bms_disc_chr_cb(uint16_t conn_handle, const struct ble_gatt_error *error, const struct ble_gatt_chr *chr, void *arg)
{
    (void)arg;
    if (chr != NULL && ble_uuid_u16(&chr->uuid.u) == 0xFFE1) {
        /* JK exposes two 0xFFE1 characteristics: write for commands, notify for frames. */
        if (chr->properties & (BLE_GATT_CHR_PROP_WRITE | BLE_GATT_CHR_PROP_WRITE_NO_RSP)) {
            s_write_handle = chr->val_handle;
            if (s_ble) s_ble->char_handle = chr->val_handle;
            ESP_LOGI(TAG, "Found write handle=%u", chr->val_handle);
        }
        if (chr->properties & BLE_GATT_CHR_PROP_NOTIFY) {
            s_notify_handle = chr->val_handle;
            ESP_LOGI(TAG, "Found notify handle=%u", chr->val_handle);
        }
    }
    if (chr != NULL && error && error->status != 0) {
        ESP_LOGE(TAG, "Characteristic discovery error status=%d", error->status);
    }
    if (!s_dsc_started && (chr == NULL || (error && error->status == BLE_HS_EDONE))) {
        if (s_notify_handle == 0 || s_write_handle == 0) {
            ESP_LOGE(TAG, "JK characteristics missing write=%u notify=%u", s_write_handle, s_notify_handle);
            return 0;
        }
        s_dsc_started = true;
        uint16_t end = s_svc_end ? s_svc_end : (uint16_t)(s_notify_handle + 2);
        ble_gattc_disc_all_dscs(conn_handle, s_notify_handle, end, jk_bms_disc_dsc_cb, NULL);
    }
    return 0;
}

static int jk_bms_disc_dsc_cb(uint16_t conn_handle, const struct ble_gatt_error *error, uint16_t chr_val_handle, const struct ble_gatt_dsc *dsc, void *arg)
{
    (void)chr_val_handle;
    (void)arg;
    if (dsc != NULL && ble_uuid_u16(&dsc->uuid.u) == 0x2902) {
        ESP_LOGI(TAG, "Found CCCD handle=%u, enabling notify", dsc->handle);
        if (s_ble) s_ble->cccd_handle = dsc->handle;
        uint8_t value[2] = {0x01, 0x00};
        ble_gattc_write_flat(conn_handle, dsc->handle, value, sizeof(value), jk_bms_cccd_write_cb, NULL);
    } else if (dsc == NULL && error && error->status != 0 && error->status != BLE_HS_EDONE) {
        ESP_LOGE(TAG, "Descriptor discovery failed status=%d (CCCD 0x2902 not found)", error->status);
    } else if (dsc == NULL && s_ble && s_ble->cccd_handle == 0) {
        ESP_LOGE(TAG, "CCCD 0x2902 not found status=%d", error ? error->status : -1);
        syslog_client_error("JK CCCD 0x2902 not found status=%d", error ? error->status : -1);
    }
    return 0;
}

esp_err_t jk_bms_ble_send_cmd(uint8_t cmd)
{
    uint16_t handle = s_write_handle ? s_write_handle : (s_ble ? s_ble->char_handle : 0);
    if (!s_ble || !s_ble->connected || handle == 0) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t frame[20] = {0xAA, 0x55, 0x90, 0xEB, cmd, 0x00, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, s_counter++, 0x00, 0x00, 0x00};
    frame[19] = jk_bms_crc8(frame, 19);
    esp_err_t err = ble_gattc_write_no_rsp_flat(s_ble->conn_handle, handle, frame, sizeof(frame));
    if (err != 0) {
        ESP_LOGE(TAG, "Write cmd 0x%02x failed: %d", cmd, err);
        return err;
    }
    ESP_LOGI(TAG, "Sent cmd 0x%02x counter=%u", cmd, s_counter - 1);
    return ESP_OK;
}

esp_err_t jk_bms_ble_request_settings(void)
{
    return jk_bms_ble_send_cmd(0x96);
}

esp_err_t jk_bms_ble_request_device_info(void)
{
    return jk_bms_ble_send_cmd(0x97);
}

esp_err_t jk_bms_ble_write_register(uint8_t address, uint32_t value, uint8_t length)
{
    uint16_t handle = s_write_handle ? s_write_handle : (s_ble ? s_ble->char_handle : 0);
    if (!s_ble || !s_ble->connected || handle == 0) {
        return ESP_ERR_INVALID_STATE;
    }
    if (length != 1 && length != 4) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t frame[20] = {0xAA, 0x55, 0x90, 0xEB, address, length, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, s_counter++, 0x00, 0x00, 0x00};
    frame[6] = (uint8_t)(value & 0xFF);
    if (length == 4) {
        frame[7] = (uint8_t)((value >> 8) & 0xFF);
        frame[8] = (uint8_t)((value >> 16) & 0xFF);
        frame[9] = (uint8_t)((value >> 24) & 0xFF);
    }
    frame[19] = jk_bms_crc8(frame, 19);
    esp_err_t err = ble_gattc_write_no_rsp_flat(s_ble->conn_handle, handle, frame, sizeof(frame));
    if (err != 0) {
        ESP_LOGE(TAG, "Write register 0x%02x failed: %d", address, err);
        return err;
    }
    ESP_LOGI(TAG, "Wrote register 0x%02x value=%lu length=%u", address, (unsigned long)value, length);
    return ESP_OK;
}

esp_err_t jk_bms_ble_write_u32(uint8_t address, uint32_t value)
{
    return jk_bms_ble_write_register(address, value, 4);
}

bool jk_bms_ble_is_connected(void)
{
    return s_ble && s_ble->connected;
}

static void jk_bms_connect_addr(const ble_addr_t *addr, const char *mac)
{
    if (!addr) return;
    if (s_ble) {
        s_ble->enabled = true;
    }
    if (s_ble && mac && mac[0]) {
        strncpy(s_ble->mac, mac, sizeof(s_ble->mac) - 1);
        s_ble->mac[sizeof(s_ble->mac) - 1] = '\0';
        if (g_state) {
            strncpy(g_state->jk_bms.mac, mac, sizeof(g_state->jk_bms.mac) - 1);
            g_state->jk_bms.mac[sizeof(g_state->jk_bms.mac) - 1] = '\0';
            g_state->jk_bms.enabled = true;
            settings_save_jk_bms();
        }
    } else if (g_state) {
        g_state->jk_bms.enabled = true;
        settings_save_jk_bms();
    }
    if (s_ble && s_ble->connected && s_ble->conn_handle != 0xFFFF) {
        ble_gap_terminate(s_ble->conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
    ble_gap_disc_cancel();
    s_connecting = true;
    uint8_t own_addr_type = BLE_OWN_ADDR_PUBLIC;
    ble_hs_id_infer_auto(0, &own_addr_type);
    if (ble_gap_connect(own_addr_type, addr, 30000, NULL, jk_bms_gap_event, NULL) != 0) {
        s_connecting = false;
    }
}

void jk_bms_ble_connect_by_mac(const char *mac)
{
    if (!mac || !strlen(mac)) return;
    ble_addr_t addr = {0};
    uint16_t tmp[6] = {0};
    if (sscanf(mac, "%hx:%hx:%hx:%hx:%hx:%hx", &tmp[0], &tmp[1], &tmp[2], &tmp[3], &tmp[4], &tmp[5]) != 6) {
        ESP_LOGW(TAG, "Invalid MAC format: %s", mac);
        return;
    }

    /* Prefer the address captured during scan, including its public/random type. */
    for (uint8_t i = 0; i < s_scan_count; i++) {
        if (jk_bms_mac_matches(mac, s_scan_devices[i].mac)) {
            jk_bms_connect_addr(&s_scan_devices[i].addr, s_scan_devices[i].mac);
            return;
        }
    }

    addr.val[5] = tmp[0] & 0xFF;
    addr.val[4] = tmp[1] & 0xFF;
    addr.val[3] = tmp[2] & 0xFF;
    addr.val[2] = tmp[3] & 0xFF;
    addr.val[1] = tmp[4] & 0xFF;
    addr.val[0] = tmp[5] & 0xFF;
    addr.type = ((addr.val[5] & 0xC0) == 0xC0) ? BLE_ADDR_RANDOM : BLE_ADDR_PUBLIC;
    jk_bms_connect_addr(&addr, mac);
}

void jk_bms_ble_start_scan(void)
{
    if (s_manual_scan) return;
    s_manual_scan = true;
    s_scan_state = 1;
    jk_bms_scan();
}

void jk_bms_ble_stop_scan(void)
{
    ble_gap_disc_cancel();
    s_manual_scan = false;
    s_scan_state = 0;
}

bool jk_bms_ble_is_scanning(void)
{
    return s_manual_scan;
}

uint8_t jk_bms_ble_get_scan_count(void)
{
    return s_scan_count;
}

esp_err_t jk_bms_ble_get_scan_devices(jk_bms_scan_entry_t *out, uint8_t max, uint8_t *count_out)
{
    if (!out || !count_out || max == 0) return ESP_ERR_INVALID_ARG;
    app_state_take_lock();
    uint8_t n = s_scan_count < max ? s_scan_count : max;
    for (uint8_t i = 0; i < n; i++) out[i] = s_scan_devices[i];
    *count_out = s_scan_count;
    app_state_give_lock();
    return ESP_OK;
}

esp_err_t jk_bms_ble_connect_scan_index(int index)
{
    if (index < 0 || index >= s_scan_count) return ESP_ERR_INVALID_ARG;
    app_state_take_lock();
    jk_bms_scan_entry_t entry = s_scan_devices[index];
    app_state_give_lock();
    if (!entry.mac[0]) return ESP_ERR_INVALID_ARG;
    s_manual_scan = false;
    s_scan_state = 0;
    ble_gap_disc_cancel();
    jk_bms_connect_addr(&entry.addr, entry.mac);
    return ESP_OK;
}

void jk_bms_ble_clear_scan(void)
{
    app_state_take_lock();
    s_scan_count = 0;
    memset(s_scan_devices, 0, sizeof(s_scan_devices));
    app_state_give_lock();
}

void jk_bms_ble_disconnect(void)
{
    /* Disable first so the scan task and discovery callback cannot reconnect. */
    if (s_ble) {
        app_state_take_lock();
        s_ble->enabled = false;
        s_ble->bms.last_cell_ms = 0;
        s_ble->bms.online = false;
        s_ble->bms.settings_valid = false;
        s_ble->bms.device_info_valid = false;
        app_state_give_lock();
    }
    if (g_state) {
        g_state->jk_bms.enabled = false;
        settings_save_jk_bms();
    }
    s_manual_scan = false;
    s_scan_state = 0;
    s_connecting = false;
    ble_gap_disc_cancel();
    ble_gap_conn_cancel();
    if (s_ble && s_ble->conn_handle != 0xFFFF) {
        ble_gap_terminate(s_ble->conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
    jk_bms_log("JK-BMS disconnected and disabled");
}

static void jk_bms_terminate_once(void)
{
    if (!s_ble || s_terminating) return;
    if (s_ble->conn_handle != 0xFFFF) {
        s_terminating = true;
        ESP_LOGW(TAG, "Terminating JK-BMS connection (once) to rescan");
        ble_gap_terminate(s_ble->conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
}

void jk_bms_host_task(void *arg)
{
    (void)arg;
    nimble_port_run();
}

void jk_bms_ble_task(void *arg)
{
    (void)arg;
    while (true) {
        while (true) {
            jk_ready_frame_t frame;
            bool have = false;
            portENTER_CRITICAL(&s_ready_mux);
            if (s_ready_count > 0) {
                frame = s_ready[0];
                if (s_ready_count > 1) {
                    memmove(&s_ready[0], &s_ready[1], sizeof(*s_ready) * (s_ready_count - 1));
                }
                s_ready_count--;
                have = true;
            }
            portEXIT_CRITICAL(&s_ready_mux);
            if (!have) break;
            jk_bms_ble_parse_frame(frame.data, sizeof(frame.data), frame.received_ms);
        }
        if (s_ble && s_ble->connected && !s_ota_paused) {
            uint64_t now = app_now_ms();
            /* v1.1.9: if connected but GATT discovery / CCCD notify never
             * completed, the handshake can never be sent. Terminate after
             * 10 s instead of looping forever connected. */
            if (!s_notify_ready && s_connected_at_ms &&
                (now - s_connected_at_ms) > JK_NOTIFY_TIMEOUT_MS) {
                ESP_LOGE(TAG, "GATT notify not ready %llu ms after connect (svc_end=%u write=%u notify=%u dsc_started=%d); terminating to rescan",
                         (unsigned long long)(now - s_connected_at_ms),
                         (unsigned)s_svc_end, (unsigned)s_write_handle, (unsigned)s_notify_handle, (int)s_dsc_started);
                jk_bms_terminate_once();
            } else if (s_notify_ready && !s_handshake_sent) {
                /* JK beeps on every command write. Send the startup pair once
                 * notifications are on; cell info then streams by itself. */
                ESP_LOGI(TAG, "Handshake attempt %u: sending 0x96 (settings) + 0x97 (device info)", s_handshake_tries + 1);
                syslog_client_info("JK handshake attempt %u: sending 0x96 (settings) + 0x97 (device info)", (unsigned)(s_handshake_tries + 1));
                jk_bms_ble_request_settings();
                vTaskDelay(400 / portTICK_PERIOD_MS);
                jk_bms_ble_request_device_info();
                s_handshake_sent = true;
                s_handshake_tries++;
                s_handshake_ms = app_now_ms();
            } else if (s_handshake_sent && !s_ble->bms.online &&
                       (now - s_handshake_ms) > JK_HANDSHAKE_RETRY_MS && s_handshake_tries < JK_HANDSHAKE_MAX_TRIES) {
                ESP_LOGW(TAG, "No JK frames after handshake attempt %u, retrying (try %u/%u after %llu ms)",
                         s_handshake_tries, s_handshake_tries + 1, JK_HANDSHAKE_MAX_TRIES,
                         (unsigned long long)(now - s_handshake_ms));
                s_handshake_sent = false;
            } else if (s_handshake_sent && !s_ble->bms.online &&
                       (now - s_handshake_ms) > JK_HANDSHAKE_GIVE_UP_MS && s_handshake_tries >= JK_HANDSHAKE_MAX_TRIES) {
                ESP_LOGW(TAG, "No JK frames after %u handshake attempts over %llu ms, reconnecting",
                         s_handshake_tries, (unsigned long long)(now - s_handshake_ms));
                jk_bms_terminate_once();
            }
        } else if (!s_manual_scan && !s_connecting && !s_ota_paused) {
            /* Auto-scan only when a BMS MAC is configured. Scanning with no
             * target keeps the shared 2.4 GHz radio off the SoftAP.
             * Deferred while OTA is paused (1.3.0-rc3). */
            if (s_ble && s_ble->enabled && s_ble->mac[0] && !s_ble->connected) {
                jk_bms_scan();
            }
        }
        boot_diag_sample_stack(BOOT_STACK_JK_BMS);
        vTaskDelay(1000 / portTICK_PERIOD_MS);
    }
}
