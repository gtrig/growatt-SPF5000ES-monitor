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
    float today_kwh, total_kwh, load_today_kwh, grid_today_kwh, grid_chr_today_kwh;
    int holding_0;
    int output_config;
    int charge_config;
    int battery_type;
    bool jk_seen;
    bool jk_online;
    /* SOC-specific freshness: set only when the state-of-charge topic itself
     * arrives, so other JK messages (current, voltage, switches) cannot
     * make a stale/unreceived SOC appear fresh and show 0%. */
    bool soc_seen;
    uint32_t soc_ms;
    float soc, batt_v, batt_a, batt_w, mos_temp;
    float avg_cell, delta, min_cell, max_cell;
    float cell_v[16];
    int cell_count;
    bool charging, discharging, balancing;
    bool charge_sw, discharge_sw, emergency_sw;
    bool charge_sw_seen, discharge_sw_seen, emergency_sw_seen;
    char bms_errors[160];
    char last_cmd[48];
    /* 1.3.2-rc1: trend-only estimate from the inverter. time_to_full_h /
     * time_to_empty_h are hours (-1.0f = no estimate for that direction),
     * estimate_valid gates freshness with JK_FRESH_MS, estimate_ms is
     * when the estimate topic was last received. No remaining/nominal
     * capacity parsing on the display: it only consumes the precomputed
     * estimate. */
    float time_to_full_h;
    float time_to_empty_h;
    bool estimate_valid;
    uint32_t estimate_ms;
} device_live_t;

/* Initialises the model mutexes, the PSRAM message queue, and resets all devices. */
void model_init(void);
/* Takes the model mutex (blocks until free). */
void model_lock(void);
/* Releases the model mutex. */
void model_unlock(void);
/* Returns NULL on invalid index (no silent fallback to device 0). */
device_live_t *model_device(int index);
/* Clears one device to its default state (status -1, no data). */
void model_reset_device(int index);
/* Non-blocking MQTT ingress: enqueue a raw message (callback returns
 * immediately, no model lock, no JSON parse). A worker task drains the
 * queue and parses into a temporary snapshot, taking the model lock only
 * for the final copy. */
/* Non-blocking: copies a raw MQTT message into the queue; drops it if full or contended. */
void model_enqueue_topic(const char *topic, int topic_len, const char *payload, int payload_len);
/* Drains the message queue, applying each message in order. */
void model_process_queue(void);
/* Classifies a device as OFFLINE/STALE/FAULT/LIVE from snapshot age and status. */
device_view_state_t model_view_state(int index, uint32_t now_ms);
/* Maps a status code to its human-readable string. */
const char *model_status_text(int code);
/* Maps an output_config value to its human-readable string. */
const char *model_output_cfg(int code);
/* Maps a charge_config value to its human-readable string. */
const char *model_charge_cfg(int code);
