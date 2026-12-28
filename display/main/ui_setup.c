/* Setup and entry screens: welcome, Wi-Fi, broker, device list and keyboard entry. */

#include "ui_setup.h"

#include "syslog_client.h"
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

/* Builds the first-boot welcome screen with a Start setup button. */
void build_welcome(void)
{
    make_header(g_ui.root, "ESPGrowatt", false, false);
    lv_obj_t *body = lv_obj_create(g_ui.root);
    style_screen(body);
    lv_obj_set_size(body, SCREEN_W, BODY_H);
    lv_obj_align(body, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(body, 12, 0);
    label(body, "Set up this monitor", &lv_font_montserrat_28, COL_TEXT);
    lv_obj_t *p = label(body, "Join Wi-Fi, enter the shared MQTT broker, then add each inverter\nwith its own Growatt and JK-BMS topic prefixes.", &lv_font_montserrat_16, COL_MUTED);
    lv_obj_set_style_text_align(p, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t *btn = button(body, "Start setup", COL_ACCENT, COL_DARK_TEXT);
    lv_obj_set_size(btn, 220, ACTION_H);
    lv_obj_add_event_cb(btn, go_setup, LV_EVENT_CLICKED, NULL);
}


/* battery_is_charging() / battery_is_discharging() live in ui_common.c. */


/* Maps a field_id to its human-readable label. */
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
        case FIELD_DEVICE_IP: return "Device IP address";
        case FIELD_SYSLOG_HOST: return "Syslog host";
        case FIELD_SYSLOG_PORT: return "Syslog port";
        case FIELD_SYSLOG_TAG: return "Syslog tag";
        default: return "Unknown field";
    }
}

/* Event handler: open the entry/keyboard screen for the given field. */
void open_field(lv_event_t *e)
{
    g_ui.field = (field_id_t)(intptr_t)lv_event_get_user_data(e);
    show_screen(SCR_ENTRY);
}

/* Returns the storage buffer (and length) for a field's value. */
char *field_buf(field_id_t field, size_t *len)
{
    display_settings_t *cfg = settings_get();
    switch (field) {
        case FIELD_WIFI_PASS: *len = sizeof(g_ui.wifi_pass); return g_ui.wifi_pass;
        case FIELD_MQTT_HOST: *len = sizeof(cfg->mqtt_host); return cfg->mqtt_host;
        case FIELD_MQTT_USER: *len = sizeof(cfg->mqtt_user); return cfg->mqtt_user;
        case FIELD_MQTT_PASS: *len = sizeof(cfg->mqtt_pass); return cfg->mqtt_pass;
        case FIELD_NAME: *len = sizeof(g_ui.draft.name); return g_ui.draft.name;
        case FIELD_GROWATT: *len = sizeof(g_ui.draft.growatt); return g_ui.draft.growatt;
        case FIELD_JK: *len = sizeof(g_ui.draft.jk); return g_ui.draft.jk;
        case FIELD_PIN: *len = sizeof(g_ui.draft.pin); return g_ui.draft.pin;
        case FIELD_DEVICE_IP: *len = sizeof(g_ui.draft.ip); return g_ui.draft.ip;
        case FIELD_SYSLOG_HOST: *len = sizeof(cfg->syslog_host); return cfg->syslog_host;
        case FIELD_SYSLOG_TAG: *len = sizeof(cfg->syslog_tag); return cfg->syslog_tag;
        default: *len = 0; return NULL;
    }
}

/* Event handler: commit the keyboard entry (port as int, others as string) and return to setup. */
void entry_done(lv_event_t *e)
{
    LV_UNUSED(e);
    const char *text = lv_textarea_get_text(setup_state.kb_ta);
    settings_take_lock();
    if (g_ui.field == FIELD_MQTT_PORT) {
        int port = atoi(text);
        settings_get()->mqtt_port = port > 0 ? port : 1883;
    } else if (g_ui.field == FIELD_SYSLOG_PORT) {
        int port = atoi(text);
        settings_get()->syslog_port = port > 0 && port <= 65535 ? port : SYSLOG_DEFAULT_PORT;
    } else {
        size_t len = 0;
        char *dst = field_buf(g_ui.field, &len);
        if (dst) {
            strncpy(dst, text, len - 1);
            dst[len - 1] = '\0';
        }
    }
    settings_give_lock();
    show_screen(SCR_SETUP);
}

