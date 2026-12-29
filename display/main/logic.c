/* Pure logic (no LVGL/settings): freshness, battery state, power flow, command table. */

#include "logic.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* Returns true if JK data was seen within JK_FRESH_MS of now. */
bool jk_fresh(const device_live_t *d, uint32_t now)
{
    return d->jk_seen && (now - d->jk_ms) <= JK_FRESH_MS;
}

/* Returns true only if the SOC topic itself was seen within JK_FRESH_MS. */
bool soc_fresh(const device_live_t *d, uint32_t now)
{
    return d->soc_seen && (now - d->soc_ms) <= JK_FRESH_MS;
}

/* Derive charging/discharging from the battery current sign (positive =
 * charging, negative = discharging), falling back to the MOSFET flags
 * when the current is near zero. The flags alone can conflict (e.g.
 * a -4.1 A reading while the charge MOSFET flag is ON) and report CHG
 * while the battery is actually discharging. */
/* Derives charging from the current sign, falling back to the MOSFET flag near zero. */
bool battery_is_charging(const device_live_t *d)
{
    if (fabsf(d->batt_a) > BATTERY_CURRENT_THRESHOLD_A) return d->batt_a > 0.0f;
    return d->charging;
}

/* Derives discharging from the current sign, falling back to the MOSFET flag near zero. */
bool battery_is_discharging(const device_live_t *d)
{
    if (fabsf(d->batt_a) > BATTERY_CURRENT_THRESHOLD_A) return d->batt_a < 0.0f;
    return d->discharging;
}

/* Shared estimate gate used by both ETA formatters: true when the
 * MQTT/display freshness rule (estimate_valid + JK_FRESH_MS) holds
 * and the matching full/empty hour field is >= 0 for the current
 * charge/discharge direction. Writes rounded minutes and to_full. */
static bool battery_estimate_minutes(const device_live_t *d, uint32_t now,
                                     int *minutes, bool *to_full)
{
    if (!d || !d->estimate_valid || d->estimate_ms == 0 ||
        (now - d->estimate_ms) > JK_FRESH_MS) {
        return false;
    }
    float hours = -1.0f;
    if (battery_is_charging(d) && d->time_to_full_h >= 0.0f) {
        hours = d->time_to_full_h;
        if (to_full) *to_full = true;
    } else if (battery_is_discharging(d) && d->time_to_empty_h >= 0.0f) {
        hours = d->time_to_empty_h;
        if (to_full) *to_full = false;
    } else {
        return false;
    }
    /* Reject non-finite or absurd MQTT hours (near-zero slope). 1000 h
     * is 100 % / 0.1 %/h, the inverter minimum usable slope. */
    if (!isfinite(hours) || hours > 1000.0f) {
        return false;
    }
    int total_minutes = (int)lroundf(hours * 60.0f);
    if (total_minutes < 0) total_minutes = 0;
    if (minutes) *minutes = total_minutes;
    return true;
}

/* Formats the trend estimate into out. */
void battery_time_estimate_text(const device_live_t *d, uint32_t now, char *out, size_t out_size)
{
    if (!out || out_size == 0) return;
    out[0] = '\0';
    int total_minutes = 0;
    bool to_full = false;
    if (!battery_estimate_minutes(d, now, &total_minutes, &to_full)) {
        snprintf(out, out_size, "—");
        return;
    }
    snprintf(out, out_size, to_full ? "ETA full %dh %dm" : "ETA empty %dh %dm",
             total_minutes / 60, total_minutes % 60);
}

/* View-1 caption + time value from the same helpers as the line formatter. */
void battery_eta_block(const device_live_t *d, uint32_t now,
                       char *caption, size_t caption_size,
                       char *value, size_t value_size)
{
    if (caption && caption_size) caption[0] = '\0';
    if (value && value_size) value[0] = '\0';
    bool charging = d && battery_is_charging(d);
    bool discharging = d && !charging && battery_is_discharging(d);
    if (caption && caption_size) {
        snprintf(caption, caption_size, charging ? "ETA FULL" :
                 discharging ? "ETA EMPTY" : "ETA");
    }
    if (!value || value_size == 0) return;
    int total_minutes = 0;
    if (!battery_estimate_minutes(d, now, &total_minutes, NULL)) {
        snprintf(value, value_size, "-");
        return;
    }
    snprintf(value, value_size, "%dh %dm", total_minutes / 60, total_minutes % 60);
}

