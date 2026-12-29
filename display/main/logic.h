#pragma once

/* Pure, LVGL- and settings-free logic. No LVGL, settings, or esp_timer
 * dependencies: only device_live_t / device_view_state_t from model.h. */

#include <stdbool.h>
#include <stdint.h>

#include "model.h"

/* Data freshness / battery thresholds used by the pure helpers.
 * Both were 15/20 s, so a slightly slower poll (e.g. after the MQTT queue
 * fix) marked data STALE even though it was fresh — ~1 min tolerates it. */
#define JK_FRESH_MS 60000u
#define METRICS_STALE_MS 60000u
#define BATTERY_CURRENT_THRESHOLD_A 0.2f
#define FLOW_POWER_MIN_W 15
#define FLOW_VOLTAGE_MIN_V 50

typedef enum {
    CMD_START,
    CMD_STOP,
    CMD_NOW,
    CMD_ON,
    CMD_OFF,
    CMD_RESET,
    CMD_PRIO_SBU,
    CMD_PRIO_SOLAR,
    CMD_PRIO_UTILITY,
    CMD_PRIO_SUB,
    CMD_CHARGER_SOLAR,
    CMD_CHARGER_SOLAR_UTILITY,
    CMD_CHARGER_ONLY_SOLAR,
    CMD_CHG_ON,
    CMD_CHG_OFF,
    CMD_DIS_ON,
    CMD_DIS_OFF,
    CMD_EMG_ON,
    CMD_EMG_OFF
} cmd_id_t;

typedef struct {
    bool pv, grid, batt_to_inv, inv_to_batt, load, bypass;
    const char *load_from;
    const char *batt;
    char story[128];
} flow_info_t;

/* Returns true if JK data was seen within JK_FRESH_MS of now. */
bool jk_fresh(const device_live_t *d, uint32_t now);
/* Returns true only if the SOC topic itself was seen within JK_FRESH_MS.
 * jk_fresh() must not be used for SOC: other JK messages (current, voltage,
 * switches) update jk_ms without carrying a SOC value. */
bool soc_fresh(const device_live_t *d, uint32_t now);
/* Derives charging from the current sign, falling back to the MOSFET flag near zero. */
bool battery_is_charging(const device_live_t *d);
/* Derives discharging from the current sign, falling back to the MOSFET flag near zero. */
bool battery_is_discharging(const device_live_t *d);
/* Formats the trend estimate into out: "ETA full 2h 15m" when charging,
 * "ETA empty 3h 40m" when discharging, otherwise "—". Uses the estimate
 * only when estimate_valid and estimate_ms is within JK_FRESH_MS of now;
 * 100%/0% SOC with a valid estimate formats as 0h 0m. */
void battery_time_estimate_text(const device_live_t *d, uint32_t now, char *out, size_t out_size);
/* View-1 ETA block companion: caption is "ETA FULL" / "ETA EMPTY" / "ETA"
 * from the same charge/discharge helpers; value is "2h 15m" / "3h 40m"
 * from the same estimate gate as battery_time_estimate_text(), or "-"
 * when idle, stale, or no matching estimate. Does not invent a new
 * estimator. */
void battery_eta_block(const device_live_t *d, uint32_t now,
                       char *caption, size_t caption_size,
                       char *value, size_t value_size);

/* has_bms is whether the device has a JK prefix configured (settings lookup
 * is done by the caller). jk_fresh() still decides freshness. */
/* Computes power-flow flags and story from the device snapshot and view state. */
flow_info_t flows_for(bool has_bms, device_view_state_t st, const device_live_t *d, uint32_t now);

/* Returns the number of home pages for `shown` devices at `count` per page
 * (ceil(shown / count)); 0 when no devices are shown, 1 when count is invalid
 * (<=0) or covers all devices. */
int home_page_count(int shown, int count);
/* Returns the home layout view for a page with `page_count` cards:
 * 0 (no cards), 1 = single-device, 2 = dual, 3 = grid. */
int home_view_for_page(int page_count);
/* Returns the wrapped home page after applying `delta` from `current` among
 * `pages` pages (circular pagination: stepping past the last page wraps to
 * page 0 and stepping before page 0 wraps to the last page). Returns
 * `current` when `pages <= 1` or `delta == 0`. Pure; caller preserves the
 * sign of `delta` for animation direction. */
int home_next_page(int current, int pages, int delta);
/* Returns the short label for a home_count value, e.g. "1 device", "2 devices",
 * "4 devices"; "All" for any other value. */
const char *home_count_label(int count);

/* Returns whether the command targets a JK-BMS device. */
bool cmd_uses_jk(cmd_id_t cmd);
/* Returns whether the command is a strong/irreversible action. */
bool cmd_is_strong(cmd_id_t cmd);
/* Returns the MQTT leaf for the command (default "reset"). */
const char *cmd_leaf(cmd_id_t cmd);
/* Returns the command word for the payload (default "reset"). */
const char *cmd_word(cmd_id_t cmd);
/* Returns the confirmation-dialog title for the command. */
const char *cmd_title(cmd_id_t cmd);