/* Builds the entry/keyboard screen for the currently selected field. */
void build_entry(void)
{
    make_header(g_ui.root, field_label(g_ui.field), false, false);
    label(g_ui.root, field_label(g_ui.field), &lv_font_montserrat_14, COL_MUTED);
    /* Child 0 is the header; the label just created is child 1. */
    lv_obj_align(lv_obj_get_child(g_ui.root, 1), LV_ALIGN_TOP_LEFT, 16, 62);
    setup_state.kb_ta = lv_textarea_create(g_ui.root);
    lv_obj_set_size(setup_state.kb_ta, 768, 48);
    lv_obj_align(setup_state.kb_ta, LV_ALIGN_TOP_MID, 0, 84);
    lv_textarea_set_one_line(setup_state.kb_ta, true);
    bool secret = g_ui.field == FIELD_WIFI_PASS || g_ui.field == FIELD_MQTT_PASS || g_ui.field == FIELD_PIN;
    lv_textarea_set_password_mode(setup_state.kb_ta, secret);
    if (g_ui.field == FIELD_MQTT_PORT) {
        char port[8];
        snprintf(port, sizeof(port), "%d", settings_get()->mqtt_port);
        lv_textarea_set_text(setup_state.kb_ta, port);
        lv_textarea_set_accepted_chars(setup_state.kb_ta, "0123456789");
    } else if (g_ui.field == FIELD_SYSLOG_PORT) {
        char port[8];
        snprintf(port, sizeof(port), "%d", settings_get()->syslog_port);
        lv_textarea_set_text(setup_state.kb_ta, port);
        lv_textarea_set_accepted_chars(setup_state.kb_ta, "0123456789");
    } else if (g_ui.field == FIELD_DEVICE_IP) {
        size_t len = 0;
        char *src = field_buf(g_ui.field, &len);
        lv_textarea_set_text(setup_state.kb_ta, src ? src : "");
        lv_textarea_set_accepted_chars(setup_state.kb_ta, "0123456789.");
        lv_textarea_set_max_length(setup_state.kb_ta, (uint32_t)(len ? len - 1 : 16));
    } else {
        size_t len = 0;
        char *src = field_buf(g_ui.field, &len);
        lv_textarea_set_text(setup_state.kb_ta, src ? src : "");
        lv_textarea_set_max_length(setup_state.kb_ta, (uint32_t)(len ? len - 1 : 16));
    }
    lv_obj_t *kb = lv_keyboard_create(g_ui.root);
    lv_obj_set_size(kb, SCREEN_W, KEYBOARD_H);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_textarea(kb, setup_state.kb_ta);
    lv_obj_add_event_cb(kb, entry_done, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(kb, go_back, LV_EVENT_CANCEL, NULL);
}

/* Event handler: select a scanned Wi-Fi network for joining. */
void choose_ssid(lv_event_t *e)
{
    int index = (int)(intptr_t)lv_event_get_user_data(e);
    const wifi_scan_item_t *item = wifi_app_scan_item(index);
    if (!item) return;
    strncpy(g_ui.wifi_ssid, item->ssid, sizeof(g_ui.wifi_ssid) - 1);
    g_ui.wifi_ssid[sizeof(g_ui.wifi_ssid) - 1] = '\0';
    if (item->open) g_ui.wifi_pass[0] = '\0';
    g_ui.field = FIELD_WIFI_PASS;
    if (!item->open) show_screen(SCR_ENTRY);
    else show_screen(SCR_SETUP);
}

/* Event handler: join the selected Wi-Fi network with the entered password. */
void join_wifi(lv_event_t *e)
{
    LV_UNUSED(e);
    if (!g_ui.wifi_ssid[0]) {
        strncpy(g_ui.form_error, "Choose a network first.", sizeof(g_ui.form_error) - 1);
        show_screen(SCR_SETUP);
        return;
    }
    display_settings_t *cfg = settings_get();
    settings_take_lock();
    /* 1.3.1-rc4: on reselect of a stored SSID, do not overwrite the stored
     * password with an unentered (empty) g_ui.wifi_pass — that was the
     * "reselecting the network then it connects" symptom: the first
     * Join overwrote cfg->wifi_pass with empty and the next boot used
     * an empty password. Preserve the stored password when the UI did
     * not supply one for the same SSID. */
    bool preserved_stored_pass = false;
    if (!g_ui.wifi_pass[0] && cfg->wifi_pass[0]
        && cfg->wifi_ssid[0] && strcmp(cfg->wifi_ssid, g_ui.wifi_ssid) == 0) {
        preserved_stored_pass = true;
    }
    /* 1.3.1-rc5: clear the last-good BSSID/channel lock only when the
     * SSID is changing — the old lock belongs to the old network.
     * On a reselect of the same SSID, keep the stored lock (wifi_app
     * re-discovers it on the next GOT_IP and settings_save preserves
     * it). */
    bool same_ssid = cfg->wifi_ssid[0] && strcmp(cfg->wifi_ssid, g_ui.wifi_ssid) == 0;
    if (!same_ssid) {
        cfg->wifi_bssid[0] = '\0';
        cfg->wifi_channel = 0;
    }
    strncpy(cfg->wifi_ssid, g_ui.wifi_ssid, sizeof(cfg->wifi_ssid) - 1);
    cfg->wifi_ssid[sizeof(cfg->wifi_ssid) - 1] = '\0';
    if (!preserved_stored_pass) {
        strncpy(cfg->wifi_pass, g_ui.wifi_pass, sizeof(cfg->wifi_pass) - 1);
        cfg->wifi_pass[sizeof(cfg->wifi_pass) - 1] = '\0';
    }
    settings_give_lock();
    settings_save();
    wifi_app_connect(cfg->wifi_ssid, cfg->wifi_pass);
    g_ui.setup = g_ui.first_boot ? SETUP_MQTT : SETUP_MAIN;
    g_ui.form_error[0] = '\0';
    show_screen(SCR_SETUP);
}

/* Event handler: skip Wi-Fi in first setup, or return to the Settings landing page in edit mode. */
void skip_wifi(lv_event_t *e)
{
    LV_UNUSED(e);
    g_ui.setup = g_ui.first_boot ? SETUP_MQTT : SETUP_MAIN;
    g_ui.form_error[0] = '\0';
    show_screen(SCR_SETUP);
}

/* Event handler: navigate between setup pages (Wi-Fi/MQTT/devices). */
void setup_nav(lv_event_t *e)
{
    g_ui.setup = (setup_id_t)(intptr_t)lv_event_get_user_data(e);
    g_ui.form_error[0] = '\0';
    g_ui.hold_delete = false;
    if (g_ui.setup == SETUP_WIFI) wifi_app_scan_start();
    show_screen(SCR_SETUP);
}

/* Event handler: re-scan for Wi-Fi networks. */
void rescan_wifi(lv_event_t *e)
{
    LV_UNUSED(e);
    wifi_app_scan_start();
    show_screen(SCR_SETUP);
}

/* Event handler: save MQTT broker settings. */
void save_broker(lv_event_t *e)
{
    LV_UNUSED(e);
    display_settings_t *cfg = settings_get();
    settings_take_lock();
    bool have_host = cfg->mqtt_host[0] != '\0';
    settings_give_lock();
    if (!have_host) {
        strncpy(g_ui.form_error, "Enter the broker address.", sizeof(g_ui.form_error) - 1);
        show_screen(SCR_SETUP);
        return;
    }
    settings_save();
    mqtt_mon_apply();
    g_ui.setup = g_ui.first_boot ? SETUP_DEVICES : SETUP_MAIN;
    show_screen(SCR_SETUP);
}

/* Event handler: choose a home display count (1, 2, or 4) and save it. */
void set_home_count(lv_event_t *e)
{
    int count = (int)(intptr_t)lv_event_get_user_data(e);
    if (settings_set_home_count(count)) {
        g_ui.setup = SETUP_MAIN;
        show_screen(SCR_SETUP);
    }
}

/* Event handler: toggle TLS for the MQTT broker. */
void toggle_tls(lv_event_t *e)
{
    LV_UNUSED(e);
    settings_take_lock();
    settings_get()->mqtt_tls = !settings_get()->mqtt_tls;
    settings_give_lock();
    show_screen(SCR_SETUP);
}

/* Event handler: toggle syslog enablement (runtime flag, v1.1.22). */
void toggle_syslog_enabled(lv_event_t *e)
{
    LV_UNUSED(e);
    settings_take_lock();
    settings_get()->syslog_enabled = !settings_get()->syslog_enabled;
    settings_give_lock();
    show_screen(SCR_SETUP);
}

/* Event handler: set syslog level (0=DEBUG, 1=INFO, 2=WARN, 3=ERROR). */
void set_syslog_level(lv_event_t *e)
{
    int level = (int)(intptr_t)lv_event_get_user_data(e);
    if (level < 0 || level > 3) return;
    settings_take_lock();
    settings_get()->syslog_level = level;
    settings_give_lock();
    show_screen(SCR_SETUP);
}

/* Event handler: save syslog settings and refresh the worker. */
void save_syslog(lv_event_t *e)
{
    LV_UNUSED(e);
    if (!SYSLOG_ENABLED) return;
    settings_save();
    syslog_client_update_config();
    g_ui.setup = SETUP_MAIN;
    g_ui.form_error[0] = '\0';
    show_screen(SCR_SETUP);
}

/* Validates an edit-slot index before any settings_get()->devices[edit_slot] access. */
static bool valid_edit_slot(int slot)
{
    return slot >= 0 && slot < DISPLAY_MAX_DEVICES;
}

/* Event handler: edit a device slot's fields. */
void edit_slot(lv_event_t *e)
{
    int slot = (int)(intptr_t)lv_event_get_user_data(e);
    if (!valid_edit_slot(slot)) return;
    g_ui.edit_slot = slot;
    g_ui.draft = settings_get()->devices[g_ui.edit_slot];
    g_ui.draft.pin[0] = '\0';
    g_ui.setup = SETUP_EDIT;
    g_ui.form_error[0] = '\0';
    g_ui.hold_delete = false;
    show_screen(SCR_SETUP);
}

/* Returns the first free device slot (name and growatt empty), or -1. */
int free_slot(void)
{
    display_settings_t *cfg = settings_get();
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        if (!cfg->devices[i].name[0] && !cfg->devices[i].growatt[0]) return i;
    }
    return -1;
}

