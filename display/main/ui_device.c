#include "ui_device.h"

#include "ui_common.h"
#include "ui_state.h"
#include "ui_flow.h"
#include "ui_home.h"
#include "model.h"
#include "mqtt_mon.h"
#include "settings.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "lvgl.h"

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

void build_inverter(void)
{
    uint32_t now = now_ms();
    if (model_view_state(s_selected, now) == DEV_VIEW_OFFLINE) {
        lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(s_body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        label(s_body, "Inverter offline", &lv_font_montserrat_24, COL_TEXT);
        lv_label_set_text_fmt(label(s_body, "", &lv_font_montserrat_14, COL_MUTED),
                              "No Growatt metrics on %s/metrics", settings_get()->devices[s_selected].growatt);
        return;
    }
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_body, 8, 0);
    lv_obj_t *row = lv_obj_create(s_body);
    style_screen(row);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, 210);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, 8, 0);
    lv_obj_t *left = panel(row, "Output");
    lv_obj_set_flex_grow(left, 1);
    lv_obj_set_height(left, LV_PCT(100));
    kv_row(left, "Voltage / frequency", &s_inv_out);
    kv_row(left, "Load", &s_inv_load);
    kv_row(left, "Priority", &s_inv_prio);
    kv_row(left, "Charge source", &s_inv_chg);
    lv_obj_t *right = panel(row, "Energy and heat");
    lv_obj_set_flex_grow(right, 1);
    lv_obj_set_height(right, LV_PCT(100));
    kv_row(right, "PV today / total", &s_inv_energy);
    kv_row(right, "Inverter", &s_inv_temp);
    kv_row(right, "DC-DC / Buck", &s_inv_heat);
    kv_row(right, "MQTT status", &s_inv_mqtt);
    lv_obj_t *prio = lv_obj_create(s_body);
    style_screen(prio);
    lv_obj_set_width(prio, LV_PCT(100));
    lv_obj_set_height(prio, 48);
    lv_obj_set_flex_flow(prio, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(prio, 8, 0);
    const char *prio_names[] = {"SBU", "Solar first", "Utility first", "SUB"};
    for (int i = 0; i < 4; i++) {
        s_prio_btn[i] = button(prio, prio_names[i], COL_CARD2, COL_TEXT);
        lv_obj_set_flex_grow(s_prio_btn[i], 1);
        lv_obj_set_height(s_prio_btn[i], LV_PCT(100));
        lv_obj_set_style_text_font(lv_obj_get_child(s_prio_btn[i], 0), &lv_font_montserrat_14, 0);
        lv_obj_add_event_cb(s_prio_btn[i], ask_cmd, LV_EVENT_CLICKED, (void *)(intptr_t)(CMD_PRIO_SBU + i));
    }
    lv_obj_t *err = panel(s_body, "Growatt errors");
    lv_obj_set_width(err, LV_PCT(100));
    lv_obj_set_flex_grow(err, 1);
    s_inv_err = label(err, "None", &lv_font_montserrat_14, COL_TEXT);
}

