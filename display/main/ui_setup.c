#include "ui_setup.h"

#include "ui_common.h"
#include "ui_state.h"
#include "ui_home.h"
#include "mqtt_mon.h"
#include "ui_device.h"
#include "model.h"
#include "settings.h"
#include "wifi_app.h"
#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "lvgl.h"

void build_welcome(void)
{
    make_header(s_root, "ESPGrowatt", false, false);
    lv_obj_t *body = lv_obj_create(s_root);
    style_screen(body);
    lv_obj_set_size(body, 800, 428);
    lv_obj_align(body, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(body, 12, 0);
    label(body, "Set up this monitor", &lv_font_montserrat_28, COL_TEXT);
    lv_obj_t *p = label(body, "Join Wi-Fi, enter the shared MQTT broker, then add each inverter\nwith its own Growatt and JK-BMS topic prefixes.", &lv_font_montserrat_16, COL_MUTED);
    lv_obj_set_style_text_align(p, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *btn = button(body, "Start setup", COL_ACCENT, 0x111111);
    lv_obj_set_size(btn, 220, 52);
    lv_obj_add_event_cb(btn, go_setup, LV_EVENT_CLICKED, NULL);
}


/* battery_is_charging() / battery_is_discharging() live in ui_common.c. */


const char *field_label(field_id_t field)
{
    switch (field) {
        case FIELD_WIFI_PASS: return "Wi-Fi password";
        case FIELD_MQTT_HOST: return "Broker address";
        case FIELD_MQTT_PORT: return "Broker port";
        case FIELD_MQTT_USER: return "MQTT username";
        case FIELD_MQTT_PASS: return "MQTT password";
        case FIELD_NAME: return "Device name";
        case FIELD_GROWATT: return "Growatt prefix";
        case FIELD_JK: return "JK-BMS prefix";
        case FIELD_PIN: return "Command PIN";
        default: return "Unknown field";
    }
}

void open_field(lv_event_t *e)
{
    s_field = (field_id_t)(intptr_t)lv_event_get_user_data(e);
    show_screen(SCR_ENTRY);
}

char *field_buf(field_id_t field, size_t *len)
{
    display_settings_t *cfg = settings_get();
    switch (field) {
        case FIELD_WIFI_PASS: *len = sizeof(s_wifi_pass); return s_wifi_pass;
        case FIELD_MQTT_HOST: *len = sizeof(cfg->mqtt_host); return cfg->mqtt_host;
        case FIELD_MQTT_USER: *len = sizeof(cfg->mqtt_user); return cfg->mqtt_user;
        case FIELD_MQTT_PASS: *len = sizeof(cfg->mqtt_pass); return cfg->mqtt_pass;
        case FIELD_NAME: *len = sizeof(s_draft.name); return s_draft.name;
        case FIELD_GROWATT: *len = sizeof(s_draft.growatt); return s_draft.growatt;
        case FIELD_JK: *len = sizeof(s_draft.jk); return s_draft.jk;
        case FIELD_PIN: *len = sizeof(s_draft.pin); return s_draft.pin;
        default: *len = 0; return NULL;
    }
}

void entry_done(lv_event_t *e)
{
    LV_UNUSED(e);
    const char *text = lv_textarea_get_text(s_kb_ta);
    if (s_field == FIELD_MQTT_PORT) {
        int port = atoi(text);
        settings_get()->mqtt_port = port > 0 ? port : 1883;
    } else {
        size_t len = 0;
        char *dst = field_buf(s_field, &len);
        if (dst) {
            strncpy(dst, text, len - 1);
            dst[len - 1] = '\0';
        }
    }
    show_screen(SCR_SETUP);
}

void build_entry(void)
{
    make_header(s_root, field_label(s_field), false, false);
    label(s_root, field_label(s_field), &lv_font_montserrat_14, COL_MUTED);
    /* Child 0 is the header; the label just created is child 1. */
    lv_obj_align(lv_obj_get_child(s_root, 1), LV_ALIGN_TOP_LEFT, 16, 62);
    s_kb_ta = lv_textarea_create(s_root);
    lv_obj_set_size(s_kb_ta, 768, 48);
    lv_obj_align(s_kb_ta, LV_ALIGN_TOP_MID, 0, 84);
    lv_textarea_set_one_line(s_kb_ta, true);
    bool secret = s_field == FIELD_WIFI_PASS || s_field == FIELD_MQTT_PASS || s_field == FIELD_PIN;
    lv_textarea_set_password_mode(s_kb_ta, secret);
    if (s_field == FIELD_MQTT_PORT) {
        char port[8];
        snprintf(port, sizeof(port), "%d", settings_get()->mqtt_port);
        lv_textarea_set_text(s_kb_ta, port);
        lv_textarea_set_accepted_chars(s_kb_ta, "0123456789");
    } else {
        size_t len = 0;
        char *src = field_buf(s_field, &len);
        lv_textarea_set_text(s_kb_ta, src ? src : "");
        lv_textarea_set_max_length(s_kb_ta, (uint32_t)(len ? len - 1 : 16));
    }
    lv_obj_t *kb = lv_keyboard_create(s_root);
    lv_obj_set_size(kb, 800, 280);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(kb, s_kb_ta);
    lv_obj_add_event_cb(kb, entry_done, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(kb, go_back, LV_EVENT_CANCEL, NULL);
}

void choose_ssid(lv_event_t *e)
{
    int index = (int)(intptr_t)lv_event_get_user_data(e);
    const wifi_scan_item_t *item = wifi_app_scan_item(index);
    if (!item) return;
    strncpy(s_wifi_ssid, item->ssid, sizeof(s_wifi_ssid) - 1);
    if (item->open) s_wifi_pass[0] = '\0';
    s_field = FIELD_WIFI_PASS;
    if (!item->open) show_screen(SCR_ENTRY);
    else show_screen(SCR_SETUP);
}

void join_wifi(lv_event_t *e)
{
    LV_UNUSED(e);
    if (!s_wifi_ssid[0]) {
        strncpy(s_form_error, "Choose a network first.", sizeof(s_form_error) - 1);
        show_screen(SCR_SETUP);
        return;
    }
    display_settings_t *cfg = settings_get();
    strncpy(cfg->wifi_ssid, s_wifi_ssid, sizeof(cfg->wifi_ssid) - 1);
    strncpy(cfg->wifi_pass, s_wifi_pass, sizeof(cfg->wifi_pass) - 1);
    settings_save();
    wifi_app_connect(cfg->wifi_ssid, cfg->wifi_pass);
    s_setup = SETUP_MQTT;
    s_form_error[0] = '\0';
    show_screen(SCR_SETUP);
}

void setup_nav(lv_event_t *e)
{
    s_setup = (setup_id_t)(intptr_t)lv_event_get_user_data(e);
    s_form_error[0] = '\0';
    s_hold_delete = false;
    if (s_setup == SETUP_WIFI) wifi_app_scan_start();
    show_screen(SCR_SETUP);
}

void rescan_wifi(lv_event_t *e)
{
    LV_UNUSED(e);
    wifi_app_scan_start();
    show_screen(SCR_SETUP);
}

void save_broker(lv_event_t *e)
{
    LV_UNUSED(e);
    display_settings_t *cfg = settings_get();
    if (!cfg->mqtt_host[0]) {
        strncpy(s_form_error, "Enter the broker address.", sizeof(s_form_error) - 1);
        show_screen(SCR_SETUP);
        return;
    }
    settings_save();
    mqtt_mon_apply();
    s_setup = SETUP_DEVICES;
    show_screen(SCR_SETUP);
}

void toggle_tls(lv_event_t *e)
{
    LV_UNUSED(e);
    settings_get()->mqtt_tls = !settings_get()->mqtt_tls;
    show_screen(SCR_SETUP);
}

void edit_slot(lv_event_t *e)
{
    s_edit_slot = (int)(intptr_t)lv_event_get_user_data(e);
    s_draft = settings_get()->devices[s_edit_slot];
    s_draft.pin[0] = '\0';
    s_setup = SETUP_EDIT;
    s_form_error[0] = '\0';
    s_hold_delete = false;
    show_screen(SCR_SETUP);
}

int free_slot(void)
{
    display_settings_t *cfg = settings_get();
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        if (!cfg->devices[i].name[0] && !cfg->devices[i].growatt[0]) return i;
    }
    return -1;
}

void add_device(lv_event_t *e)
{
    LV_UNUSED(e);
    int slot = free_slot();
    if (slot < 0) return;
    memset(&s_draft, 0, sizeof(s_draft));
    s_draft.enabled = true;
    s_edit_slot = slot;
    s_setup = SETUP_EDIT;
    show_screen(SCR_SETUP);
}

void toggle_enable(lv_event_t *e)
{
    LV_UNUSED(e);
    s_draft.enabled = !s_draft.enabled;
    show_screen(SCR_SETUP);
}

void save_device(lv_event_t *e)
{
    LV_UNUSED(e);
    display_settings_t *cfg = settings_get();
    display_device_cfg_t previous = cfg->devices[s_edit_slot];
    if (!s_draft.pin[0] && previous.pin[0]) strncpy(s_draft.pin, previous.pin, sizeof(s_draft.pin) - 1);
    if (s_draft.pin[0] && (strlen(s_draft.pin) < 4 || strlen(s_draft.pin) > 31)) {
        strncpy(s_form_error, "PIN must be 4 to 31 characters.", sizeof(s_form_error) - 1);
        show_screen(SCR_SETUP);
        return;
    }
    cfg->devices[s_edit_slot] = s_draft;
    if (!settings_prefixes_unique(cfg, s_form_error, sizeof(s_form_error))) {
        cfg->devices[s_edit_slot] = previous;
        show_screen(SCR_SETUP);
        return;
    }
    settings_save();
    mqtt_mon_apply();
    s_setup = SETUP_DEVICES;
    s_form_error[0] = '\0';
    show_screen(SCR_SETUP);
}

void delete_device(lv_event_t *e)
{
    LV_UNUSED(e);
    if (!s_hold_delete) {
        s_hold_delete = true;
        show_screen(SCR_SETUP);
        return;
    }
    memset(&settings_get()->devices[s_edit_slot], 0, sizeof(display_device_cfg_t));
    settings_save();
    mqtt_mon_apply();
    s_hold_delete = false;
    s_setup = SETUP_DEVICES;
    show_screen(SCR_SETUP);
}

lv_obj_t *field_btn(lv_obj_t *parent, const char *caption, const char *value, field_id_t field)
{
    lv_obj_t *wrap = lv_obj_create(parent);
    style_screen(wrap);
    lv_obj_set_style_bg_opa(wrap, LV_OPA_TRANSP, 0);
    lv_obj_set_width(wrap, LV_PCT(48));
    lv_obj_set_height(wrap, 72);
    lv_obj_set_flex_flow(wrap, LV_FLEX_FLOW_COLUMN);
    label(wrap, caption, &lv_font_montserrat_12, COL_MUTED);
    lv_obj_t *btn = button(wrap, value && value[0] ? value : "Tap to enter", COL_CARD, COL_TEXT);
    lv_obj_set_width(btn, LV_PCT(100));
    lv_obj_set_height(btn, 44);
    lv_obj_add_event_cb(btn, open_field, LV_EVENT_CLICKED, (void *)(intptr_t)field);
    return btn;
}

void build_setup(void)
{
    const char *title = s_setup == SETUP_EDIT ? "Edit device" : "Settings";
    make_header(s_root, title, false, false);
    lv_obj_t *body = lv_obj_create(s_root);
    style_screen(body);
    lv_obj_set_size(body, 800, 428);
    lv_obj_align(body, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_pad_all(body, 10, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(body, 8, 0);
    display_settings_t *cfg = settings_get();

    if (s_setup != SETUP_EDIT) {
        lv_obj_t *steps = lv_obj_create(body);
        style_screen(steps);
        lv_obj_set_style_bg_opa(steps, LV_OPA_TRANSP, 0);
        lv_obj_set_width(steps, LV_PCT(100));
        lv_obj_set_height(steps, 28);
        lv_obj_set_flex_flow(steps, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(steps, 16, 0);
        label(steps, "1 Wi-Fi", &lv_font_montserrat_14, s_setup == SETUP_WIFI ? COL_ACCENT : COL_MUTED);
        label(steps, "2 Broker", &lv_font_montserrat_14, s_setup == SETUP_MQTT ? COL_ACCENT : COL_MUTED);
        label(steps, "3 Devices", &lv_font_montserrat_14, s_setup == SETUP_DEVICES ? COL_ACCENT : COL_MUTED);
    }

    if (s_setup == SETUP_WIFI) {
        if (!s_wifi_ssid[0] && cfg->wifi_ssid[0]) strncpy(s_wifi_ssid, cfg->wifi_ssid, sizeof(s_wifi_ssid) - 1);
        s_setup_list = lv_obj_create(body);
        lv_obj_set_width(s_setup_list, LV_PCT(100));
        lv_obj_set_flex_grow(s_setup_list, 1);
        lv_obj_set_style_bg_color(s_setup_list, lv_color_hex(COL_BG), 0);
        lv_obj_set_style_border_width(s_setup_list, 0, 0);
        lv_obj_set_flex_flow(s_setup_list, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(s_setup_list, 6, 0);
        if (wifi_app_scanning()) label(s_setup_list, "Scanning...", &lv_font_montserrat_14, COL_MUTED);
        else if (wifi_app_scan_count() == 0) label(s_setup_list, wifi_app_error()[0] ? wifi_app_error() : "No networks found", &lv_font_montserrat_14, COL_WARN);
        else label(s_setup_list, "Networks", &lv_font_montserrat_14, COL_MUTED);
        for (int i = 0; i < wifi_app_scan_count(); i++) {
            const wifi_scan_item_t *item = wifi_app_scan_item(i);
            char line[64];
            snprintf(line, sizeof(line), "%s  %s  %d dBm", item->ssid, item->open ? "Open" : "Secured", item->rssi);
            lv_obj_t *btn = button(s_setup_list, line, strcmp(s_wifi_ssid, item->ssid) == 0 ? COL_CARD2 : COL_CARD, COL_TEXT);
            lv_obj_set_width(btn, LV_PCT(100));
            lv_obj_set_height(btn, 44);
            lv_obj_add_event_cb(btn, choose_ssid, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        }
        if (s_wifi_ssid[0]) {
            char shown[48];
            snprintf(shown, sizeof(shown), "Password for %.32s", s_wifi_ssid);
            field_btn(body, shown, s_wifi_pass[0] ? "********" : "", FIELD_WIFI_PASS);
        }
        if (s_form_error[0]) label(body, s_form_error, &lv_font_montserrat_14, COL_BAD);
        lv_obj_t *actions = lv_obj_create(body);
        style_screen(actions);
        lv_obj_set_style_bg_opa(actions, LV_OPA_TRANSP, 0);
        lv_obj_set_width(actions, LV_PCT(100));
        lv_obj_set_height(actions, 52);
        lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(actions, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(actions, 8, 0);
        lv_obj_t *rescan = button(actions, "Rescan", COL_CARD, COL_TEXT);
        lv_obj_set_size(rescan, 120, 44);
        lv_obj_add_event_cb(rescan, rescan_wifi, LV_EVENT_CLICKED, NULL);
        lv_obj_t *skip = button(actions, "Skip for now", COL_CARD, COL_TEXT);
        lv_obj_set_size(skip, 150, 44);
        lv_obj_add_event_cb(skip, setup_nav, LV_EVENT_CLICKED, (void *)(intptr_t)SETUP_MQTT);
        lv_obj_t *join = button(actions, "Join network", COL_ACCENT, 0x111111);
        lv_obj_set_size(join, 160, 44);
        lv_obj_add_event_cb(join, join_wifi, LV_EVENT_CLICKED, NULL);
    } else if (s_setup == SETUP_MQTT) {
        lv_obj_t *grid = lv_obj_create(body);
        style_screen(grid);
        lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
        lv_obj_set_width(grid, LV_PCT(100));
        lv_obj_set_height(grid, 160);
        lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
        lv_obj_set_style_pad_column(grid, 12, 0);
        char port[8];
        snprintf(port, sizeof(port), "%d", cfg->mqtt_port);
        field_btn(grid, "Broker address", cfg->mqtt_host, FIELD_MQTT_HOST);
        field_btn(grid, "Port", port, FIELD_MQTT_PORT);
        field_btn(grid, "Username", cfg->mqtt_user[0] ? cfg->mqtt_user : "Optional", FIELD_MQTT_USER);
        field_btn(grid, "Password", cfg->mqtt_pass[0] ? "********" : "Optional", FIELD_MQTT_PASS);
        lv_obj_t *tls = button(body, cfg->mqtt_tls ? "Use TLS: On" : "Use TLS: Off", COL_CARD, COL_TEXT);
        lv_obj_set_width(tls, LV_PCT(100));
        lv_obj_set_height(tls, 44);
        lv_obj_add_event_cb(tls, toggle_tls, LV_EVENT_CLICKED, NULL);
        if (s_form_error[0]) label(body, s_form_error, &lv_font_montserrat_14, COL_BAD);
        lv_obj_t *actions = lv_obj_create(body);
        style_screen(actions);
        lv_obj_set_style_bg_opa(actions, LV_OPA_TRANSP, 0);
        lv_obj_set_width(actions, LV_PCT(100));
        lv_obj_set_height(actions, 52);
        lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(actions, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(actions, 8, 0);
        lv_obj_t *back = button(actions, "Back", COL_CARD, COL_TEXT);
        lv_obj_set_size(back, 120, 44);
        lv_obj_add_event_cb(back, setup_nav, LV_EVENT_CLICKED, (void *)(intptr_t)SETUP_WIFI);
        lv_obj_t *save = button(actions, "Save broker", COL_ACCENT, 0x111111);
        lv_obj_set_size(save, 160, 44);
        lv_obj_add_event_cb(save, save_broker, LV_EVENT_CLICKED, NULL);
    } else if (s_setup == SETUP_DEVICES) {
        s_setup_list = lv_obj_create(body);
        lv_obj_set_width(s_setup_list, LV_PCT(100));
        lv_obj_set_flex_grow(s_setup_list, 1);
        lv_obj_set_style_bg_opa(s_setup_list, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(s_setup_list, 0, 0);
        lv_obj_set_flex_flow(s_setup_list, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(s_setup_list, 6, 0);
        int named = 0;
        for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
            if (!cfg->devices[i].name[0]) continue;
            named++;
            char line[140];
            snprintf(line, sizeof(line), "%.23s   %.31s%s%.31s   %s",
                     cfg->devices[i].name, cfg->devices[i].growatt,
                     cfg->devices[i].jk[0] ? " | " : " | no BMS",
                     cfg->devices[i].jk[0] ? cfg->devices[i].jk : "",
                     cfg->devices[i].enabled ? "On" : "Off");
            lv_obj_t *btn = button(s_setup_list, line, COL_CARD, COL_TEXT);
            lv_obj_set_width(btn, LV_PCT(100));
            lv_obj_set_height(btn, 48);
            lv_obj_add_event_cb(btn, edit_slot, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        }
        if (named < DISPLAY_MAX_DEVICES) {
            lv_obj_t *add = button(body, "Add device", COL_CARD, COL_TEXT);
            lv_obj_set_width(add, 180);
            lv_obj_set_height(add, 44);
            lv_obj_add_event_cb(add, add_device, LV_EVENT_CLICKED, NULL);
        } else {
            label(body, "Four devices is the panel limit.", &lv_font_montserrat_14, COL_MUTED);
        }
        lv_obj_t *actions = lv_obj_create(body);
        style_screen(actions);
        lv_obj_set_style_bg_opa(actions, LV_OPA_TRANSP, 0);
        lv_obj_set_width(actions, LV_PCT(100));
        lv_obj_set_height(actions, 52);
        lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(actions, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(actions, 8, 0);
        lv_obj_t *back = button(actions, "Back", COL_CARD, COL_TEXT);
        lv_obj_set_size(back, 120, 44);
        lv_obj_add_event_cb(back, setup_nav, LV_EVENT_CLICKED, (void *)(intptr_t)SETUP_MQTT);
        lv_obj_t *done = button(actions, "Done", COL_ACCENT, 0x111111);
        lv_obj_set_size(done, 140, 44);
        lv_obj_add_event_cb(done, go_home, LV_EVENT_CLICKED, NULL);
    } else {
        lv_obj_t *grid = lv_obj_create(body);
        style_screen(grid);
        lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
        lv_obj_set_width(grid, LV_PCT(100));
        lv_obj_set_height(grid, 160);
        lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
        lv_obj_set_style_pad_column(grid, 12, 0);
        field_btn(grid, "Name", s_draft.name, FIELD_NAME);
        field_btn(grid, "Growatt prefix", s_draft.growatt, FIELD_GROWATT);
        field_btn(grid, "JK-BMS prefix", s_draft.jk[0] ? s_draft.jk : "Optional", FIELD_JK);
        field_btn(grid, "Command PIN", s_draft.pin[0] ? "********" : "Leave blank to keep saved", FIELD_PIN);
        lv_obj_t *en = button(body, s_draft.enabled ? "Show on overview: On" : "Show on overview: Off", COL_CARD, COL_TEXT);
        lv_obj_set_width(en, LV_PCT(100));
        lv_obj_set_height(en, 44);
        lv_obj_add_event_cb(en, toggle_enable, LV_EVENT_CLICKED, NULL);
        if (s_form_error[0]) label(body, s_form_error, &lv_font_montserrat_14, COL_BAD);
        lv_obj_t *actions = lv_obj_create(body);
        style_screen(actions);
        lv_obj_set_style_bg_opa(actions, LV_OPA_TRANSP, 0);
        lv_obj_set_width(actions, LV_PCT(100));
        lv_obj_set_height(actions, 52);
        lv_obj_set_flex_flow(actions, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(actions, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(actions, 8, 0);
        lv_obj_t *cancel = button(actions, "Cancel", COL_CARD, COL_TEXT);
        lv_obj_set_size(cancel, 120, 44);
        lv_obj_add_event_cb(cancel, setup_nav, LV_EVENT_CLICKED, (void *)(intptr_t)SETUP_DEVICES);
        lv_obj_t *del = button(actions, s_hold_delete ? "Tap again to delete" : "Delete", COL_BAD, COL_TEXT);
        lv_obj_set_size(del, 200, 44);
        lv_obj_add_event_cb(del, delete_device, LV_EVENT_CLICKED, NULL);
        lv_obj_t *save = button(actions, "Save device", COL_ACCENT, 0x111111);
        lv_obj_set_size(save, 150, 44);
        lv_obj_add_event_cb(save, save_device, LV_EVENT_CLICKED, NULL);
    }
}