/* Event handler: add a new device. */
void add_device(lv_event_t *e)
{
    LV_UNUSED(e);
    int slot = free_slot();
    if (slot < 0) return;
    memset(&g_ui.draft, 0, sizeof(g_ui.draft));
    g_ui.draft.enabled = true;
    g_ui.edit_slot = slot;
    g_ui.setup = SETUP_EDIT;
    show_screen(SCR_SETUP);
}

/* Event handler: enable/disable a device. */
void toggle_enable(lv_event_t *e)
{
    LV_UNUSED(e);
    g_ui.draft.enabled = !g_ui.draft.enabled;
    show_screen(SCR_SETUP);
}

/* Event handler: save a device's settings. */
void save_device(lv_event_t *e)
{
    LV_UNUSED(e);
    if (!valid_edit_slot(g_ui.edit_slot)) return;
    display_settings_t *cfg = settings_get();
    settings_take_lock();
    display_device_cfg_t previous = cfg->devices[g_ui.edit_slot];
    if (!g_ui.draft.pin[0] && previous.pin[0]) strncpy(g_ui.draft.pin, previous.pin, sizeof(g_ui.draft.pin) - 1);
    bool pin_ok = !(g_ui.draft.pin[0] && (strlen(g_ui.draft.pin) < 4 || strlen(g_ui.draft.pin) > 31));
    if (!pin_ok) {
        settings_give_lock();
        strncpy(g_ui.form_error, "PIN must be 4 to 31 characters.", sizeof(g_ui.form_error) - 1);
        show_screen(SCR_SETUP);
        return;
    }
    if (!settings_valid_ip(g_ui.draft.ip)) {
        settings_give_lock();
        strncpy(g_ui.form_error, "Device IP must be an IPv4 dotted-quad (e.g. 192.168.8.231) or empty.", sizeof(g_ui.form_error) - 1);
        show_screen(SCR_SETUP);
        return;
    }
    cfg->devices[g_ui.edit_slot] = g_ui.draft;
    bool unique = settings_prefixes_unique(cfg, g_ui.form_error, sizeof(g_ui.form_error));
    if (!unique) {
        cfg->devices[g_ui.edit_slot] = previous;
        settings_give_lock();
        show_screen(SCR_SETUP);
        return;
    }
    settings_give_lock();
    settings_save();
    mqtt_mon_apply();
    g_ui.setup = SETUP_DEVICES;
    g_ui.form_error[0] = '\0';
    show_screen(SCR_SETUP);
}