void build_battery(void)
{
    display_device_cfg_t *dev = &settings_get()->devices[s_selected];
    if (!dev->jk[0]) {
        lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(s_body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        label(s_body, "No BMS on this device", &lv_font_montserrat_24, COL_TEXT);
        label(s_body, "Add a JK-BMS prefix in Settings if this pack is monitored.", &lv_font_montserrat_14, COL_MUTED);
        return;
    }
    uint32_t now = now_ms();
    model_lock();
    device_live_t *d = model_device(s_selected);
    bool fresh = d && jk_fresh(d, now);
    model_unlock();
    if (!fresh) {
        lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(s_body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        label(s_body, "BMS offline", &lv_font_montserrat_24, COL_TEXT);
        lv_label_set_text_fmt(label(s_body, "", &lv_font_montserrat_14, COL_MUTED), "No fresh JK-BMS state on %s", dev->jk);
        return;
    }
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_body, 8, 0);
    lv_obj_t *tiles = lv_obj_create(s_body);
    style_screen(tiles);
    lv_obj_set_width(tiles, LV_PCT(100));
    lv_obj_set_height(tiles, 88);
    lv_obj_set_flex_flow(tiles, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(tiles, 8, 0);
    const char *caps[] = {"SOC", "PACK", "CELLS", "MOSFET"};
    lv_obj_t **vals[] = {&s_bat_soc, &s_bat_pack, &s_bat_cells, &s_bat_mos};
    lv_obj_t **subs[] = {&s_bat_sub, &s_bat_delta, &s_bat_cell_sub, &s_bat_age};
    for (int i = 0; i < 4; i++) {
        lv_obj_t *tile = panel(tiles, NULL);
        lv_obj_set_flex_grow(tile, 1);
        lv_obj_set_height(tile, LV_PCT(100));
        label(tile, caps[i], &lv_font_montserrat_12, COL_MUTED);
        *vals[i] = label(tile, "-", &lv_font_montserrat_20, COL_BATT);
        *subs[i] = label(tile, "", &lv_font_montserrat_12, COL_MUTED);
    }
    lv_obj_t *info = panel(s_body, NULL);
    lv_obj_set_width(info, LV_PCT(100));
    kv_row(info, "Charge / discharge / balance", &s_bat_flags);
    kv_row(info, "Min / max cell", &s_bat_minmax);
    kv_row(info, "BMS errors", &s_bat_err);
    lv_obj_t *modes = lv_obj_create(s_body);
    style_screen(modes);
    lv_obj_set_width(modes, LV_PCT(100));
    lv_obj_set_height(modes, 48);
    lv_obj_set_flex_flow(modes, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(modes, 8, 0);
    const char *mode_names[] = {"Charge", "Discharge", "Emergency"};
    for (int i = 0; i < 3; i++) {
        s_bms_btn[i] = button(modes, mode_names[i], COL_CARD2, COL_TEXT);
        lv_obj_set_flex_grow(s_bms_btn[i], 1);
        lv_obj_set_height(s_bms_btn[i], LV_PCT(100));
        lv_obj_set_style_text_font(lv_obj_get_child(s_bms_btn[i], 0), &lv_font_montserrat_14, 0);
        lv_obj_add_event_cb(s_bms_btn[i], ask_bms, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    lv_obj_t *cells = lv_obj_create(s_body);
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
        lv_obj_set_size(cell, 84, 42);
        lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_t *num = label(cell, "", &lv_font_montserrat_12, COL_MUTED);
        lv_label_set_text_fmt(num, "%d", i + 1);
        lv_obj_set_style_text_align(num, LV_TEXT_ALIGN_CENTER, 0);
        s_cell[i] = label(cell, "-", &lv_font_montserrat_14, COL_TEXT);
        lv_obj_set_style_text_align(s_cell[i], LV_TEXT_ALIGN_CENTER, 0);
    }
}

bool cmd_uses_jk(cmd_id_t cmd)
{
    return cmd >= CMD_CHG_ON && cmd <= CMD_EMG_OFF;
}

bool cmd_is_strong(cmd_id_t cmd)
{
    return cmd == CMD_ON || cmd == CMD_OFF || cmd == CMD_RESET || cmd == CMD_DIS_OFF || cmd == CMD_EMG_ON;
}

const char *cmd_leaf(cmd_id_t cmd)
{
    switch (cmd) {
        case CMD_START:
        case CMD_STOP: return "polling";
        case CMD_NOW: return "poll";
        case CMD_ON:
        case CMD_OFF: return "toggle";
        case CMD_PRIO_SBU:
        case CMD_PRIO_SOLAR:
        case CMD_PRIO_UTILITY:
        case CMD_PRIO_SUB: return "output";
        case CMD_CHG_ON:
        case CMD_CHG_OFF: return "charging";
        case CMD_DIS_ON:
        case CMD_DIS_OFF: return "discharging";
        case CMD_EMG_ON:
        case CMD_EMG_OFF: return "emergency";
        default: return "reset";
    }
}

const char *cmd_word(cmd_id_t cmd)
{
    switch (cmd) {
        case CMD_START: return "start";
        case CMD_STOP: return "stop";
        case CMD_NOW: return "now";
        case CMD_ON:
        case CMD_CHG_ON:
        case CMD_DIS_ON:
        case CMD_EMG_ON: return "on";
        case CMD_OFF:
        case CMD_CHG_OFF:
        case CMD_DIS_OFF:
        case CMD_EMG_OFF: return "off";
        case CMD_PRIO_SBU: return "sbu";
        case CMD_PRIO_SOLAR: return "solar";
        case CMD_PRIO_UTILITY: return "utility";
        case CMD_PRIO_SUB: return "sub";
        default: return "reset";
    }
}

const char *cmd_title(cmd_id_t cmd)
{
    switch (cmd) {
        case CMD_START: return "Start polling?";
        case CMD_STOP: return "Stop polling?";
        case CMD_NOW: return "Poll now?";
        case CMD_ON: return "Turn output on?";
        case CMD_OFF: return "Turn output off?";
        case CMD_PRIO_SBU: return "Set priority to SBU?";
        case CMD_PRIO_SOLAR: return "Set priority to solar first?";
        case CMD_PRIO_UTILITY: return "Set priority to utility first?";
        case CMD_PRIO_SUB: return "Set priority to SUB?";
        case CMD_CHG_ON: return "Turn charge on?";
        case CMD_CHG_OFF: return "Turn charge off?";
        case CMD_DIS_ON: return "Turn discharge on?";
        case CMD_DIS_OFF: return "Turn discharge off?";
        case CMD_EMG_ON: return "Turn emergency mode on?";
        case CMD_EMG_OFF: return "Turn emergency mode off?";
        default: return "Reboot inverter ESP?";
    }
}

void ask_cmd_id(cmd_id_t cmd)
{
    if (!settings_get()->devices[s_selected].pin[0]) {
        s_edit_slot = s_selected;
        s_draft = settings_get()->devices[s_selected];
        s_setup = SETUP_EDIT;
        s_form_error[0] = '\0';
        strncpy(s_form_error, "Set a command PIN before sending.", sizeof(s_form_error) - 1);
        show_screen(SCR_SETUP);
        return;
    }
    s_pending_cmd = cmd;
    s_dialog = true;
    show_screen(SCR_DEVICE);
}

void ask_cmd(lv_event_t *e)
{
    ask_cmd_id((cmd_id_t)(intptr_t)lv_event_get_user_data(e));
}

void ask_bms(lv_event_t *e)
{
    int which = (int)(intptr_t)lv_event_get_user_data(e);
    model_lock();
    device_live_t *live = model_device(s_selected);
    bool seen = live && (which == 0 ? live->charge_sw_seen : which == 1 ? live->discharge_sw_seen : live->emergency_sw_seen);
    bool on = live && (which == 0 ? live->charge_sw : which == 1 ? live->discharge_sw : live->emergency_sw);
    model_unlock();
    if (!seen) {
        snprintf(s_toast, sizeof(s_toast), "Switch state not received yet");
        s_toast_until = now_ms() + 1800;
        show_screen(SCR_DEVICE);
        return;
    }
    cmd_id_t cmd = which == 0 ? (on ? CMD_CHG_OFF : CMD_CHG_ON)
                 : which == 1 ? (on ? CMD_DIS_OFF : CMD_DIS_ON)
                 : (on ? CMD_EMG_OFF : CMD_EMG_ON);
    ask_cmd_id(cmd);
}

void dialog_cancel(lv_event_t *e)
{
    LV_UNUSED(e);
    s_dialog = false;
    show_screen(SCR_DEVICE);
}

void dialog_ok(lv_event_t *e)
{
    LV_UNUSED(e);
    bool ok = cmd_uses_jk(s_pending_cmd)
        ? mqtt_mon_send_jk(s_selected, cmd_leaf(s_pending_cmd), cmd_word(s_pending_cmd))
        : mqtt_mon_send(s_selected, cmd_leaf(s_pending_cmd), cmd_word(s_pending_cmd));
    snprintf(s_toast, sizeof(s_toast), ok ? "Command sent" : "Command failed");
    s_toast_until = now_ms() + 1800;
    s_dialog = false;
    show_screen(SCR_DEVICE);
}

void build_controls(void)
{
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_body, 8, 0);
    lv_obj_t *info = panel(s_body, NULL);
    lv_obj_set_width(info, LV_PCT(100));
    kv_row(info, "Selected device", &s_ctrl_dev);
    kv_row(info, "Last command", &s_ctrl_last);
    s_ctrl_pin = label(info, "", &lv_font_montserrat_14, COL_MUTED);
    lv_obj_t *grid = lv_obj_create(s_body);
    style_screen(grid);
    lv_obj_set_width(grid, LV_PCT(100));
    lv_obj_set_flex_grow(grid, 1);
    lv_obj_set_layout(grid, LV_LAYOUT_GRID);
    static int32_t cols[] = {LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};
    static int32_t rows[] = {LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};
    lv_obj_set_grid_dsc_array(grid, cols, rows);
    lv_obj_set_style_pad_row(grid, 8, 0);
    lv_obj_set_style_pad_column(grid, 8, 0);
    const char *names[] = {"Start polling", "Stop polling", "Poll now", "Output on", "Output off", "Reboot inverter ESP"};
    uint32_t colors[] = {COL_CARD2, COL_CARD2, COL_CARD2, 0x1b3a24, 0x3a1b1b, 0x3a1b1b};
    for (int i = 0; i < 6; i++) {
        lv_obj_t *btn = button(grid, names[i], colors[i], COL_TEXT);
        lv_obj_set_grid_cell(btn, LV_GRID_ALIGN_STRETCH, i % 2, 1, LV_GRID_ALIGN_STRETCH, i / 2, 1);
        lv_obj_add_event_cb(btn, ask_cmd, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
}

void select_tab(lv_event_t *e)
{
    s_tab = (tab_id_t)(intptr_t)lv_event_get_user_data(e);
    s_dialog = false;
    show_screen(SCR_DEVICE);
}

void build_device(void)
{
    display_device_cfg_t *dev = &settings_get()->devices[s_selected];
    make_header(s_root, dev->name[0] ? dev->name : "Device", false, true);
    s_body = lv_obj_create(s_root);
    style_screen(s_body);
    lv_obj_set_size(s_body, 800 - 136, 428);
    lv_obj_set_pos(s_body, 0, 52);
    lv_obj_set_style_pad_all(s_body, 8, 0);
    if (s_tab == TAB_OVERVIEW) build_overview();
    else if (s_tab == TAB_INVERTER) build_inverter();
    else if (s_tab == TAB_BATTERY) build_battery();
    else build_controls();

    lv_obj_t *tabs = lv_obj_create(s_root);
    style_screen(tabs);
    lv_obj_set_size(tabs, 136, 428);
    lv_obj_set_pos(tabs, 800 - 136, 52);
    lv_obj_set_style_bg_color(tabs, lv_color_hex(COL_BG2), 0);
    lv_obj_set_style_border_side(tabs, LV_BORDER_SIDE_LEFT, 0);
    lv_obj_set_style_border_width(tabs, 1, 0);
    lv_obj_set_style_border_color(tabs, lv_color_hex(COL_BORDER), 0);
    lv_obj_set_flex_flow(tabs, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(tabs, 8, 0);
    lv_obj_set_style_pad_row(tabs, 8, 0);
    const char *names[] = {"Overview", "Inverter", "Battery", "Controls"};
    for (int i = 0; i < 4; i++) {
        lv_obj_t *btn = button(tabs, names[i], s_tab == (tab_id_t)i ? COL_ACCENT : COL_CARD, s_tab == (tab_id_t)i ? 0x111111 : COL_TEXT);
        lv_obj_set_style_text_font(lv_obj_get_child(btn, 0), &lv_font_montserrat_14, 0);
        lv_obj_set_width(btn, LV_PCT(100));
        lv_obj_set_flex_grow(btn, 1);
        lv_obj_add_event_cb(btn, select_tab, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }

    s_toast_lbl = label(s_root, s_toast, &lv_font_montserrat_14, COL_TEXT);
    lv_obj_align(s_toast_lbl, LV_ALIGN_BOTTOM_MID, -68, -12);
    if (!s_toast[0] || now_ms() > s_toast_until) lv_obj_add_flag(s_toast_lbl, LV_OBJ_FLAG_HIDDEN);

    if (s_dialog) {
        lv_obj_t *overlay = lv_obj_create(s_root);
        lv_obj_set_size(overlay, 800, 480);
        lv_obj_set_style_bg_color(overlay, lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_opa(overlay, LV_OPA_60, 0);
        lv_obj_set_style_border_width(overlay, 0, 0);
        s_dialog_box = panel(overlay, NULL);
        lv_obj_set_size(s_dialog_box, 460, 220);
        lv_obj_center(s_dialog_box);
        bool strong = cmd_is_strong(s_pending_cmd);
        label(s_dialog_box, cmd_title(s_pending_cmd), &lv_font_montserrat_20, strong ? COL_BAD : COL_TEXT);
        lv_label_set_text_fmt(label(s_dialog_box, "", &lv_font_montserrat_14, COL_MUTED),
                              "Command topic: %s/command",
                              cmd_uses_jk(s_pending_cmd) ? dev->jk : dev->growatt);
        lv_obj_t *actions = lv_obj_create(s_dialog_box);
        style_screen(actions);
        lv_obj_set_style_bg_opa(actions, LV_OPA_TRANSP, 0);
        lv_obj_set_width(actions, LV_PCT(100));
        lv_obj_set_height(actions, 52);
        lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(actions, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(actions, 8, 0);
        lv_obj_t *cancel = button(actions, "Cancel", COL_CARD2, COL_TEXT);
        lv_obj_set_size(cancel, 120, 44);
        lv_obj_add_event_cb(cancel, dialog_cancel, LV_EVENT_CLICKED, NULL);
        lv_obj_t *ok = button(actions, "Send", strong ? COL_BAD : COL_ACCENT, strong ? COL_TEXT : 0x111111);
        lv_obj_set_size(ok, 140, 44);
        lv_obj_add_event_cb(ok, dialog_ok, LV_EVENT_CLICKED, NULL);
    }
}


void refresh_device(void)
{
    uint32_t now = now_ms();
    model_lock();
    device_live_t *live = model_device(s_selected);
    if (!live) {
        model_unlock();
        return;
    }
    device_live_t snap = *live;
    model_unlock();
    device_view_state_t st = model_view_state(s_selected, now);
    if (s_dev_badge) {
        set_text_if(s_dev_badge, state_label(st));
        lv_obj_set_style_text_color(s_dev_badge, lv_color_hex(state_color(st)), 0);
    }
    if (s_tab == TAB_OVERVIEW) update_flow();
    if (s_tab == TAB_INVERTER && s_inv_out) {
        lv_label_set_text_fmt(s_inv_out, "%.1f V | %.2f Hz", snap.out_v, snap.out_hz);
        lv_label_set_text_fmt(s_inv_load, "%d W | %.1f%%", (int)lroundf(snap.load_w), snap.load_pct);
        lv_label_set_text(s_inv_prio, model_output_cfg(snap.output_config));
        for (int i = 0; i < 4; i++) {
            if (!s_prio_btn[i]) continue;
            bool on = snap.output_config == i;
            lv_obj_set_style_bg_color(s_prio_btn[i], lv_color_hex(on ? COL_ACCENT : COL_CARD2), 0);
            lv_obj_set_style_text_color(lv_obj_get_child(s_prio_btn[i], 0), lv_color_hex(on ? 0x111111 : COL_TEXT), 0);
        }
        lv_label_set_text(s_inv_chg, model_charge_cfg(snap.charge_config));
        lv_label_set_text_fmt(s_inv_energy, "%.1f / %.0f kWh", snap.today_kwh, snap.total_kwh);
        lv_label_set_text_fmt(s_inv_temp, "%.1f °C", snap.inv_temp);
        lv_label_set_text_fmt(s_inv_heat, "%.1f / %.1f °C", snap.dcdc, snap.buck);
        lv_label_set_text(s_inv_mqtt, st == DEV_VIEW_STALE ? "Stale" : (snap.mqtt_status[0] ? snap.mqtt_status : "-"));
        lv_label_set_text(s_inv_err, snap.errors[0] ? snap.errors : "None");
    }
    if (s_tab == TAB_BATTERY && s_bat_soc) {
        lv_label_set_text_fmt(s_bat_soc, "%d%%", (int)lroundf(snap.soc));
        lv_label_set_text(s_bat_sub,
            battery_is_charging(&snap) ? "Charging" : battery_is_discharging(&snap) ? "Discharging" : "Idle");
        lv_label_set_text_fmt(s_bat_pack, "%.2f V", snap.batt_v);
        lv_label_set_text_fmt(s_bat_delta, "%.1f A | %d W", snap.batt_a, (int)lroundf(snap.batt_w));
        lv_label_set_text_fmt(s_bat_cells, "%.3f V", snap.avg_cell);
        lv_label_set_text_fmt(s_bat_cell_sub, "d %.3f V", snap.delta);
        lv_label_set_text_fmt(s_bat_minmax, "%.3f / %.3f V", snap.min_cell, snap.max_cell);
        lv_label_set_text_fmt(s_bat_mos, "%.1f °C", snap.mos_temp);
        lv_label_set_text_fmt(s_bat_age, "%lus ago", (unsigned long)((now - snap.jk_ms) / 1000));
        lv_label_set_text_fmt(s_bat_flags, "%s | %s | %s", snap.charging ? "ON" : "OFF", snap.discharging ? "ON" : "OFF", snap.balancing ? "ON" : "OFF");
        const bool bms_seen[] = {snap.charge_sw_seen, snap.discharge_sw_seen, snap.emergency_sw_seen};
        const bool bms_on[] = {snap.charge_sw, snap.discharge_sw, snap.emergency_sw};
        const char *bms_names[] = {"Charge", "Discharge", "Emergency"};
        for (int i = 0; i < 3; i++) {
            if (!s_bms_btn[i]) continue;
            char text[24];
            if (!bms_seen[i]) snprintf(text, sizeof(text), "%s ?", bms_names[i]);
            else snprintf(text, sizeof(text), "%s %s", bms_names[i], bms_on[i] ? "ON" : "OFF");
            lv_label_set_text(lv_obj_get_child(s_bms_btn[i], 0), text);
            lv_obj_set_style_bg_color(s_bms_btn[i], lv_color_hex(bms_seen[i] && bms_on[i] ? 0x1b3a24 : COL_CARD2), 0);
        }
        lv_label_set_text(s_bat_err, snap.bms_errors[0] ? snap.bms_errors : "None");
        int count = snap.cell_count > 0 ? snap.cell_count : 16;
        if (count > 16) count = 16;
        for (int i = 0; i < 16; i++) {
            if (!s_cell[i]) continue;
            if (i < count && snap.cell_v[i] > 0) {
                lv_label_set_text_fmt(s_cell[i], "%.3f", snap.cell_v[i]);
                uint32_t col = COL_TEXT;
                if (fabsf(snap.cell_v[i] - snap.min_cell) < 0.0005f) col = COL_GRID;
                if (fabsf(snap.cell_v[i] - snap.max_cell) < 0.0005f) col = COL_WARN;
                lv_obj_set_style_text_color(s_cell[i], lv_color_hex(col), 0);
            } else {
                lv_label_set_text(s_cell[i], "-");
            }
        }
    }
    if (s_tab == TAB_CONTROLS && s_ctrl_dev) {
        display_device_cfg_t *dev = &settings_get()->devices[s_selected];
        lv_label_set_text_fmt(s_ctrl_dev, "%s | %s", dev->name, dev->growatt);
        lv_label_set_text(s_ctrl_last, snap.last_cmd);
        lv_label_set_text(s_ctrl_pin, dev->pin[0] ? "Commands use the PIN saved for this device." : "No PIN saved. Set one in Settings before sending a command.");
    }
    if (s_toast_lbl) {
        if (s_toast[0] && now <= s_toast_until) {
            lv_label_set_text(s_toast_lbl, s_toast);
            lv_obj_remove_flag(s_toast_lbl, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_toast_lbl, LV_OBJ_FLAG_HIDDEN);
        }
    }
}



