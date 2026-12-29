/* Device detail screens: Inverter, Battery, Controls tabs, dialog and refresh. */

#include "ui_device.h"

#include "ui_common.h"
#include "ui_state.h"
#include "ui_flow.h"
#include "ui_home.h"
#include "device_ping.h"
#include "model.h"
#include "mqtt_mon.h"
#include "settings.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "lvgl.h"

/* Validates a device index before any settings_get()->devices[index] access. */
static bool valid_device_index(int index)
{
    return index >= 0 && index < DISPLAY_MAX_DEVICES;
}

/* Creates a key/value row inside a panel and stores the value label pointer. */
lv_obj_t *kv_row(lv_obj_t *parent, const char *key, lv_obj_t **value)
{
    lv_obj_t *row = lv_obj_create(parent);
    style_screen(row);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, 28);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    label(row, key, &lv_font_montserrat_14, COL_MUTED);
    *value = label(row, "-", &lv_font_montserrat_14, COL_TEXT);
    return row;
}

/* Creates a bordered, rounded panel (optionally titled) in a parent. */
lv_obj_t *panel(lv_obj_t *parent, const char *title)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_set_style_bg_color(box, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_border_width(box, 1, 0);
    lv_obj_set_style_border_color(box, lv_color_hex(COL_BORDER), 0);
    lv_obj_set_style_radius(box, 12, 0);
    lv_obj_set_style_pad_all(box, 10, 0);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    if (title) label(box, title, &lv_font_montserrat_16, COL_ACCENT);
    return box;
}

void ask_cmd(lv_event_t *e);
void ask_bms(lv_event_t *e);

/* Source-priority dropdown: option index == holding register value == cmds[] index. */
typedef struct {
    const char *title;
    const char *options;
    const cmd_id_t *cmds;
    int count;
} prio_dd_def_t;

static const cmd_id_t out_prio_cmds[] = {CMD_PRIO_SBU, CMD_PRIO_SOLAR, CMD_PRIO_UTILITY, CMD_PRIO_SUB};
static const cmd_id_t chg_prio_cmds[] = {CMD_CHARGER_SOLAR, CMD_CHARGER_SOLAR_UTILITY, CMD_CHARGER_ONLY_SOLAR};
static const prio_dd_def_t out_prio_def = {
    "Output source priority", "SBU\nSolar first\nUtility first\nSUB", out_prio_cmds, 4
};
static const prio_dd_def_t chg_prio_def = {
    "Charger source priority", "Solar first\nSolar and utility\nOnly solar", chg_prio_cmds, 3
};

/* Event handler: a dropdown option was picked; ask for PIN/confirmation.
 * ask_cmd_id() rebuilds the screen, so the dropdown is deleted on return. */
static void prio_dd_changed(lv_event_t *e)
{
    const prio_dd_def_t *def = lv_event_get_user_data(e);
    uint32_t sel = lv_dropdown_get_selected(lv_event_get_target_obj(e));
    if (sel < (uint32_t)def->count) ask_cmd_id(def->cmds[sel]);
}

