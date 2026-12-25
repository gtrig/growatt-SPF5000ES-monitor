#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "settings.h"

typedef enum {
    DEV_VIEW_OFFLINE = 0,
    DEV_VIEW_LIVE,
    DEV_VIEW_STALE,
    DEV_VIEW_FAULT
} device_view_state_t;

typedef struct {
    bool metrics_valid;
    uint32_t metrics_ms;
    uint32_t jk_ms;
    char mqtt_status[40];
    char errors[160];
    int status_code;
    float pv_v, pv_w, pv_a;
    float load_w, load_pct, out_v, out_hz;
    float grid_v, grid_hz, ac_chg, ac_in;
    float inv_temp, dcdc, buck;
    float today_kwh, total_kwh, load_today_kwh;
    int holding_0;
    int output_config;
    int charge_config;
    int battery_type;
    bool jk_seen;
    bool jk_online;
    float soc, batt_v, batt_a, batt_w, mos_temp;
    float avg_cell, delta, min_cell, max_cell;
    float cell_v[16];
    int cell_count;
    bool charging, discharging, balancing;
    bool charge_sw, discharge_sw, emergency_sw;
    bool charge_sw_seen, discharge_sw_seen, emergency_sw_seen;
    char bms_errors[160];
    char last_cmd[48];
} device_live_t;

void model_init(void);
void model_lock(void);
void model_unlock(void);
/* Returns NULL on invalid index (no silent fallback to device 0). */
device_live_t *model_device(int index);
void model_reset_device(int index);
/* Non-blocking MQTT ingress: enqueue a raw message (callback returns
 * immediately, no model lock, no JSON parse). A worker task drains the
 * queue and parses into a temporary snapshot, taking the model lock only
 * for the final copy. */
void model_enqueue_topic(const char *topic, int topic_len, const char *payload, int payload_len);
void model_process_queue(void);
device_view_state_t model_view_state(int index, uint32_t now_ms);
const char *model_status_text(int code);
const char *model_output_cfg(int code);
const char *model_charge_cfg(int code);