/* Computes power-flow flags and story from the device snapshot and view state. */
flow_info_t flows_for(bool has_bms, device_view_state_t st, const device_live_t *d, uint32_t now)
{
    flow_info_t f = {0};
    f.load_from = "Unknown";
    f.batt = "Unknown";
    strncpy(f.story, "No inverter data, so power flow is unknown.", sizeof(f.story) - 1);
    if (st == DEV_VIEW_OFFLINE) return f;
    if (d->status_code == 3) {
        f.load_from = "Stopped";
        f.batt = "Stopped";
        strncpy(f.story, "The inverter is in fault. Power flow is stopped.", sizeof(f.story) - 1);
        return f;
    }
    int code = d->status_code;
    f.pv = d->pv_w >= FLOW_POWER_MIN_W && (code == 1 || code == 5 || code == 7 || code == 8 || code == 9 || code == 12);
    bool grid_charge = d->ac_chg >= FLOW_POWER_MIN_W || code == 6 || code == 7 || code == 8 || code == 10;
    f.bypass = code >= 8 && code <= 11;
    bool grid_support = code == 1 && (d->ac_in >= FLOW_POWER_MIN_W || d->grid_v > FLOW_VOLTAGE_MIN_V);
    f.grid = (grid_charge || f.bypass || grid_support) && d->grid_v > FLOW_VOLTAGE_MIN_V;
    f.load = d->load_w >= FLOW_POWER_MIN_W || (f.bypass && d->out_v > FLOW_VOLTAGE_MIN_V);
    bool bms = has_bms && jk_fresh(d, now);
    if (bms) {
        bool chg = battery_is_charging(d);
        bool dis = battery_is_discharging(d);
        f.inv_to_batt = chg;
        f.batt_to_inv = dis && !chg;
        f.batt = chg ? "Charging" : dis ? "Discharging" : "Idle";
    } else {
        f.batt = has_bms ? "BMS stale" : "No BMS";
    }
    if (code == 0 && !f.load) f.load_from = "No load (standby)";
    else if (f.bypass) f.load_from = f.pv && code != 11 ? "Grid bypass, with solar charging" : "Grid (bypass)";
    else if (code == 1) f.load_from = f.pv && f.grid ? "Solar and grid" : (f.pv ? "Solar" : "Grid");
    else if (code == 2) f.load_from = "Battery";
    else if (code == 12) f.load_from = f.pv ? "Solar and battery" : "Battery";
    else if (f.load) f.load_from = "Inverter";
    else f.load_from = "No load";

    if (code == 0) strncpy(f.story, "The inverter is in standby. Nothing is feeding a load.", sizeof(f.story) - 1);
    else if (code == 2) snprintf(f.story, sizeof(f.story), "The battery is feeding the %d W load.", (int)lroundf(d->load_w));
    else if (code == 5) strncpy(f.story, f.load ? "Solar is charging the battery and feeding the load." : "The inverter is charging the battery. The load is idle.", sizeof(f.story) - 1);
    else if (f.load && strstr(f.load_from, " and ")) {
        /* "Solar and battery" / "Solar and grid" take "are", not "is" */
        snprintf(f.story, sizeof(f.story), "%s are feeding the load.", f.load_from);
    } else snprintf(f.story, sizeof(f.story), "%s is feeding the load.", f.load ? f.load_from : model_status_text(code));
    if (st == DEV_VIEW_STALE) {
        char tmp[160];
        snprintf(tmp, sizeof(tmp), "Last good reading: %.120s", f.story);
        strncpy(f.story, tmp, sizeof(f.story) - 1);
    }
    return f;
}

typedef struct {
    cmd_id_t id;
    const char *leaf;
    const char *word;
    const char *title;
    bool uses_jk;
    bool strong;
} cmd_def_t;