/* Creates a captioned source-priority dropdown filling half of the row. */
static lv_obj_t *prio_dropdown(lv_obj_t *parent, const prio_dd_def_t *def)
{
    lv_obj_t *col = lv_obj_create(parent);
    style_screen(col);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_set_height(col, LV_PCT(100));
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(col, 4, 0);
    label(col, def->title, &lv_font_montserrat_14, COL_MUTED);

    lv_obj_t *dd = lv_dropdown_create(col);
    lv_dropdown_set_options_static(dd, def->options);
    lv_obj_set_size(dd, LV_PCT(100), 44);
    lv_obj_set_style_bg_color(dd, lv_color_hex(COL_CARD2), 0);
    lv_obj_set_style_text_color(dd, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_text_font(dd, &lv_font_montserrat_14, 0);
    lv_obj_set_style_border_width(dd, 1, 0);
    lv_obj_set_style_border_color(dd, lv_color_hex(COL_BORDER), 0);
    lv_obj_set_style_radius(dd, 10, 0);
    lv_obj_set_style_shadow_width(dd, 0, 0);

    /* The list is parented to the screen, so it inherits nothing from dd. */
    lv_obj_t *list = lv_dropdown_get_list(dd);
    lv_obj_set_style_bg_color(list, lv_color_hex(COL_CARD2), 0);
    lv_obj_set_style_text_color(list, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_text_font(list, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_line_space(list, 24, 0); /* ~40 px touch rows */
    lv_obj_set_style_border_width(list, 1, 0);
    lv_obj_set_style_border_color(list, lv_color_hex(COL_BORDER), 0);
    lv_obj_set_style_bg_color(list, lv_color_hex(COL_ACCENT), LV_PART_SELECTED | LV_STATE_CHECKED);
    lv_obj_set_style_text_color(list, lv_color_hex(COL_DARK_TEXT), LV_PART_SELECTED | LV_STATE_CHECKED);

    lv_obj_add_event_cb(dd, prio_dd_changed, LV_EVENT_VALUE_CHANGED, (void *)def);
    return dd;
}

/* Syncs a dropdown to the model value. Leaves it alone while its list is open;
 * while the dialog for one of its own commands is showing, holds the requested
 * option instead. An out-of-range value shows "-" with no option highlighted. */
static void sync_prio_dropdown(lv_obj_t *dd, const prio_dd_def_t *def, int value)
{
    if (!dd || lv_dropdown_is_open(dd)) return;
    if (g_ui.dialog && !g_ui.dialog_is_restart) {
        for (int i = 0; i < def->count; i++) {
            if (def->cmds[i] == g_ui.pending_cmd) value = i;
        }
    }
    bool known = value >= 0 && value < def->count;
    if ((lv_dropdown_get_text(dd) == NULL) != known) {
        lv_dropdown_set_text_static(dd, known ? NULL : "-");
        lv_dropdown_set_selected_highlight(dd, known);
    }
    if (known) lv_dropdown_set_selected(dd, (uint32_t)value);
}

/* Syncs both source-priority dropdowns from a device snapshot. */
static void sync_prio_dropdowns(const device_live_t *snap)
{
    sync_prio_dropdown(device_state.out_prio_dd, &out_prio_def, snap->output_config);
    sync_prio_dropdown(device_state.chg_prio_dd, &chg_prio_def, snap->charge_config);
}

/* Builds the Inverter tab (output, energy, heat, priority) or an offline placeholder. */
void build_inverter(void)
{
    if (!valid_device_index(g_ui.selected)) return;
    uint32_t now = now_ms();
    if (model_view_state(g_ui.selected, now) == DEV_VIEW_OFFLINE) {
        lv_obj_set_flex_flow(device_state.body, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(device_state.body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        label(device_state.body, "Inverter offline", &lv_font_montserrat_24, COL_TEXT);
        lv_label_set_text_fmt(label(device_state.body, "", &lv_font_montserrat_14, COL_MUTED),
                              "No Growatt metrics on %s/metrics", settings_get()->devices[g_ui.selected].growatt);
        return;
    }
    lv_obj_set_flex_flow(device_state.body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(device_state.body, 8, 0);
    lv_obj_t *row = lv_obj_create(device_state.body);
    style_screen(row);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, 210);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, 8, 0);
    lv_obj_t *left = panel(row, "Output");
    lv_obj_set_flex_grow(left, 1);
    lv_obj_set_height(left, LV_PCT(100));
    kv_row(left, "Voltage / frequency", &device_state.inv_out);
    kv_row(left, "Load", &device_state.inv_load);
    kv_row(left, "Priority", &device_state.inv_prio);
    kv_row(left, "Charge source", &device_state.inv_chg);
    lv_obj_t *right = panel(row, "Energy and heat");
    lv_obj_set_flex_grow(right, 1);
    lv_obj_set_height(right, LV_PCT(100));
    kv_row(right, "PV today / total", &device_state.inv_energy);
    kv_row(right, "Inverter", &device_state.inv_temp);
    kv_row(right, "DC-DC / Buck", &device_state.inv_heat);
    kv_row(right, "MQTT status", &device_state.inv_mqtt);
    lv_obj_t *prio = lv_obj_create(device_state.body);
    style_screen(prio);
    lv_obj_set_width(prio, LV_PCT(100));
    lv_obj_set_height(prio, 68);
    lv_obj_set_flex_flow(prio, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(prio, 8, 0);
    /* Selection is set by refresh_device(), which show_screen() runs right after the build. */
    device_state.out_prio_dd = prio_dropdown(prio, &out_prio_def);
    device_state.chg_prio_dd = prio_dropdown(prio, &chg_prio_def);
    lv_obj_t *err = panel(device_state.body, "Growatt errors");
    lv_obj_set_width(err, LV_PCT(100));
    lv_obj_set_flex_grow(err, 1);
    device_state.inv_err = label(err, "None", &lv_font_montserrat_14, COL_TEXT);
}

/* Builds the Battery tab (SOC, pack, cells, MOSFETs) or a no-BMS/offline placeholder. */
void build_battery(void)
{
    if (!valid_device_index(g_ui.selected)) return;
    display_device_cfg_t *dev = &settings_get()->devices[g_ui.selected];
    if (!dev->jk[0]) {
        lv_obj_set_flex_flow(device_state.body, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(device_state.body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        label(device_state.body, "No BMS on this device", &lv_font_montserrat_24, COL_TEXT);
        label(device_state.body, "Add a JK-BMS prefix in Settings if this pack is monitored.", &lv_font_montserrat_14, COL_MUTED);
        return;
    }
    uint32_t now = now_ms();
    model_lock();
    device_live_t *d = model_device(g_ui.selected);
    bool fresh = d && jk_fresh(d, now);
    model_unlock();
    if (!fresh) {
        lv_obj_set_flex_flow(device_state.body, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(device_state.body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        label(device_state.body, "BMS offline", &lv_font_montserrat_24, COL_TEXT);
        lv_label_set_text_fmt(label(device_state.body, "", &lv_font_montserrat_14, COL_MUTED), "No fresh JK-BMS state on %s", dev->jk);
        return;
    }
    lv_obj_set_flex_flow(device_state.body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(device_state.body, 8, 0);
    lv_obj_t *tiles = lv_obj_create(device_state.body);
    style_screen(tiles);
    lv_obj_set_width(tiles, LV_PCT(100));
    lv_obj_set_height(tiles, 88);
    lv_obj_set_flex_flow(tiles, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(tiles, 8, 0);
    const char *caps[] = {"SOC", "PACK", "CELLS", "MOSFET"};
    lv_obj_t **vals[] = {&device_state.bat_soc, &device_state.bat_pack, &device_state.bat_cells, &device_state.bat_mos};
    lv_obj_t **subs[] = {&device_state.bat_sub, &device_state.bat_delta, &device_state.bat_cell_sub, &device_state.bat_age};
    for (int i = 0; i < 4; i++) {
        lv_obj_t *tile = panel(tiles, NULL);
        lv_obj_set_flex_grow(tile, 1);
        lv_obj_set_height(tile, LV_PCT(100));
        label(tile, caps[i], &lv_font_montserrat_12, COL_MUTED);
        *vals[i] = label(tile, "-", &lv_font_montserrat_20, COL_BATT);
        *subs[i] = label(tile, "", &lv_font_montserrat_12, COL_MUTED);
    }
    lv_obj_t *info = panel(device_state.body, NULL);
    lv_obj_set_width(info, LV_PCT(100));
    kv_row(info, "Charge / discharge / balance", &device_state.bat_flags);
    kv_row(info, "Min / max cell", &device_state.bat_minmax);
    kv_row(info, "BMS errors", &device_state.bat_err);
    lv_obj_t *modes = lv_obj_create(device_state.body);
    style_screen(modes);
    lv_obj_set_width(modes, LV_PCT(100));
    lv_obj_set_height(modes, 48);
    lv_obj_set_flex_flow(modes, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(modes, 8, 0);
    const char *mode_names[] = {"Charge", "Discharge", "Emergency"};
    for (int i = 0; i < 3; i++) {
        device_state.bms_btn[i] = button(modes, mode_names[i], COL_CARD2, COL_TEXT);
        lv_obj_set_flex_grow(device_state.bms_btn[i], 1);
        lv_obj_set_height(device_state.bms_btn[i], LV_PCT(100));
        lv_obj_set_style_text_font(lv_obj_get_child(device_state.bms_btn[i], 0), &lv_font_montserrat_14, 0);
        lv_obj_add_event_cb(device_state.bms_btn[i], ask_bms, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    lv_obj_t *cells = lv_obj_create(device_state.body);
    style_screen(cells);
    lv_obj_set_width(cells, LV_PCT(100));
    lv_obj_set_flex_grow(cells, 1);
    lv_obj_set_flex_flow(cells, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(cells, 6, 0);
    lv_obj_set_style_pad_row(cells, 6, 0);
    for (int i = 0; i < 16; i++) {
        lv_obj_t *cell = panel(cells, NULL);
        lv_obj_set_style_pad_all(cell, 4, 0);
        lv_obj_set_style_pad_row(cell, 1, 0);
        /* 44 px touch target (v1.1.15): 8 per row: 8*75 + 7*6 = 642 <= 648 content width */
        lv_obj_set_size(cell, 75, 44);
        device_state.cell_tile[i] = cell;
        lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_t *num = label(cell, "", &lv_font_montserrat_12, COL_MUTED);
        lv_label_set_text_fmt(num, "%d", i + 1);
        lv_obj_set_style_text_align(num, LV_TEXT_ALIGN_CENTER, 0);
        device_state.cell[i] = label(cell, "-", &lv_font_montserrat_14, COL_TEXT);
        lv_obj_set_style_text_align(device_state.cell[i], LV_TEXT_ALIGN_CENTER, 0);
        /* Hide tiles beyond the fresh model's cell_count at build time too;
         * refresh_device() re-evaluates this on every tick. */
        if (d && d->cell_count > 0 && i >= d->cell_count)
            lv_obj_add_flag(cell, LV_OBJ_FLAG_HIDDEN);
    }
}

/* cmd_* helpers and the cmd_defs table live in logic.c — see logic.h. */

/* Asks before sending a command: requires a PIN, then shows the confirmation dialog. */
void ask_cmd_id(cmd_id_t cmd)
{
    if (!valid_device_index(g_ui.selected)) return;
    if (!settings_get()->devices[g_ui.selected].pin[0]) {
        g_ui.edit_slot = g_ui.selected;
        g_ui.draft = settings_get()->devices[g_ui.selected];
        g_ui.setup = SETUP_EDIT;
        g_ui.form_error[0] = '\0';
        strncpy(g_ui.form_error, "Set a command PIN before sending.", sizeof(g_ui.form_error) - 1);
        show_screen(SCR_SETUP);
        return;
    }
    g_ui.pending_cmd = cmd;
    g_ui.dialog = true;
    show_screen(SCR_DEVICE);
}

/* Event handler: ask_cmd_id for a command from the Controls grid. */
void ask_cmd(lv_event_t *e)
{
    ask_cmd_id((cmd_id_t)(intptr_t)lv_event_get_user_data(e));
}

/* Event handler: toggles a BMS switch (charge/discharge/emergency), toasting if state unseen. */
void ask_bms(lv_event_t *e)
{
    if (!valid_device_index(g_ui.selected)) return;
    int which = (int)(intptr_t)lv_event_get_user_data(e);
    model_lock();
    device_live_t *live = model_device(g_ui.selected);
    bool seen = live && (which == 0 ? live->charge_sw_seen : which == 1 ? live->discharge_sw_seen : live->emergency_sw_seen);
    bool on = live && (which == 0 ? live->charge_sw : which == 1 ? live->discharge_sw : live->emergency_sw);
    model_unlock();
    if (!seen) {
        snprintf(g_ui.toast, sizeof(g_ui.toast), "Switch state not received yet");
        g_ui.toast_until = now_ms() + TOAST_DURATION_MS;
        show_screen(SCR_DEVICE);
        return;
    }
    cmd_id_t cmd = which == 0 ? (on ? CMD_CHG_OFF : CMD_CHG_ON)
                 : which == 1 ? (on ? CMD_DIS_OFF : CMD_DIS_ON)
                 : (on ? CMD_EMG_OFF : CMD_EMG_ON);
    ask_cmd_id(cmd);
}

/* Event handler: dismiss the confirmation dialog. */
void dialog_cancel(lv_event_t *e)
{
    LV_UNUSED(e);
    g_ui.dialog = false;
    g_ui.dialog_is_restart = false;
    show_screen(SCR_DEVICE);
}

/* Helper: set a toast from a device_ping immediate status. */
static void toast_ping_status(device_ping_status_t status)
{
    snprintf(g_ui.toast, sizeof(g_ui.toast), "%s", device_ping_status_text(status));
    g_ui.toast_until = now_ms() + TOAST_DURATION_MS;
}

/* Event handler: start an ICMP ping for the selected device. */
void ask_ping(lv_event_t *e)
{
    LV_UNUSED(e);
    if (!valid_device_index(g_ui.selected)) return;
    device_ping_status_t status = device_ping_ping(g_ui.selected);
    if (status == DEVICE_PING_OK) {
        snprintf(g_ui.toast, sizeof(g_ui.toast), "Pinging %s...", settings_get()->devices[g_ui.selected].ip);
        g_ui.toast_until = now_ms() + TOAST_DURATION_MS;
    } else {
        toast_ping_status(status);
    }
    show_screen(SCR_DEVICE);
}

/* Event handler: ask for confirmation before restarting via TCP 1234. */
void ask_restart(lv_event_t *e)
{
    LV_UNUSED(e);
    if (!valid_device_index(g_ui.selected)) return;
    display_device_cfg_t *dev = &settings_get()->devices[g_ui.selected];
    if (!dev->ip[0]) {
        snprintf(g_ui.toast, sizeof(g_ui.toast), "No IP configured");
        g_ui.toast_until = now_ms() + TOAST_DURATION_MS;
        show_screen(SCR_DEVICE);
        return;
    }
    if (!settings_valid_ip(dev->ip)) {
        snprintf(g_ui.toast, sizeof(g_ui.toast), "Invalid IP address");
        g_ui.toast_until = now_ms() + TOAST_DURATION_MS;
        show_screen(SCR_DEVICE);
        return;
    }
    if (!dev->pin[0]) {
        snprintf(g_ui.toast, sizeof(g_ui.toast), "No PIN saved");
        g_ui.toast_until = now_ms() + TOAST_DURATION_MS;
        show_screen(SCR_DEVICE);
        return;
    }
    g_ui.dialog_is_restart = true;
    g_ui.dialog = true;
    show_screen(SCR_DEVICE);
}

/* Event handler: send the pending command via MQTT (JK or Growatt) and toast the result. */
void dialog_ok(lv_event_t *e)
{
    LV_UNUSED(e);
    if (!valid_device_index(g_ui.selected)) return;
    if (g_ui.dialog_is_restart) {
        device_ping_status_t status = device_ping_restart(g_ui.selected);
        if (status == DEVICE_PING_OK) {
            snprintf(g_ui.toast, sizeof(g_ui.toast), "Restarting %s...", settings_get()->devices[g_ui.selected].ip);
            g_ui.toast_until = now_ms() + TOAST_DURATION_MS;
        } else {
            toast_ping_status(status);
        }
        g_ui.dialog = false;
        g_ui.dialog_is_restart = false;
        show_screen(SCR_DEVICE);
        return;
    }
    bool ok = cmd_uses_jk(g_ui.pending_cmd)
        ? mqtt_mon_send_jk(g_ui.selected, cmd_leaf(g_ui.pending_cmd), cmd_word(g_ui.pending_cmd))
        : mqtt_mon_send(g_ui.selected, cmd_leaf(g_ui.pending_cmd), cmd_word(g_ui.pending_cmd));
    snprintf(g_ui.toast, sizeof(g_ui.toast), ok ? "Command sent" : "Command failed");
    g_ui.toast_until = now_ms() + TOAST_DURATION_MS;
    g_ui.dialog = false;
    g_ui.dialog_is_restart = false;
    show_screen(SCR_DEVICE);
}

/* Builds the Controls tab (device info + 8 command buttons in a 2x4 grid). */
void build_controls(void)
{
    lv_obj_set_flex_flow(device_state.body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(device_state.body, 8, 0);
    lv_obj_t *info = panel(device_state.body, NULL);
    lv_obj_set_width(info, LV_PCT(100));
    kv_row(info, "Selected device", &device_state.ctrl_dev);
    kv_row(info, "Last command", &device_state.ctrl_last);
    kv_row(info, "IP address", &device_state.ctrl_ip);
    device_state.ctrl_pin = label(info, "", &lv_font_montserrat_14, COL_MUTED);
    device_state.ctrl_status = label(info, "", &lv_font_montserrat_14, COL_MUTED);
    lv_obj_t *grid = lv_obj_create(device_state.body);
    style_screen(grid);
    lv_obj_set_width(grid, LV_PCT(100));
    lv_obj_set_flex_grow(grid, 1);
    lv_obj_set_layout(grid, LV_LAYOUT_GRID);
    static int32_t cols[] = {LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};
    static int32_t rows[] = {LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};
    lv_obj_set_grid_dsc_array(grid, cols, rows);
    lv_obj_set_style_pad_row(grid, 8, 0);
    lv_obj_set_style_pad_column(grid, 8, 0);
    const char *names[] = {"Start polling", "Stop polling", "Poll now", "Output on", "Output off", "Reboot inverter ESP"};
    uint32_t colors[] = {COL_CARD2, COL_CARD2, COL_CARD2, 0x1b3a24, 0x3a1b1b, 0x3a1b1b};
    const cmd_id_t cmds[] = {CMD_START, CMD_STOP, CMD_NOW, CMD_ON, CMD_OFF, CMD_RESET};
    for (int i = 0; i < 6; i++) {
        lv_obj_t *btn = button(grid, names[i], colors[i], COL_TEXT);
        lv_obj_set_grid_cell(btn, LV_GRID_ALIGN_STRETCH, i % 2, 1, LV_GRID_ALIGN_STRETCH, i / 2, 1);
        lv_obj_add_event_cb(btn, ask_cmd, LV_EVENT_CLICKED, (void *)(intptr_t)cmds[i]);
    }
    /* v1.2.14: Ping and Restart join the same 2-column grid as the six
     * command buttons (row 3, columns 0 and 1), stretched like the others.
     * Ping uses COL_CARD2 (like Start/Stop/Poll) and Restart uses the dark
     * red 0x3a1b1b (like Output off / Reboot inverter ESP), not COL_BAD. */
    device_state.ctrl_ping_btn = button(grid, "Ping", COL_CARD2, COL_TEXT);
    lv_obj_set_grid_cell(device_state.ctrl_ping_btn, LV_GRID_ALIGN_STRETCH, 0, 1, LV_GRID_ALIGN_STRETCH, 3, 1);
    lv_obj_add_event_cb(device_state.ctrl_ping_btn, ask_ping, LV_EVENT_CLICKED, NULL);
    device_state.ctrl_restart_btn = button(grid, "Restart", 0x3a1b1b, COL_TEXT);
    lv_obj_set_grid_cell(device_state.ctrl_restart_btn, LV_GRID_ALIGN_STRETCH, 1, 1, LV_GRID_ALIGN_STRETCH, 3, 1);
    lv_obj_add_event_cb(device_state.ctrl_restart_btn, ask_restart, LV_EVENT_CLICKED, NULL);
    /* Status line: filled by refresh_device() from the worker's last result
     * (device_state.ctrl_status in the info panel above). */
}

/* Event handler: switch the device tab and rebuild the device screen. */
void select_tab(lv_event_t *e)
{
    g_ui.tab = (tab_id_t)(intptr_t)lv_event_get_user_data(e);
    g_ui.dialog = false;
    g_ui.dialog_is_restart = false;
    show_screen(SCR_DEVICE);
}

/* Builds the device screen: header, tab body, right sidebar tabs, toast and confirmation dialog. */
void build_device(void)
{
    if (!valid_device_index(g_ui.selected)) return;
    display_device_cfg_t *dev = &settings_get()->devices[g_ui.selected];
    make_header(g_ui.root, dev->name[0] ? dev->name : "Device", false, true);
    device_state.body = lv_obj_create(g_ui.root);
    style_screen(device_state.body);
    lv_obj_set_size(device_state.body, DEVICE_BODY_W, BODY_H);
    lv_obj_set_pos(device_state.body, 0, HEADER_H);
    lv_obj_set_style_pad_all(device_state.body, 8, 0);
    if (g_ui.tab == TAB_OVERVIEW) build_overview();
    else if (g_ui.tab == TAB_INVERTER) build_inverter();
    else if (g_ui.tab == TAB_BATTERY) build_battery();
    else build_controls();

    lv_obj_t *tabs = lv_obj_create(g_ui.root);
    style_screen(tabs);
    lv_obj_set_size(tabs, SIDEBAR_W, BODY_H);
    lv_obj_set_pos(tabs, SCREEN_W - SIDEBAR_W, HEADER_H); /* Right edge, next to the body. */
    lv_obj_set_style_bg_color(tabs, lv_color_hex(COL_BG2), 0);
    lv_obj_set_style_border_side(tabs, LV_BORDER_SIDE_LEFT, 0);
    lv_obj_set_style_border_width(tabs, 1, 0);
    lv_obj_set_style_border_color(tabs, lv_color_hex(COL_BORDER), 0);
    lv_obj_set_flex_flow(tabs, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(tabs, 8, 0);
    lv_obj_set_style_pad_row(tabs, 8, 0);
    const char *names[] = {"Overview", "Inverter", "Battery", "Controls"};
    for (int i = 0; i < 4; i++) {
        lv_obj_t *btn = button(tabs, names[i], g_ui.tab == (tab_id_t)i ? COL_ACCENT : COL_CARD, g_ui.tab == (tab_id_t)i ? COL_DARK_TEXT : COL_TEXT);
        lv_obj_set_style_text_font(lv_obj_get_child(btn, 0), &lv_font_montserrat_14, 0);
        lv_obj_set_width(btn, LV_PCT(100));
        lv_obj_set_flex_grow(btn, 1);
        lv_obj_add_event_cb(btn, select_tab, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }

    device_state.toast_lbl = label(g_ui.root, g_ui.toast, &lv_font_montserrat_14, COL_TEXT);
    lv_obj_align(device_state.toast_lbl, LV_ALIGN_BOTTOM_MID, -68, -12);
    if (!g_ui.toast[0] || now_ms() > g_ui.toast_until) lv_obj_add_flag(device_state.toast_lbl, LV_OBJ_FLAG_HIDDEN);

    if (g_ui.dialog) {
        lv_obj_t *overlay = lv_obj_create(g_ui.root);
        lv_obj_set_size(overlay, SCREEN_W, SCREEN_H);
        lv_obj_set_style_bg_color(overlay, lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_opa(overlay, LV_OPA_60, 0);
        lv_obj_set_style_border_width(overlay, 0, 0);
        device_state.dialog_box = panel(overlay, NULL);
        lv_obj_set_size(device_state.dialog_box, 460, 220);
        lv_obj_center(device_state.dialog_box);
        if (g_ui.dialog_is_restart) {
            label(device_state.dialog_box, "Restart device", &lv_font_montserrat_20, COL_BAD);
            lv_label_set_text_fmt(label(device_state.dialog_box, "", &lv_font_montserrat_14, COL_MUTED),
                                  "Sends PIN then RESET to %s:%d. The device will reboot.",
                                  dev->ip[0] ? dev->ip : "-", DEVICE_PING_TCP_PORT);
            lv_obj_t *actions = action_row(device_state.dialog_box);
            lv_obj_t *cancel = button(actions, "Cancel", COL_CARD2, COL_TEXT);
            lv_obj_set_size(cancel, 120, 44);
            lv_obj_add_event_cb(cancel, dialog_cancel, LV_EVENT_CLICKED, NULL);
            lv_obj_t *ok = button(actions, "Restart", COL_BAD, COL_TEXT);
            lv_obj_set_size(ok, 140, 44);
            lv_obj_add_event_cb(ok, dialog_ok, LV_EVENT_CLICKED, NULL);
            return;
        }
        bool strong = cmd_is_strong(g_ui.pending_cmd);
        label(device_state.dialog_box, cmd_title(g_ui.pending_cmd), &lv_font_montserrat_20, strong ? COL_BAD : COL_TEXT);
        lv_label_set_text_fmt(label(device_state.dialog_box, "", &lv_font_montserrat_14, COL_MUTED),
                              "Command topic: %s/command",
                              cmd_uses_jk(g_ui.pending_cmd) ? dev->jk : dev->growatt);
        lv_obj_t *actions = action_row(device_state.dialog_box);
        lv_obj_t *cancel = button(actions, "Cancel", COL_CARD2, COL_TEXT);
        lv_obj_set_size(cancel, 120, 44);
        lv_obj_add_event_cb(cancel, dialog_cancel, LV_EVENT_CLICKED, NULL);
        lv_obj_t *ok = button(actions, "Send", strong ? COL_BAD : COL_ACCENT, strong ? COL_TEXT : COL_DARK_TEXT);
        lv_obj_set_size(ok, 140, 44);
        lv_obj_add_event_cb(ok, dialog_ok, LV_EVENT_CLICKED, NULL);
    }
}


/* Refreshes the device screen from the live model snapshot (badge, tabs, flow). */
void refresh_device(void)
{
    if (!valid_device_index(g_ui.selected)) return;
    uint32_t now = now_ms();
    model_lock();
    device_live_t *live = model_device(g_ui.selected);
    if (!live) {
        model_unlock();
        return;
    }
    device_live_t snap = *live;
    model_unlock();
    device_view_state_t st = model_view_state(g_ui.selected, now);
    if (device_state.badge) {
        set_text_if(device_state.badge, state_label(st));
        if (device_state.badge_color != state_color(st)) {
            device_state.badge_color = state_color(st);
            lv_obj_set_style_text_color(device_state.badge, lv_color_hex(state_color(st)), 0);
        }
    }
    if (g_ui.tab == TAB_OVERVIEW) update_flow();
    if (g_ui.tab == TAB_INVERTER && device_state.inv_out) {
        set_fmt_if(device_state.inv_out, "%.1f V | %.2f Hz", snap.out_v, snap.out_hz);
        set_fmt_if(device_state.inv_load, "%d W | %.1f%%", (int)lroundf(snap.load_w), snap.load_pct);
        set_text_if(device_state.inv_prio, model_output_cfg(snap.output_config));
        set_text_if(device_state.inv_chg, model_charge_cfg(snap.charge_config));
        sync_prio_dropdowns(&snap);
        set_fmt_if(device_state.inv_energy, "%.1f / %.0f kWh", snap.today_kwh, snap.total_kwh);
        set_fmt_if(device_state.inv_temp, "%.1f °C", snap.inv_temp);
        set_fmt_if(device_state.inv_heat, "%.1f / %.1f °C", snap.dcdc, snap.buck);
        set_text_if(device_state.inv_mqtt, st == DEV_VIEW_STALE ? "Stale" : (snap.mqtt_status[0] ? snap.mqtt_status : "-"));
        set_text_if(device_state.inv_err, snap.errors[0] ? snap.errors : "None");
    }
    if (g_ui.tab == TAB_BATTERY && device_state.bat_soc) {
        /* Wait for the SOC topic itself — jk_fresh() alone can be true
         * from a current/voltage message with no SOC value yet. */
        if (soc_fresh(&snap, now)) set_fmt_if(device_state.bat_soc, "%d%%", (int)lroundf(snap.soc));
        else set_text_if(device_state.bat_soc, "-");
        set_text_if(device_state.bat_sub,
            battery_is_charging(&snap) ? "Charging" : battery_is_discharging(&snap) ? "Discharging" : "Idle");
        if (device_state.bat_sub)
            lv_obj_set_style_text_color(device_state.bat_sub,
                lv_color_hex(battery_is_charging(&snap) ? COL_OK :
                              battery_is_discharging(&snap) ? COL_BAD : COL_MUTED), 0);
        set_fmt_if(device_state.bat_pack, "%.2f V", snap.batt_v);
        set_fmt_if(device_state.bat_delta, "%.1f A | %d W", snap.batt_a, (int)lroundf(snap.batt_w));
        set_fmt_if(device_state.bat_cells, "%.3f V", snap.avg_cell);
        set_fmt_if(device_state.bat_cell_sub, "d %.3f V", snap.delta);
        set_fmt_if(device_state.bat_minmax, "%.3f / %.3f V", snap.min_cell, snap.max_cell);
        set_fmt_if(device_state.bat_mos, "%.1f °C", snap.mos_temp);
        set_fmt_if(device_state.bat_age, "%lus ago", (unsigned long)((now - snap.jk_ms) / 1000));
        set_fmt_if(device_state.bat_flags, "%s | %s | %s", snap.charging ? "ON" : "OFF", snap.discharging ? "ON" : "OFF", snap.balancing ? "ON" : "OFF");
        const bool bms_seen[] = {snap.charge_sw_seen, snap.discharge_sw_seen, snap.emergency_sw_seen};
        const bool bms_on[] = {snap.charge_sw, snap.discharge_sw, snap.emergency_sw};
        const char *bms_names[] = {"Charge", "Discharge", "Emergency"};
        for (int i = 0; i < 3; i++) {
            if (!device_state.bms_btn[i]) continue;
            char text[24];
            if (!bms_seen[i]) snprintf(text, sizeof(text), "%s ?", bms_names[i]);
            else snprintf(text, sizeof(text), "%s %s", bms_names[i], bms_on[i] ? "ON" : "OFF");
            set_text_if(lv_obj_get_child(device_state.bms_btn[i], 0), text);
            lv_obj_set_style_bg_color(device_state.bms_btn[i], lv_color_hex(bms_seen[i] && bms_on[i] ? 0x1b3a24 : COL_CARD2), 0);
        }
        set_text_if(device_state.bat_err, snap.bms_errors[0] ? snap.bms_errors : "None");
        int count = snap.cell_count > 0 ? snap.cell_count : 16;
        if (count > 16) count = 16;
        for (int i = 0; i < 16; i++) {
            if (!device_state.cell[i]) continue;
            /* Hide tiles beyond cell_count (v1.1.15): unused cells are not
             * shown, and the wrap layout collapses them out of the grid. */
            if (device_state.cell_tile[i] && i >= count) {
                lv_obj_add_flag(device_state.cell_tile[i], LV_OBJ_FLAG_HIDDEN);
                continue;
            }
            if (device_state.cell_tile[i])
                lv_obj_remove_flag(device_state.cell_tile[i], LV_OBJ_FLAG_HIDDEN);
            if (i < count && snap.cell_v[i] > 0) {
                set_fmt_if(device_state.cell[i], "%.3f", snap.cell_v[i]);
                uint32_t col = COL_TEXT;
                if (fabsf(snap.cell_v[i] - snap.min_cell) < 0.0005f) col = COL_GRID;
                if (fabsf(snap.cell_v[i] - snap.max_cell) < 0.0005f) col = COL_WARN;
                lv_obj_set_style_text_color(device_state.cell[i], lv_color_hex(col), 0);
            } else {
                set_text_if(device_state.cell[i], "-");
            }
        }
    }
    if (g_ui.tab == TAB_CONTROLS && device_state.ctrl_dev) {
        display_device_cfg_t *dev = &settings_get()->devices[g_ui.selected];
        set_fmt_if(device_state.ctrl_dev, "%s | %s", dev->name, dev->growatt);
        set_text_if(device_state.ctrl_last, snap.last_cmd);
        set_text_if(device_state.ctrl_pin, dev->pin[0] ? "Commands use the PIN saved for this device." : "No PIN saved. Set one in Settings before sending a command.");
        set_text_if(device_state.ctrl_ip, dev->ip[0] ? dev->ip : "No IP configured");
        /* Poll the device_ping worker for a finished result (non-blocking).
         * This runs on the 400 ms LVGL tick, so results appear without
         * waiting for a rebuild. */
        device_ping_result_t result;
        if (device_ping_poll_result(&result) && result.device_index == g_ui.selected) {
            if (result.status == DEVICE_PING_OK) {
                snprintf(g_ui.toast, sizeof(g_ui.toast), "Ping: %lu ms (loss %d%%)", (unsigned long)result.rtt_ms, result.loss_pct);
                g_ui.toast_until = now_ms() + TOAST_DURATION_MS;
                set_fmt_if(device_state.ctrl_status, "Ping: %lu ms (loss %d%%)", (unsigned long)result.rtt_ms, result.loss_pct);
            } else if (result.status == DEVICE_PING_RESTART_SENT) {
                snprintf(g_ui.toast, sizeof(g_ui.toast), "Restart sent");
                g_ui.toast_until = now_ms() + TOAST_DURATION_MS;
                set_text_if(device_state.ctrl_status, "Restart sent");
            } else {
                snprintf(g_ui.toast, sizeof(g_ui.toast), "%s", device_ping_status_text(result.status));
                g_ui.toast_until = now_ms() + TOAST_DURATION_MS;
                set_text_if(device_state.ctrl_status, device_ping_status_text(result.status));
            }
        }
    }
    if (device_state.toast_lbl) {
        if (g_ui.toast[0] && now <= g_ui.toast_until) {
            set_text_if(device_state.toast_lbl, g_ui.toast);
            lv_obj_remove_flag(device_state.toast_lbl, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(device_state.toast_lbl, LV_OBJ_FLAG_HIDDEN);
        }
    }
}