/* Event handler: delete a device. */
void delete_device(lv_event_t *e)
{
    LV_UNUSED(e);
    if (!valid_edit_slot(g_ui.edit_slot)) return;
    if (!g_ui.hold_delete) {
        g_ui.hold_delete = true;
        show_screen(SCR_SETUP);
        return;
    }
    settings_take_lock();
    memset(&settings_get()->devices[g_ui.edit_slot], 0, sizeof(display_device_cfg_t));
    settings_give_lock();
    settings_save();
    mqtt_mon_apply();
    g_ui.hold_delete = false;
    g_ui.setup = SETUP_DEVICES;
    show_screen(SCR_SETUP);
}

/* Creates a labelled field button in the setup list.
 * v1.2.13: wrap height 64 (label 12 + 44 px touch button + 4 px pad_row)
 * so 3 rows of fields (5 fields, 2 per row) fit in 192 px + 2×6 pad_row
 * = 204 px, keeping the Edit-device page within BODY_H (428 px). Flex
 * START + no grow stops the parent row-wrap from stretching the
 * 64 px wrap to the row/container height. */
lv_obj_t *field_btn(lv_obj_t *parent, const char *caption, const char *value, field_id_t field)
{
    lv_obj_t *wrap = lv_obj_create(parent);
    style_screen(wrap);
    lv_obj_set_style_bg_opa(wrap, LV_OPA_TRANSP, 0);
    lv_obj_set_width(wrap, LV_PCT(48));
    lv_obj_set_height(wrap, 64);
    lv_obj_set_style_pad_row(wrap, 4, 0);
    lv_obj_set_flex_flow(wrap, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(wrap, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_flex_grow(wrap, 0);
    label(wrap, caption, &lv_font_montserrat_12, COL_MUTED);
    lv_obj_t *btn = button(wrap, value && value[0] ? value : "Tap to enter", COL_CARD, COL_TEXT);
    lv_obj_set_width(btn, LV_PCT(100));
    lv_obj_set_height(btn, 44);
    lv_obj_set_flex_grow(btn, 0);
    lv_obj_add_event_cb(btn, open_field, LV_EVENT_CLICKED, (void *)(intptr_t)field);
    return btn;
}

/* Creates one compact Settings card: 110 px tall (Montserrat 14 title +
 * status, single line, dot-truncated + 36 px button), pad 6 / pad_row 6.
 * Full-width cards use LV_PCT(100); two-column cards use width 391
 * ( (800 - 2*6 pad_all - 6 pad_column) / 2 = 391 ).
 * Total: 3 rows × 110 + 2 × 6 pad_row + 2 × 6 pad_all = 354 <= BODY_H (428). */
static lv_obj_t *settings_card(lv_obj_t *parent, const char *title, const char *status,
                                uint32_t status_color, const char *btn_text, setup_id_t target,
                                int width)
{
    lv_obj_t *card = lv_obj_create(parent);
    style_screen(card);
    lv_obj_set_style_bg_color(card, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_border_color(card, lv_color_hex(COL_BORDER), 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_radius(card, 10, 0);
    lv_obj_set_style_pad_all(card, 6, 0);
    lv_obj_set_style_pad_row(card, 6, 0);
    lv_obj_set_width(card, width);
    lv_obj_set_height(card, 110);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    /* v1.2.13: START + no grow so a row-wrap / column parent
     * cannot stretch the 110 px card (or its 36 px button) to the
     * container height. Applies to the full-width Devices card too,
     * which is built through this same function. */
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_flex_grow(card, 0);

    lv_obj_t *t = label(card, title, &lv_font_montserrat_14, COL_TEXT);
    lv_obj_set_width(t, LV_PCT(100));

    lv_obj_t *s = label(card, status, &lv_font_montserrat_14, status_color);
    lv_obj_set_width(s, LV_PCT(100));
    lv_label_set_long_mode(s, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s, LV_TEXT_ALIGN_LEFT, 0);

    lv_obj_t *btn = button(card, btn_text, COL_ACCENT, COL_DARK_TEXT);
    lv_obj_set_width(btn, LV_PCT(100));
    lv_obj_set_height(btn, 36);
    lv_obj_set_flex_grow(btn, 0);
    lv_obj_add_event_cb(btn, setup_nav, LV_EVENT_CLICKED, (void *)(intptr_t)target);
    return card;
}

/* Builds the post-setup Settings landing page: current Wi-Fi, broker,
 * syslog, home display and devices summary as a 2-column row-wrap grid
 * of compact cards (Devices full-width), with no scroll. */
void build_settings_main(void)
{
    make_header(g_ui.root, "Settings", false, false);
    lv_obj_t *body = lv_obj_create(g_ui.root);
    style_screen(body);
    lv_obj_set_size(body, SCREEN_W, BODY_H);
    lv_obj_align(body, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_pad_all(body, 6, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(body, 6, 0);
    /* v1.2.13: START (not default/stretch) so the column parent does not
     * stretch the grid or the full-width Devices card to BODY_H. */
    lv_obj_set_flex_align(body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    display_settings_t *cfg = settings_get();

    lv_obj_t *grid = lv_obj_create(body);
    style_screen(grid);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_width(grid, LV_PCT(100));
    /* v1.2.13: explicit height 226 = 2 rows of 110 px cards + 6 pad_row.
     * A fixed height plus START + no grow stops LVGL stretching
     * the 110 px cards to ~428 px. */
    lv_obj_set_height(grid, 226);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_flex_grow(grid, 0);
    lv_obj_set_style_pad_column(grid, 6, 0);
    lv_obj_set_style_pad_row(grid, 6, 0);

    /* Wi-Fi summary. */
    char wifi_line[96];
    const char *ip = wifi_app_ip();
    /* Use a plain ASCII hyphen: the em dash (U+2014) is not in the
     * Montserrat 14 glyph range (0x20-0x7F, 0xB0, 0x2022), so LVGL
     * renders it blank. */
    if (wifi_app_connected() && ip[0]) {
        snprintf(wifi_line, sizeof(wifi_line), "%s - %s",
                  cfg->wifi_ssid[0] ? cfg->wifi_ssid : "Not set", ip);
    } else if (wifi_app_connected()) {
        snprintf(wifi_line, sizeof(wifi_line), "%s  Connected",
                  cfg->wifi_ssid[0] ? cfg->wifi_ssid : "Not set");
    } else {
        snprintf(wifi_line, sizeof(wifi_line), "%s - No IP",
                  cfg->wifi_ssid[0] ? cfg->wifi_ssid : "Not set");
    }
    settings_card(grid, "Wi-Fi", wifi_line,
                  wifi_app_connected() ? COL_OK : COL_MUTED, "Change Wi-Fi",
                  SETUP_WIFI, 391);

    /* Broker summary. */
    char broker_line[80];
    snprintf(broker_line, sizeof(broker_line), "%s:%d%s",
             cfg->mqtt_host[0] ? cfg->mqtt_host : "Not set",
             cfg->mqtt_port, cfg->mqtt_tls ? "  TLS" : "");
    settings_card(grid, "MQTT Broker", broker_line,
                  mqtt_mon_connected() ? COL_OK : COL_MUTED, "Change broker",
                  SETUP_MQTT, 391);

    /* Syslog summary (v1.1.22). */
    char syslog_line[80];
    snprintf(syslog_line, sizeof(syslog_line), "%s:%d%s",
             cfg->syslog_host[0] ? cfg->syslog_host : "Not set",
             cfg->syslog_port, cfg->syslog_enabled ? "  On" : "  Off");
    settings_card(grid, "Syslog", syslog_line,
                  cfg->syslog_enabled ? COL_OK : COL_MUTED, "Change syslog",
                  SETUP_SYSLOG, 391);

    /* Home display summary. */
    char home_line[64];
    snprintf(home_line, sizeof(home_line), "Show %s per page", home_count_label(settings_home_count()));
    settings_card(grid, "Home display", home_line, COL_MUTED, "Change home display",
                  SETUP_HOME_COUNT, 391);

    /* Devices summary (full-width, second grid row wraps to one card).
     * A 110 px full-width card is 6 px below the 2-column grid, keeping
     * the total at 354 px <= BODY_H (428 px). Built through settings_card(),
     * so it inherits flex_grow(0) and START flex_align. */
    int named = 0;
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) if (cfg->devices[i].name[0]) named++;
    char dev_line[80];
    snprintf(dev_line, sizeof(dev_line), "%d of %d devices configured", named, DISPLAY_MAX_DEVICES);
    settings_card(body, "Devices", dev_line, COL_MUTED, "Manage devices",
                  SETUP_DEVICES, LV_PCT(100));
}

/* Builds the setup screen for the current setup_id (Wi-Fi/MQTT/devices/edit). */
void build_setup(void)
{
    if (g_ui.setup == SETUP_MAIN) {
        build_settings_main();
        return;
    }
    const char *title = g_ui.setup == SETUP_EDIT ? "Edit device" : "Settings";
    make_header(g_ui.root, title, false, false);
    lv_obj_t *body = lv_obj_create(g_ui.root);
    style_screen(body);
    lv_obj_set_size(body, SCREEN_W, BODY_H);
    lv_obj_align(body, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_pad_all(body, 10, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(body, 8, 0);
    display_settings_t *cfg = settings_get();

    if (g_ui.setup == SETUP_WIFI || g_ui.setup == SETUP_MQTT || g_ui.setup == SETUP_DEVICES) {
        lv_obj_t *steps = lv_obj_create(body);
        style_screen(steps);
        lv_obj_set_style_bg_opa(steps, LV_OPA_TRANSP, 0);
        lv_obj_set_width(steps, LV_PCT(100));
        lv_obj_set_height(steps, 28);
        lv_obj_set_flex_flow(steps, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(steps, 16, 0);
        label(steps, "1 Wi-Fi", &lv_font_montserrat_14, g_ui.setup == SETUP_WIFI ? COL_ACCENT : COL_MUTED);
        label(steps, "2 Broker", &lv_font_montserrat_14, g_ui.setup == SETUP_MQTT ? COL_ACCENT : COL_MUTED);
        label(steps, "3 Devices", &lv_font_montserrat_14, g_ui.setup == SETUP_DEVICES ? COL_ACCENT : COL_MUTED);
    }

    if (g_ui.setup == SETUP_WIFI) {
        if (!g_ui.wifi_ssid[0] && cfg->wifi_ssid[0]) {
            strncpy(g_ui.wifi_ssid, cfg->wifi_ssid, sizeof(g_ui.wifi_ssid) - 1);
            g_ui.wifi_ssid[sizeof(g_ui.wifi_ssid) - 1] = '\0';
        }
        /* 1.3.1-rc4: restore the stored password too, so reselecting a
         * stored network without re-entering the password does not
         * leave g_ui.wifi_pass empty (join_wifi then preserves it). */
        if (!g_ui.wifi_pass[0] && cfg->wifi_pass[0]) {
            strncpy(g_ui.wifi_pass, cfg->wifi_pass, sizeof(g_ui.wifi_pass) - 1);
            g_ui.wifi_pass[sizeof(g_ui.wifi_pass) - 1] = '\0';
        }
        setup_state.list = lv_obj_create(body);
        lv_obj_set_width(setup_state.list, LV_PCT(100));
        lv_obj_set_flex_grow(setup_state.list, 1);
        lv_obj_set_style_bg_color(setup_state.list, lv_color_hex(COL_BG), 0);
        lv_obj_set_style_border_width(setup_state.list, 0, 0);
        lv_obj_set_flex_flow(setup_state.list, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(setup_state.list, 6, 0);
        if (wifi_app_scanning()) label(setup_state.list, "Scanning...", &lv_font_montserrat_14, COL_MUTED);
        else if (wifi_app_scan_count() == 0) label(setup_state.list, wifi_app_error()[0] ? wifi_app_error() : "No networks found", &lv_font_montserrat_14, COL_WARN);
        else label(setup_state.list, "Networks", &lv_font_montserrat_14, COL_MUTED);
        for (int i = 0; i < wifi_app_scan_count(); i++) {
            const wifi_scan_item_t *item = wifi_app_scan_item(i);
            char line[64];
            snprintf(line, sizeof(line), "%s  %s  %d dBm", item->ssid, item->open ? "Open" : "Secured", item->rssi);
            lv_obj_t *btn = button(setup_state.list, line, strcmp(g_ui.wifi_ssid, item->ssid) == 0 ? COL_CARD2 : COL_CARD, COL_TEXT);
            lv_obj_set_width(btn, LV_PCT(100));
            lv_obj_set_height(btn, 44);
            lv_obj_add_event_cb(btn, choose_ssid, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        }
        if (g_ui.wifi_ssid[0]) {
            char shown[48];
            snprintf(shown, sizeof(shown), "Password for %.32s", g_ui.wifi_ssid);
            field_btn(body, shown, g_ui.wifi_pass[0] ? "********" : "", FIELD_WIFI_PASS);
        }
        if (g_ui.form_error[0]) label(body, g_ui.form_error, &lv_font_montserrat_14, COL_BAD);
        lv_obj_t *actions = action_row(body);
        lv_obj_t *rescan = button(actions, "Rescan", COL_CARD, COL_TEXT);
        lv_obj_set_size(rescan, 120, 44);
        lv_obj_add_event_cb(rescan, rescan_wifi, LV_EVENT_CLICKED, NULL);
        lv_obj_t *skip = button(actions, "Skip for now", COL_CARD, COL_TEXT);
        lv_obj_set_size(skip, 150, 44);
        lv_obj_add_event_cb(skip, skip_wifi, LV_EVENT_CLICKED, NULL);
        lv_obj_t *join = button(actions, "Join network", COL_ACCENT, COL_DARK_TEXT);
        lv_obj_set_size(join, 160, 44);
        lv_obj_add_event_cb(join, join_wifi, LV_EVENT_CLICKED, NULL);
    } else if (g_ui.setup == SETUP_MQTT) {
        lv_obj_t *grid = lv_obj_create(body);
        style_screen(grid);
        lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
        lv_obj_set_width(grid, LV_PCT(100));
        lv_obj_set_height(grid, 160);
        lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
        /* v1.2.13: START + no grow so field_btn() 64 px rows are
         * not stretched to the 160 px grid height. */
        lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_flex_grow(grid, 0);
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
        if (g_ui.form_error[0]) label(body, g_ui.form_error, &lv_font_montserrat_14, COL_BAD);
        lv_obj_t *actions = action_row(body);
        lv_obj_t *back = button(actions, "Back", COL_CARD, COL_TEXT);
        lv_obj_set_size(back, 120, 44);
        lv_obj_add_event_cb(back, go_back, LV_EVENT_CLICKED, NULL);
        lv_obj_t *save = button(actions, "Save broker", COL_ACCENT, COL_DARK_TEXT);
        lv_obj_set_size(save, 160, 44);
        lv_obj_add_event_cb(save, save_broker, LV_EVENT_CLICKED, NULL);
    } else if (g_ui.setup == SETUP_DEVICES) {
        setup_state.list = lv_obj_create(body);
        lv_obj_set_width(setup_state.list, LV_PCT(100));
        lv_obj_set_flex_grow(setup_state.list, 1);
        lv_obj_set_style_bg_opa(setup_state.list, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(setup_state.list, 0, 0);
        lv_obj_set_flex_flow(setup_state.list, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(setup_state.list, 6, 0);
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
            lv_obj_t *btn = button(setup_state.list, line, COL_CARD, COL_TEXT);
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
        lv_obj_t *actions = action_row(body);
        lv_obj_t *back = button(actions, "Back", COL_CARD, COL_TEXT);
        lv_obj_set_size(back, 120, 44);
        lv_obj_add_event_cb(back, go_back, LV_EVENT_CLICKED, NULL);
        lv_obj_t *done = button(actions, "Done", COL_ACCENT, COL_DARK_TEXT);
        lv_obj_set_size(done, 140, 44);
        lv_obj_add_event_cb(done, go_home, LV_EVENT_CLICKED, NULL);
    } else if (g_ui.setup == SETUP_SYSLOG) {
        lv_obj_t *grid = lv_obj_create(body);
        style_screen(grid);
        lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
        lv_obj_set_width(grid, LV_PCT(100));
        lv_obj_set_height(grid, 160);
        lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
        /* v1.2.13: START + no grow so field_btn() 64 px rows are
         * not stretched to the 160 px grid height. */
        lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_flex_grow(grid, 0);
        lv_obj_set_style_pad_column(grid, 12, 0);
        char port[8];
        snprintf(port, sizeof(port), "%d", cfg->syslog_port);
        field_btn(grid, "Syslog host", cfg->syslog_host, FIELD_SYSLOG_HOST);
        field_btn(grid, "Port", port, FIELD_SYSLOG_PORT);
        field_btn(grid, "Tag", cfg->syslog_tag, FIELD_SYSLOG_TAG);
        lv_obj_t *en = button(body, cfg->syslog_enabled ? "Syslog: On" : "Syslog: Off", COL_CARD, COL_TEXT);
        lv_obj_set_width(en, LV_PCT(100));
        lv_obj_set_height(en, 44);
        lv_obj_add_event_cb(en, toggle_syslog_enabled, LV_EVENT_CLICKED, NULL);
        /* v1.2.13: 2-column level selector, 36 px buttons (2 rows × 36 + 6
         * pad_row = 78 px). Total: 160 + 8 + 44 + 8 + 78 + 8 + ACTION_H
         * (52) + 2×10 pad_all = 376 <= BODY_H (428). START + no grow
         * keeps the 36 px buttons at 78 px total instead of stretching. */
        lv_obj_t *level_grid = lv_obj_create(body);
        style_screen(level_grid);
        lv_obj_set_style_bg_opa(level_grid, LV_OPA_TRANSP, 0);
        lv_obj_set_width(level_grid, LV_PCT(100));
        lv_obj_set_height(level_grid, 78);
        lv_obj_set_flex_flow(level_grid, LV_FLEX_FLOW_ROW_WRAP);
        lv_obj_set_flex_align(level_grid, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_flex_grow(level_grid, 0);
        lv_obj_set_style_pad_column(level_grid, 6, 0);
        lv_obj_set_style_pad_row(level_grid, 6, 0);
        const char *level_names[] = {"Debug", "Info", "Warn", "Error"};
        for (int k = 0; k < 4; k++) {
            char line[48];
            snprintf(line, sizeof(line), "Level: %s%s", level_names[k], cfg->syslog_level == k ? " (current)" : "");
            lv_obj_t *btn = button(level_grid, line, cfg->syslog_level == k ? COL_CARD2 : COL_CARD, COL_TEXT);
            lv_obj_set_width(btn, LV_PCT(49));
            lv_obj_set_height(btn, 36);
            lv_obj_set_flex_grow(btn, 0);
            lv_obj_add_event_cb(btn, set_syslog_level, LV_EVENT_CLICKED, (void *)(intptr_t)k);
        }
        if (g_ui.form_error[0]) label(body, g_ui.form_error, &lv_font_montserrat_14, COL_BAD);
        lv_obj_t *actions = action_row(body);
        lv_obj_t *back = button(actions, "Back", COL_CARD, COL_TEXT);
        lv_obj_set_size(back, 120, 44);
        lv_obj_add_event_cb(back, setup_nav, LV_EVENT_CLICKED, (void *)(intptr_t)SETUP_MAIN);
        lv_obj_t *save = button(actions, "Save syslog", COL_ACCENT, COL_DARK_TEXT);
        lv_obj_set_size(save, 160, 44);
        lv_obj_add_event_cb(save, save_syslog, LV_EVENT_CLICKED, NULL);
    } else if (g_ui.setup == SETUP_HOME_COUNT) {
        label(body, "Devices per page", &lv_font_montserrat_16, COL_TEXT);
        label(body, "If more devices are configured than this, swipe left/right on the home screen to page through them.", &lv_font_montserrat_14, COL_MUTED);
        int counts[] = {1, 2, 4};
        for (int k = 0; k < 3; k++) {
            char line[64];
            snprintf(line, sizeof(line), "%s %s", home_count_label(counts[k]),
                     counts[k] == settings_home_count() ? "(current)" : "");
            lv_obj_t *btn = button(body, line, counts[k] == settings_home_count() ? COL_CARD2 : COL_CARD, COL_TEXT);
            lv_obj_set_width(btn, LV_PCT(100));
            lv_obj_set_height(btn, 44);
            lv_obj_add_event_cb(btn, set_home_count, LV_EVENT_CLICKED, (void *)(intptr_t)counts[k]);
        }
        lv_obj_t *actions = action_row(body);
        lv_obj_t *back = button(actions, "Back", COL_CARD, COL_TEXT);
        lv_obj_set_size(back, 120, 44);
        lv_obj_add_event_cb(back, setup_nav, LV_EVENT_CLICKED, (void *)(intptr_t)SETUP_MAIN);
    } else {
        /* v1.2.13: explicit height 204 px = 3 rows of field_btn() (64 px,
         * 2 per row, 5 fields) + 2×6 pad_row. No flex_grow(1) and START
         * flex_align: the 64 px field rows are not stretched to the
         * container height. Total: 204 + 8 + 44 (toggle) + 8 + ACTION_H
         * (52) + 2×10 pad_all = 336 <= BODY_H (428), so all 5 fields, the
         * toggle and the action row fit. */
        lv_obj_t *grid = lv_obj_create(body);
        style_screen(grid);
        lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
        lv_obj_set_width(grid, LV_PCT(100));
        lv_obj_set_height(grid, 204);
        lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
        lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_flex_grow(grid, 0);
        lv_obj_set_style_pad_column(grid, 12, 0);
        lv_obj_set_style_pad_row(grid, 6, 0);
        field_btn(grid, "Name", g_ui.draft.name, FIELD_NAME);
        field_btn(grid, "Growatt prefix", g_ui.draft.growatt, FIELD_GROWATT);
        field_btn(grid, "JK-BMS prefix", g_ui.draft.jk[0] ? g_ui.draft.jk : "Optional", FIELD_JK);
        field_btn(grid, "Command PIN", g_ui.draft.pin[0] ? "********" : "Leave blank to keep saved", FIELD_PIN);
        field_btn(grid, "IP address", g_ui.draft.ip[0] ? g_ui.draft.ip : "Not set", FIELD_DEVICE_IP);
        lv_obj_t *en = button(body, g_ui.draft.enabled ? "Show on overview: On" : "Show on overview: Off", COL_CARD, COL_TEXT);
        lv_obj_set_width(en, LV_PCT(100));
        lv_obj_set_height(en, 44);
        lv_obj_add_event_cb(en, toggle_enable, LV_EVENT_CLICKED, NULL);
        if (g_ui.form_error[0]) label(body, g_ui.form_error, &lv_font_montserrat_14, COL_BAD);
        lv_obj_t *actions = action_row(body);
        lv_obj_t *cancel = button(actions, "Cancel", COL_CARD, COL_TEXT);
        lv_obj_set_size(cancel, 120, 44);
        lv_obj_add_event_cb(cancel, setup_nav, LV_EVENT_CLICKED, (void *)(intptr_t)SETUP_DEVICES);
        lv_obj_t *del = button(actions, g_ui.hold_delete ? "Tap again to delete" : "Delete", COL_BAD, COL_TEXT);
        lv_obj_set_size(del, 200, 44);
        lv_obj_add_event_cb(del, delete_device, LV_EVENT_CLICKED, NULL);
        lv_obj_t *save = button(actions, "Save device", COL_ACCENT, COL_DARK_TEXT);
        lv_obj_set_size(save, 150, 44);
        lv_obj_add_event_cb(save, save_device, LV_EVENT_CLICKED, NULL);
    }
}