static const cmd_def_t cmd_defs[] = {
    { CMD_START, "polling", "start", "Start polling?", false, false },
    { CMD_STOP, "polling", "stop", "Stop polling?", false, false },
    { CMD_NOW, "poll", "now", "Poll now?", false, false },
    { CMD_ON, "toggle", "on", "Turn output on?", false, true },
    { CMD_OFF, "toggle", "off", "Turn output off?", false, true },
    { CMD_RESET, "reset", "reset", "Reboot inverter ESP?", false, true },
    { CMD_PRIO_SBU, "output", "sbu", "Set priority to SBU?", false, false },
    { CMD_PRIO_SOLAR, "output", "solar", "Set priority to solar first?", false, false },
    { CMD_PRIO_UTILITY, "output", "utility", "Set priority to utility first?", false, false },
    { CMD_PRIO_SUB, "output", "sub", "Set priority to SUB?", false, false },
    { CMD_CHARGER_SOLAR, "charger", "solar", "Set charger to solar first?", false, false },
    { CMD_CHARGER_SOLAR_UTILITY, "charger", "solarutility", "Set charger to solar and utility?", false, false },
    { CMD_CHARGER_ONLY_SOLAR, "charger", "onlysolar", "Set charger to only solar?", false, false },
    { CMD_CHG_ON, "charging", "on", "Turn charge on?", true, false },
    { CMD_CHG_OFF, "charging", "off", "Turn charge off?", true, false },
    { CMD_DIS_ON, "discharging", "on", "Turn discharge on?", true, false },
    { CMD_DIS_OFF, "discharging", "off", "Turn discharge off?", true, true },
    { CMD_EMG_ON, "emergency", "on", "Turn emergency mode on?", true, true },
    { CMD_EMG_OFF, "emergency", "off", "Turn emergency mode off?", true, false },
};

/* Returns the number of home pages for `shown` devices at `count` per page
 * (ceil(shown / count)); 0 when no devices are shown, 1 when count is invalid
 * (<=0) or covers all devices. */
int home_page_count(int shown, int count)
{
    if (shown <= 0) return 0;
    if (count <= 0) return 1;
    return (shown + count - 1) / count;
}

/* Returns the home layout view for a page with `page_count` cards:
 * 0 (no cards), 1 = single-device, 2 = dual, 3 = grid. */
int home_view_for_page(int page_count)
{
    if (page_count <= 0) return 0;
    if (page_count == 1) return 1;
    if (page_count == 2) return 2;
    return 3;
}

/* Returns the wrapped home page after applying `delta` from `current` among
 * `pages` pages (circular pagination). */
int home_next_page(int current, int pages, int delta)
{
    if (pages <= 1 || delta == 0) return current;
    int next = (current + delta) % pages;
    if (next < 0) next += pages;
    return next;
}

/* Returns the short label for a home_count value, e.g. "1 device", "2 devices",
 * "4 devices"; "All" for any other value. */
const char *home_count_label(int count)
{
    switch (count) {
        case 1: return "1 device";
        case 2: return "2 devices";
        case 4: return "4 devices";
        default: return "All";
    }
}

/* Looks up a command definition by id in the cmd_defs table. */
static const cmd_def_t *cmd_def(cmd_id_t cmd)
{
    for (size_t i = 0; i < sizeof(cmd_defs) / sizeof(cmd_defs[0]); i++) {
        if (cmd_defs[i].id == cmd) return &cmd_defs[i];
    }
    return NULL;
}

/* Returns whether the command targets a JK-BMS device. */
bool cmd_uses_jk(cmd_id_t cmd)
{
    const cmd_def_t *def = cmd_def(cmd);
    return def && def->uses_jk;
}

/* Returns whether the command is a strong/irreversible action. */
bool cmd_is_strong(cmd_id_t cmd)
{
    const cmd_def_t *def = cmd_def(cmd);
    return def && def->strong;
}

/* Returns the MQTT leaf for the command (default "reset"). */
const char *cmd_leaf(cmd_id_t cmd)
{
    const cmd_def_t *def = cmd_def(cmd);
    return def ? def->leaf : "reset";
}

/* Returns the command word for the payload (default "reset"). */
const char *cmd_word(cmd_id_t cmd)
{
    const cmd_def_t *def = cmd_def(cmd);
    return def ? def->word : "reset";
}

/* Returns the confirmation-dialog title for the command. */
const char *cmd_title(cmd_id_t cmd)
{
    const cmd_def_t *def = cmd_def(cmd);
    return def ? def->title : "Reboot inverter ESP?";
}
