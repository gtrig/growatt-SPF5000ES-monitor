#include "ui.h"

#include "model.h"
#include "mqtt_mon.h"
#include "settings.h"
#include "wifi_app.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "esp_lv_adapter.h"
#include "esp_timer.h"
#include "lvgl.h"

#define COL_BG 0x0b0f14
#define COL_BG2 0x121a22
#define COL_CARD 0x161e28
#define COL_CARD2 0x1c2634
#define COL_BORDER 0x33404e
#define COL_TEXT 0xe6eef2
#define COL_MUTED 0x93a5b1
#define COL_ACCENT 0xffcc00
#define COL_OK 0x4caf50
#define COL_BAD 0xf44336
#define COL_WARN 0xff9800
#define COL_PV 0xffb74d
#define COL_BATT 0x00d2aa
/* Darker, saturated fill for the home battery icon (light teal washed out
 * under glare against the near-white outline). */
#define COL_BATT_FILL 0x00a884
#define COL_GRID 0x2196f3

typedef enum {
    SCR_WELCOME,
    SCR_HOME,
    SCR_DEVICE,
    SCR_SETUP,
    SCR_ENTRY
} screen_id_t;

typedef enum {
    SETUP_WIFI,
    SETUP_MQTT,
    SETUP_DEVICES,
    SETUP_EDIT
} setup_id_t;

typedef enum {
    TAB_OVERVIEW,
    TAB_INVERTER,
    TAB_BATTERY,
    TAB_CONTROLS
} tab_id_t;

typedef enum {
    FIELD_WIFI_PASS,
    FIELD_MQTT_HOST,
    FIELD_MQTT_PORT,
    FIELD_MQTT_USER,
    FIELD_MQTT_PASS,
    FIELD_NAME,
    FIELD_GROWATT,
    FIELD_JK,
    FIELD_PIN
} field_id_t;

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
    CMD_CHG_ON,
    CMD_CHG_OFF,
    CMD_DIS_ON,
    CMD_DIS_OFF,
    CMD_EMG_ON,
    CMD_EMG_OFF
} cmd_id_t;

static lv_obj_t *s_root;
static screen_id_t s_screen;
static setup_id_t s_setup;
static tab_id_t s_tab;
static field_id_t s_field;
static int s_selected;
static int s_edit_slot;
static bool s_first_boot;
static bool s_hold_delete;
static char s_form_error[96];
static char s_wifi_ssid[33];
static char s_wifi_pass[65];
static display_device_cfg_t s_draft;
static cmd_id_t s_pending_cmd;
static bool s_dialog;
static char s_toast[64];
static uint32_t s_toast_until;

static lv_obj_t *s_wifi_pill;
static lv_obj_t *s_mqtt_pill;
static lv_obj_t *s_clock;
static lv_obj_t *s_home_cards[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_name[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_badge[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_pv[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_load[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_soc[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_batt_icon[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_batt_fill[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_batt_nub[DISPLAY_MAX_DEVICES];
static int s_home_batt_fill_max[DISPLAY_MAX_DEVICES];
static int s_last_soc[DISPLAY_MAX_DEVICES];
static bool s_last_soc_valid[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_note[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_pv_sub[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_load_sub[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_soc_sub[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_info[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_more[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_today[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_load_today[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_batt_pwr[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_flow[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_avg_cell[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_delta[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_home_minmax[DISPLAY_MAX_DEVICES];
static lv_obj_t *s_dev_title;
static lv_obj_t *s_dev_badge;
static lv_obj_t *s_body;
static lv_obj_t *s_banner;
static lv_obj_t *s_story;
static lv_obj_t *s_flow;
static lv_obj_t *s_node[5];
static lv_obj_t *s_orb[5];
static lv_obj_t *s_watts[5];
static lv_obj_t *s_nsub[5];
static lv_obj_t *s_hub_status;
static lv_obj_t *s_bypass;
static lv_obj_t *s_soc_arc;
static lv_obj_t *s_line[5];
static lv_point_precise_t s_pts[5][2];
static lv_obj_t *s_dot[5];
static lv_obj_t *s_icon[5];
static float s_dot_t[5];
static bool s_flow_geom;
static int s_flow_cx[5];
static int s_flow_cy[5];
static uint32_t s_icon_color[5];
static uint32_t s_orb_color[5];
static uint32_t s_banner_color;
static uint32_t s_line_color[5];
static int s_line_width[5];

static const lv_point_precise_t s_sun_ray[8][2] = {
    {{12, 1}, {12, 4}}, {{12, 20}, {12, 23}}, {{1, 12}, {4, 12}}, {{20, 12}, {23, 12}},
    {{4, 4}, {6, 6}}, {{18, 18}, {20, 20}}, {{4, 20}, {6, 18}}, {{18, 6}, {20, 4}},
};
static const lv_point_precise_t s_grid_mast[] = {{12, 2}, {12, 22}};
static const lv_point_precise_t s_grid_base[] = {{7, 22}, {17, 22}};
static const lv_point_precise_t s_grid_arm1[] = {{7, 8}, {12, 5}, {17, 8}};
static const lv_point_precise_t s_grid_arm2[] = {{5, 13}, {12, 10}, {19, 13}};
static const lv_point_precise_t s_grid_arm3[] = {{4, 18}, {12, 15}, {20, 18}};
static const lv_point_precise_t s_inv_wave[] = {{5, 12}, {8, 12}, {10, 7}, {13, 17}, {15, 12}, {19, 12}};
static const lv_point_precise_t s_load_house[] = {{3, 11}, {12, 3}, {21, 11}, {21, 21}, {3, 21}, {3, 11}};
static const lv_point_precise_t s_load_door[] = {{10, 21}, {10, 14}, {14, 14}, {14, 21}};
static const lv_point_precise_t s_batt_term[] = {{19, 10}, {21, 10}, {21, 14}, {19, 14}};
static const lv_point_precise_t s_batt_bar[] = {{7, 12}, {13, 12}};
static lv_obj_t *s_inv_out;
static lv_obj_t *s_inv_load;
static lv_obj_t *s_inv_prio;
static lv_obj_t *s_inv_chg;
static lv_obj_t *s_inv_energy;
static lv_obj_t *s_inv_temp;
static lv_obj_t *s_inv_heat;
static lv_obj_t *s_inv_mqtt;
static lv_obj_t *s_inv_err;
static lv_obj_t *s_prio_btn[4];
static lv_obj_t *s_bms_btn[3];
static lv_obj_t *s_bat_soc;
static lv_obj_t *s_bat_pack;
static lv_obj_t *s_bat_sub;
static lv_obj_t *s_bat_cells;
static lv_obj_t *s_bat_delta;
static lv_obj_t *s_bat_cell_sub;
static lv_obj_t *s_bat_mos;
static lv_obj_t *s_bat_age;
static lv_obj_t *s_bat_flags;
static lv_obj_t *s_bat_minmax;
static lv_obj_t *s_bat_err;
static lv_obj_t *s_cell[16];
static lv_obj_t *s_ctrl_dev;
static lv_obj_t *s_ctrl_last;
static lv_obj_t *s_ctrl_pin;
static lv_obj_t *s_dialog_box;
static lv_obj_t *s_toast_lbl;
static lv_obj_t *s_setup_list;
static lv_obj_t *s_kb_ta;
static int s_last_scan = -1;
static bool s_last_scanning;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void style_screen(lv_obj_t *obj)
{
    lv_obj_set_style_bg_color(obj, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(COL_TEXT), 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
}

static lv_obj_t *label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *lbl = lv_label_create(parent);
    lv_label_set_text(lbl, text);
    lv_obj_set_style_text_font(lbl, font, 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(color), 0);
    return lbl;
}

static lv_obj_t *button(lv_obj_t *parent, const char *text, uint32_t bg, uint32_t fg)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_style_bg_color(btn, lv_color_hex(bg), 0);
    lv_obj_set_style_radius(btn, 10, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_set_style_border_width(btn, 0, 0);
    lv_obj_t *lbl = label(btn, text, &lv_font_montserrat_16, fg);
    lv_obj_center(lbl);
    return btn;
}

static const char *state_label(device_view_state_t st)
{
    switch (st) {
        case DEV_VIEW_LIVE: return "LIVE";
        case DEV_VIEW_STALE: return "STALE";
        case DEV_VIEW_FAULT: return "FAULT";
        default: return "OFFLINE";
    }
}

static uint32_t state_color(device_view_state_t st)
{
    switch (st) {
        case DEV_VIEW_LIVE: return COL_OK;
        case DEV_VIEW_STALE: return COL_WARN;
        default: return COL_BAD;
    }
}

static bool jk_fresh(const device_live_t *d, uint32_t now)
{
    return d->jk_seen && (now - d->jk_ms) <= 15000;
}

static void fmt_watts(char *buf, size_t n, bool valid, float w)
{
    if (!valid) snprintf(buf, n, "-");
    else snprintf(buf, n, "%d", (int)lroundf(w));
}

static void show_screen(screen_id_t id);
static void refresh_clock(void);

static void go_home(lv_event_t *e)
{
    LV_UNUSED(e);
    s_first_boot = false;
    show_screen(settings_enabled_count() ? SCR_HOME : SCR_HOME);
}

static void go_setup(lv_event_t *e)
{
    LV_UNUSED(e);
    s_setup = SETUP_WIFI;
    s_form_error[0] = '\0';
    wifi_app_scan_start();
    show_screen(SCR_SETUP);
}

static void go_devices(lv_event_t *e)
{
    LV_UNUSED(e);
    s_setup = SETUP_DEVICES;
    show_screen(SCR_SETUP);
}

static void go_back(lv_event_t *e)
{
    LV_UNUSED(e);
    if (s_screen == SCR_ENTRY) {
        show_screen(SCR_SETUP);
        return;
    }
    if (s_first_boot && s_screen == SCR_SETUP && s_setup == SETUP_WIFI) {
        show_screen(SCR_WELCOME);
        return;
    }
    if (s_setup == SETUP_EDIT) {
        s_setup = SETUP_DEVICES;
        show_screen(SCR_SETUP);
        return;
    }
    s_first_boot = false;
    show_screen(SCR_HOME);
}

static lv_obj_t *make_header(lv_obj_t *parent, const char *title, bool home, bool device)
{
    lv_obj_t *hdr = lv_obj_create(parent);
    style_screen(hdr);
    lv_obj_set_size(hdr, 800, 52);
    lv_obj_set_style_bg_color(hdr, lv_color_hex(COL_BG2), 0);
    lv_obj_set_style_border_side(hdr, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(hdr, 1, 0);
    lv_obj_set_style_border_color(hdr, lv_color_hex(COL_BORDER), 0);
    lv_obj_set_flex_flow(hdr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hdr, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(hdr, 10, 0);
    lv_obj_set_style_pad_column(hdr, 8, 0);

    if (!home) {
        lv_obj_t *back = button(hdr, LV_SYMBOL_LEFT, COL_CARD, COL_TEXT);
        lv_obj_set_size(back, 48, 44);
        lv_obj_add_event_cb(back, device ? go_home : go_back, LV_EVENT_CLICKED, NULL);
    } else {
        label(hdr, "ESPGrowatt", &lv_font_montserrat_16, COL_ACCENT);
    }
    lv_obj_t *ttl = label(hdr, title, &lv_font_montserrat_20, COL_TEXT);
    lv_obj_set_style_max_width(ttl, 220, 0);
    lv_label_set_long_mode(ttl, LV_LABEL_LONG_DOT);
    if (device) s_dev_title = ttl;

    s_clock = label(hdr, "-- --- ----  --:--:--", &lv_font_montserrat_16, COL_TEXT);
    lv_obj_add_flag(s_clock, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_align(s_clock, LV_ALIGN_CENTER, 0, 0);
    refresh_clock();

    lv_obj_t *spacer = lv_obj_create(hdr);
    style_screen(spacer);
    lv_obj_set_style_bg_opa(spacer, LV_OPA_TRANSP, 0);
    lv_obj_set_height(spacer, 1);
    lv_obj_set_flex_grow(spacer, 1);
    lv_obj_remove_flag(spacer, LV_OBJ_FLAG_CLICKABLE);

    if (home) {
        s_wifi_pill = label(hdr, "Wi-Fi", &lv_font_montserrat_12, COL_MUTED);
        s_mqtt_pill = label(hdr, "MQTT", &lv_font_montserrat_12, COL_MUTED);
    }
    if (device) {
        s_dev_badge = label(hdr, "OFFLINE", &lv_font_montserrat_12, COL_BAD);
    }
    if (home || device) {
        lv_obj_t *set = button(hdr, LV_SYMBOL_SETTINGS, COL_CARD, COL_TEXT);
        lv_obj_set_size(set, 48, 44);
        lv_obj_add_event_cb(set, go_setup, LV_EVENT_CLICKED, NULL);
    }
    return hdr;
}

static void open_device(lv_event_t *e)
{
    s_selected = (int)(intptr_t)lv_event_get_user_data(e);
    s_tab = TAB_OVERVIEW;
    s_dialog = false;
    show_screen(SCR_DEVICE);
}

static void build_welcome(void)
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

static int home_device_count(const display_settings_t *cfg)
{
    int shown = 0;
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        if (cfg->devices[i].enabled && cfg->devices[i].growatt[0]) shown++;
    }
    return shown;
}

static lv_obj_t *home_card(lv_obj_t *parent, int index, int pad)
{
    lv_obj_t *card = lv_button_create(parent);
    lv_obj_set_style_bg_color(card, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(COL_BORDER), 0);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_shadow_width(card, 0, 0);
    lv_obj_set_style_pad_all(card, pad, 0);
    lv_obj_set_style_pad_row(card, 8, 0);
    lv_obj_add_event_cb(card, open_device, LV_EVENT_CLICKED, (void *)(intptr_t)index);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    s_home_cards[index] = card;
    return card;
}

static void home_title(lv_obj_t *card, int index, const char *name, const lv_font_t *font)
{
    lv_obj_t *top = lv_obj_create(card);
    style_screen(top);
    lv_obj_set_style_bg_opa(top, LV_OPA_TRANSP, 0);
    lv_obj_set_width(top, LV_PCT(100));
    lv_obj_set_height(top, 32);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    s_home_name[index] = label(top, name, font, COL_TEXT);
    s_home_badge[index] = label(top, "OFFLINE", &lv_font_montserrat_12, COL_BAD);
}

static void home_metrics(lv_obj_t *card, int index, const lv_font_t *value_font, bool with_sub, int height)
{
    lv_obj_t *metrics = lv_obj_create(card);
    style_screen(metrics);
    lv_obj_set_style_bg_opa(metrics, LV_OPA_TRANSP, 0);
    lv_obj_set_width(metrics, LV_PCT(100));
    lv_obj_set_height(metrics, height);
    lv_obj_set_flex_flow(metrics, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(metrics, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_column(metrics, 8, 0);
    lv_obj_add_flag(metrics, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    const char *caps[] = {"SOLAR", "LOAD", "BATTERY"};
    uint32_t colors[] = {COL_PV, COL_TEXT, COL_BATT};
    lv_obj_t **vals[] = {&s_home_pv[index], &s_home_load[index], &s_home_soc[index]};
    lv_obj_t **subs[] = {&s_home_pv_sub[index], &s_home_load_sub[index], &s_home_soc_sub[index]};
    for (int m = 0; m < 3; m++) {
        lv_obj_t *col = lv_obj_create(metrics);
        style_screen(col);
        lv_obj_set_style_bg_opa(col, LV_OPA_TRANSP, 0);
        lv_obj_set_flex_grow(col, 1);
        lv_obj_set_height(col, LV_PCT(100));
        lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
        lv_obj_add_flag(col, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        label(col, caps[m], &lv_font_montserrat_12, COL_MUTED);
        if (m == 2) {
            /* Battery icon: outline with terminal nub, fill bar showing SOC,
             * and the SOC % text centered inside the icon. Responsive to
             * layout: single 120px, dual 115px (the dual column is 115px
             * wide), quad 104px. The nub protrudes past the right edge of
             * the outline as a terminal, not inside it. */
            int icon_w = height >= 108 ? 120 : height >= 100 ? 115 : 104;
            int icon_h = height >= 100 ? 38 : 34;
            int fill_h = icon_h - 8;
            int fill_max = icon_w - 6;
            s_home_batt_fill_max[index] = fill_max;
            lv_obj_t *icon = lv_obj_create(col);
            style_screen(icon);
            lv_obj_set_style_bg_opa(icon, LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_width(icon, 3, 0);
            lv_obj_set_style_border_color(icon, lv_color_hex(COL_TEXT), 0);
            lv_obj_set_style_radius(icon, 4, 0);
            lv_obj_set_width(icon, icon_w);
            lv_obj_set_height(icon, icon_h);
            lv_obj_set_style_pad_all(icon, 0, 0);
            lv_obj_remove_flag(icon, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_add_flag(icon, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
            s_home_batt_icon[index] = icon;
            lv_obj_t *fill = lv_obj_create(icon);
            style_screen(fill);
            lv_obj_set_style_bg_color(fill, lv_color_hex(COL_BATT_FILL), 0);
            lv_obj_set_style_bg_opa(fill, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(fill, 0, 0);
            lv_obj_set_style_radius(fill, 2, 0);
            lv_obj_set_style_pad_all(fill, 0, 0);
            lv_obj_set_width(fill, 0);
            lv_obj_set_height(fill, fill_h);
            lv_obj_align(fill, LV_ALIGN_LEFT_MID, 3, 0);
            lv_obj_remove_flag(fill, LV_OBJ_FLAG_SCROLLABLE);
            s_home_batt_fill[index] = fill;
            int nub_h = 18;
            lv_obj_t *nub = lv_obj_create(icon);
            style_screen(nub);
            lv_obj_set_style_bg_color(nub, lv_color_hex(COL_BATT_FILL), 0);
            lv_obj_set_style_bg_opa(nub, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(nub, 0, 0);
            lv_obj_set_style_radius(nub, 1, 0);
            lv_obj_set_style_pad_all(nub, 0, 0);
            lv_obj_set_width(nub, 6);
            lv_obj_set_height(nub, nub_h);
            lv_obj_set_pos(nub, icon_w, (icon_h - nub_h) / 2);
            lv_obj_remove_flag(nub, LV_OBJ_FLAG_SCROLLABLE);
            s_home_batt_nub[index] = nub;
            /* Text colour is set per refresh: dark only when the fill covers
             * the glyphs, light otherwise. Vertical centring: LVGL draws
             * text at the top of the label object, so a label set to the
             * full icon height appears offset up. Set the label height
             * to the font line height and centre the label in the icon
             * instead, so the glyphs are truly centred. */
            const lv_font_t *soc_font = height >= 100 ? &lv_font_montserrat_16 : &lv_font_montserrat_14;
            *vals[m] = label(icon, "-", soc_font, COL_TEXT);
            lv_obj_set_style_text_font(*vals[m], soc_font, 0);
            lv_obj_set_style_text_align(*vals[m], LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_width(*vals[m], icon_w);
            lv_obj_set_height(*vals[m], lv_font_get_line_height(soc_font));
            lv_obj_align(*vals[m], LV_ALIGN_CENTER, 0, 0);
            lv_obj_move_foreground(*vals[m]);
        } else {
            *vals[m] = label(col, "-", value_font, colors[m]);
        }
        if (with_sub) *subs[m] = label(col, "", &lv_font_montserrat_14, COL_MUTED);
    }
}

static void home_fill_card(lv_obj_t *card, int index, const char *name, int view)
{
    if (view == 1) {
        home_title(card, index, name, &lv_font_montserrat_28);
        home_metrics(card, index, &lv_font_montserrat_28, true, 108);
        s_home_info[index] = label(card, "", &lv_font_montserrat_16, COL_TEXT);
        lv_obj_set_width(s_home_info[index], LV_PCT(100));
        lv_label_set_long_mode(s_home_info[index], LV_LABEL_LONG_WRAP);
        s_home_more[index] = label(card, "", &lv_font_montserrat_16, COL_MUTED);
        lv_obj_set_width(s_home_more[index], LV_PCT(100));
        lv_label_set_long_mode(s_home_more[index], LV_LABEL_LONG_WRAP);
        lv_obj_t *spacer = lv_obj_create(card);
        style_screen(spacer);
        lv_obj_set_style_bg_opa(spacer, LV_OPA_TRANSP, 0);
        lv_obj_set_width(spacer, LV_PCT(100));
        lv_obj_set_flex_grow(spacer, 1);
        s_home_note[index] = label(card, "No MQTT data", &lv_font_montserrat_20, COL_BAD);
        lv_obj_set_width(s_home_note[index], LV_PCT(100));
        return;
    }
    if (view == 2) {
        home_title(card, index, name, &lv_font_montserrat_24);
        home_metrics(card, index, &lv_font_montserrat_28, true, 100);
        lv_obj_t *extra = lv_obj_create(card);
        style_screen(extra);
        lv_obj_set_style_bg_opa(extra, LV_OPA_TRANSP, 0);
        lv_obj_set_width(extra, LV_PCT(100));
        lv_obj_set_height(extra, 52);
        lv_obj_set_flex_flow(extra, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(extra, 8, 0);
        lv_obj_t *solar = lv_obj_create(extra);
        style_screen(solar);
        lv_obj_set_style_bg_opa(solar, LV_OPA_TRANSP, 0);
        lv_obj_set_flex_grow(solar, 1);
        lv_obj_set_height(solar, LV_PCT(100));
        lv_obj_set_flex_flow(solar, LV_FLEX_FLOW_COLUMN);
        label(solar, "SOLAR TODAY", &lv_font_montserrat_12, COL_MUTED);
        s_home_today[index] = label(solar, "-", &lv_font_montserrat_20, COL_PV);
        /* Middle column: load consumption today (kWh). This is the inverter's
         * Op discharge energy today (registers 85-86), not the battery + grid
         * discharge sum, and distinct from SOLAR TODAY (Epv1_today_H, solar
         * generation). The lifetime solar total (Epv1_Total_H) was static
         * context, so it was replaced with this daily consumption value. */
        lv_obj_t *load_col = lv_obj_create(extra);
        style_screen(load_col);
        lv_obj_set_style_bg_opa(load_col, LV_OPA_TRANSP, 0);
        lv_obj_set_flex_grow(load_col, 1);
        lv_obj_set_height(load_col, LV_PCT(100));
        lv_obj_set_flex_flow(load_col, LV_FLEX_FLOW_COLUMN);
        label(load_col, "LOAD TODAY", &lv_font_montserrat_12, COL_MUTED);
        s_home_load_today[index] = label(load_col, "-", &lv_font_montserrat_20, COL_TEXT);
        lv_obj_t *batt = lv_obj_create(extra);
        style_screen(batt);
        lv_obj_set_style_bg_opa(batt, LV_OPA_TRANSP, 0);
        lv_obj_set_flex_grow(batt, 1);
        lv_obj_set_height(batt, LV_PCT(100));
        lv_obj_set_flex_flow(batt, LV_FLEX_FLOW_COLUMN);
        label(batt, "BATTERY", &lv_font_montserrat_12, COL_MUTED);
        s_home_batt_pwr[index] = label(batt, "-", &lv_font_montserrat_20, COL_BATT);
        s_home_flow[index] = label(card, "No inverter data", &lv_font_montserrat_16, COL_TEXT);
        lv_obj_set_width(s_home_flow[index], LV_PCT(100));
        lv_obj_set_height(s_home_flow[index], 56);
        lv_label_set_long_mode(s_home_flow[index], LV_LABEL_LONG_WRAP);
        /* Battery health strip replaces the thermal strip. DC-DC / BUCK /
         * MOSFET temps duplicate the detail screens and give no decision.
         * AVG CELL / CELL Δ / MIN / MAX are the only remaining dynamic,
         * non-duplicated battery-health readings on the home card. */
        lv_obj_t *health = lv_obj_create(card);
        style_screen(health);
        lv_obj_set_style_bg_opa(health, LV_OPA_TRANSP, 0);
        lv_obj_set_width(health, LV_PCT(100));
        lv_obj_set_height(health, 56);
        lv_obj_set_flex_flow(health, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(health, 8, 0);
        lv_obj_t *avg = lv_obj_create(health);
        style_screen(avg);
        lv_obj_set_style_bg_opa(avg, LV_OPA_TRANSP, 0);
        lv_obj_set_flex_grow(avg, 1);
        lv_obj_set_height(avg, LV_PCT(100));
        lv_obj_set_flex_flow(avg, LV_FLEX_FLOW_COLUMN);
        label(avg, "AVG CELL", &lv_font_montserrat_12, COL_MUTED);
        s_home_avg_cell[index] = label(avg, "-", &lv_font_montserrat_20, COL_BATT);
        lv_obj_t *delta = lv_obj_create(health);
        style_screen(delta);
        lv_obj_set_style_bg_opa(delta, LV_OPA_TRANSP, 0);
        lv_obj_set_flex_grow(delta, 1);
        lv_obj_set_height(delta, LV_PCT(100));
        lv_obj_set_flex_flow(delta, LV_FLEX_FLOW_COLUMN);
        /* "Δ" is not in the Montserrat set (same as the · fix) — use plain ASCII. */
        label(delta, "CELL DIFF", &lv_font_montserrat_12, COL_MUTED);
        s_home_delta[index] = label(delta, "-", &lv_font_montserrat_20, COL_BATT);
        lv_obj_t *minmax = lv_obj_create(health);
        style_screen(minmax);
        lv_obj_set_style_bg_opa(minmax, LV_OPA_TRANSP, 0);
        lv_obj_set_flex_grow(minmax, 1);
        lv_obj_set_height(minmax, LV_PCT(100));
        lv_obj_set_flex_flow(minmax, LV_FLEX_FLOW_COLUMN);
        label(minmax, "MIN / MAX", &lv_font_montserrat_12, COL_MUTED);
        /* Smaller font so "3.345 / 3.345 V" fits the narrow column (was clipped). */
        s_home_minmax[index] = label(minmax, "-", &lv_font_montserrat_14, COL_BATT);
        s_home_info[index] = label(card, "", &lv_font_montserrat_14, COL_TEXT);
        lv_obj_set_width(s_home_info[index], LV_PCT(100));
        lv_label_set_long_mode(s_home_info[index], LV_LABEL_LONG_WRAP);
        s_home_more[index] = label(card, "", &lv_font_montserrat_14, COL_MUTED);
        lv_obj_set_width(s_home_more[index], LV_PCT(100));
        lv_label_set_long_mode(s_home_more[index], LV_LABEL_LONG_WRAP);
        lv_obj_t *spacer = lv_obj_create(card);
        style_screen(spacer);
        lv_obj_set_style_bg_opa(spacer, LV_OPA_TRANSP, 0);
        lv_obj_set_width(spacer, LV_PCT(100));
        lv_obj_set_flex_grow(spacer, 1);
        s_home_note[index] = label(card, "No MQTT data", &lv_font_montserrat_16, COL_BAD);
        lv_obj_set_width(s_home_note[index], LV_PCT(100));
        lv_label_set_long_mode(s_home_note[index], LV_LABEL_LONG_DOT);
        return;
    }
    home_title(card, index, name, &lv_font_montserrat_20);
    home_metrics(card, index, &lv_font_montserrat_24, false, 62);
    s_home_info[index] = label(card, "", &lv_font_montserrat_14, COL_TEXT);
    lv_obj_set_width(s_home_info[index], LV_PCT(100));
    lv_label_set_long_mode(s_home_info[index], LV_LABEL_LONG_DOT);
    lv_obj_t *spacer = lv_obj_create(card);
    style_screen(spacer);
    lv_obj_set_style_bg_opa(spacer, LV_OPA_TRANSP, 0);
    lv_obj_set_width(spacer, LV_PCT(100));
    lv_obj_set_flex_grow(spacer, 1);
    s_home_note[index] = label(card, "No MQTT data", &lv_font_montserrat_14, COL_BAD);
    lv_obj_set_width(s_home_note[index], LV_PCT(100));
    lv_label_set_long_mode(s_home_note[index], LV_LABEL_LONG_DOT);
}

static void build_home(void)
{
    make_header(s_root, "", true, false);
    lv_obj_t *body = lv_obj_create(s_root);
    style_screen(body);
    lv_obj_set_size(body, 800, 428);
    lv_obj_align(body, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_pad_all(body, 10, 0);

    display_settings_t *cfg = settings_get();
    int shown = home_device_count(cfg);
    if (!shown) {
        lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(body, 12, 0);
        label(body, "No devices yet", &lv_font_montserrat_28, COL_TEXT);
        lv_obj_t *p = label(body, "Add an inverter and its MQTT topic prefixes.", &lv_font_montserrat_16, COL_MUTED);
        lv_obj_set_style_text_align(p, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_t *btn = button(body, "Add a device", COL_ACCENT, 0x111111);
        lv_obj_set_size(btn, 220, 52);
        lv_obj_add_event_cb(btn, go_devices, LV_EVENT_CLICKED, NULL);
        return;
    }

    int view = shown == 1 ? 1 : shown == 2 ? 2 : 3;
    if (view == 1) {
        lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    } else {
        lv_obj_set_layout(body, LV_LAYOUT_GRID);
        static int32_t cols[] = {LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};
        static int32_t rows[] = {LV_GRID_FR(1), LV_GRID_FR(1), LV_GRID_TEMPLATE_LAST};
        lv_obj_set_grid_dsc_array(body, cols, rows);
        lv_obj_set_style_pad_row(body, 10, 0);
        lv_obj_set_style_pad_column(body, 10, 0);
    }

    int slot = 0;
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        if (!cfg->devices[i].enabled || !cfg->devices[i].growatt[0]) continue;
        lv_obj_t *card = home_card(body, i, view == 1 ? 16 : 12);
        if (view == 1) {
            lv_obj_set_size(card, LV_PCT(100), LV_PCT(100));
        } else if (view == 2) {
            lv_obj_set_grid_cell(card, LV_GRID_ALIGN_STRETCH, slot, 1, LV_GRID_ALIGN_STRETCH, 0, 2);
        } else if (shown == 3 && slot == 2) {
            lv_obj_set_grid_cell(card, LV_GRID_ALIGN_STRETCH, 0, 2, LV_GRID_ALIGN_STRETCH, 1, 1);
        } else {
            lv_obj_set_grid_cell(card, LV_GRID_ALIGN_STRETCH, slot % 2, 1, LV_GRID_ALIGN_STRETCH, slot / 2, 1);
        }
        home_fill_card(card, i, cfg->devices[i].name, view);
        slot++;
    }
}

/* Derive charging/discharging from the battery current sign (positive =
 * charging, negative = discharging), falling back to the MOSFET flags
 * when the current is near zero. The flags alone can conflict (e.g.
 * a -4.1 A reading while the charge MOSFET flag is ON) and report CHG
 * while the battery is actually discharging. */
static bool battery_is_charging(const device_live_t *d)
{
    if (fabsf(d->batt_a) > 0.2f) return d->batt_a > 0.0f;
    return d->charging;
}

static bool battery_is_discharging(const device_live_t *d)
{
    if (fabsf(d->batt_a) > 0.2f) return d->batt_a < 0.0f;
    return d->discharging;
}

typedef struct {
    bool pv, grid, batt_to_inv, inv_to_batt, load, bypass;
    const char *load_from;
    const char *batt;
    char story[128];
} flow_info_t;

static flow_info_t flows_for(int index, device_view_state_t st, const device_live_t *d, uint32_t now)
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
    f.pv = d->pv_w >= 15 && (code == 1 || code == 5 || code == 7 || code == 8 || code == 9 || code == 12);
    bool grid_charge = d->ac_chg >= 15 || code == 6 || code == 7 || code == 8 || code == 10;
    f.bypass = code >= 8 && code <= 11;
    bool grid_support = code == 1 && (d->ac_in >= 15 || d->grid_v > 50);
    f.grid = (grid_charge || f.bypass || grid_support) && d->grid_v > 50;
    f.load = d->load_w >= 15 || (f.bypass && d->out_v > 50);
    bool bms = settings_get()->devices[index].jk[0] && jk_fresh(d, now);
    if (bms) {
        bool chg = battery_is_charging(d);
        bool dis = battery_is_discharging(d);
        f.inv_to_batt = chg;
        f.batt_to_inv = dis && !chg;
        f.batt = chg ? "Charging" : dis ? "Discharging" : "Idle";
    } else {
        f.batt = settings_get()->devices[index].jk[0] ? "BMS stale" : "No BMS";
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

static void fit_label(lv_obj_t *lbl, int width)
{
    const lv_font_t *font = lv_obj_get_style_text_font(lbl, LV_PART_MAIN);
    lv_obj_set_width(lbl, width);
    lv_obj_set_height(lbl, lv_font_get_line_height(font));
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
}

static void set_text_if(lv_obj_t *lbl, const char *text)
{
    if (!lbl || !text) return;
    const char *cur = lv_label_get_text(lbl);
    if (cur && strcmp(cur, text) == 0) return;
    lv_label_set_text(lbl, text);
}

static void set_fmt_if(lv_obj_t *lbl, const char *fmt, ...)
{
    char buf[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    set_text_if(lbl, buf);
}

static void set_border_if(lv_obj_t *obj, uint32_t *cached, uint32_t color)
{
    if (!obj || *cached == color) return;
    lv_obj_set_style_border_color(obj, lv_color_hex(color), 0);
    *cached = color;
}

static lv_obj_t *icon_box(lv_obj_t *orb)
{
    lv_obj_t *box = lv_obj_create(orb);
    lv_obj_set_size(box, 24, 24);
    lv_obj_center(box);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(box, 0, 0);
    lv_obj_set_style_pad_all(box, 0, 0);
    lv_obj_set_style_radius(box, 0, 0);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(box, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    return box;
}

static void icon_stroke(lv_obj_t *box, const lv_point_precise_t *pts, uint32_t count)
{
    lv_obj_t *line = lv_line_create(box);
    lv_line_set_points(line, pts, count);
    lv_obj_set_pos(line, 0, 0);
    lv_obj_set_style_line_width(line, 2, 0);
    lv_obj_set_style_line_rounded(line, true, 0);
    lv_obj_set_style_line_color(line, lv_color_hex(COL_MUTED), 0);
    lv_obj_remove_flag(line, LV_OBJ_FLAG_CLICKABLE);
}

static lv_obj_t *icon_ring(lv_obj_t *box, int x, int y, int size)
{
    lv_obj_t *ring = lv_obj_create(box);
    lv_obj_set_pos(ring, x, y);
    lv_obj_set_size(ring, size, size);
    lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ring, 2, 0);
    lv_obj_set_style_border_color(ring, lv_color_hex(COL_MUTED), 0);
    lv_obj_set_style_pad_all(ring, 0, 0);
    lv_obj_remove_flag(ring, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(ring, LV_OBJ_FLAG_CLICKABLE);
    return ring;
}

static void add_flow_icon(int idx)
{
    lv_obj_t *box = icon_box(s_orb[idx]);
    s_icon[idx] = box;
    if (idx == 0) {
        icon_ring(box, 8, 8, 8);
        for (int i = 0; i < 8; i++) icon_stroke(box, s_sun_ray[i], 2);
    } else if (idx == 1) {
        icon_stroke(box, s_grid_mast, 2);
        icon_stroke(box, s_grid_base, 2);
        icon_stroke(box, s_grid_arm1, 3);
        icon_stroke(box, s_grid_arm2, 3);
        icon_stroke(box, s_grid_arm3, 3);
    } else if (idx == 2) {
        lv_obj_t *body = lv_obj_create(box);
        lv_obj_set_pos(body, 3, 5);
        lv_obj_set_size(body, 18, 14);
        lv_obj_set_style_radius(body, 2, 0);
        lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(body, 2, 0);
        lv_obj_set_style_border_color(body, lv_color_hex(COL_MUTED), 0);
        lv_obj_set_style_pad_all(body, 0, 0);
        lv_obj_remove_flag(body, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(body, LV_OBJ_FLAG_CLICKABLE);
        icon_stroke(box, s_inv_wave, 6);
    } else if (idx == 3) {
        icon_stroke(box, s_load_house, 6);
        icon_stroke(box, s_load_door, 4);
    } else {
        lv_obj_t *body = lv_obj_create(box);
        lv_obj_set_pos(body, 2, 7);
        lv_obj_set_size(body, 17, 10);
        lv_obj_set_style_radius(body, 2, 0);
        lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(body, 2, 0);
        lv_obj_set_style_border_color(body, lv_color_hex(COL_MUTED), 0);
        lv_obj_set_style_pad_all(body, 0, 0);
        lv_obj_remove_flag(body, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(body, LV_OBJ_FLAG_CLICKABLE);
        icon_stroke(box, s_batt_term, 4);
        icon_stroke(box, s_batt_bar, 2);
    }
}

static void tint_icon(int idx, uint32_t color)
{
    if (!s_icon[idx] || s_icon_color[idx] == color) return;
    uint32_t count = lv_obj_get_child_count(s_icon[idx]);
    for (uint32_t i = 0; i < count; i++) {
        lv_obj_t *child = lv_obj_get_child(s_icon[idx], i);
        lv_obj_set_style_line_color(child, lv_color_hex(color), 0);
        lv_obj_set_style_border_color(child, lv_color_hex(color), 0);
    }
    s_icon_color[idx] = color;
}

static lv_obj_t *make_node(lv_obj_t *parent, int idx, const char *name)
{
    int width = idx == 2 ? 196 : 148;
    int height = idx == 2 ? 118 : 108;
    lv_obj_t *node = lv_obj_create(parent);
    style_screen(node);
    lv_obj_set_style_bg_opa(node, LV_OPA_TRANSP, 0);
    lv_obj_set_size(node, width, height);
    lv_obj_set_flex_flow(node, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(node, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(node, 2, 0);
    lv_obj_remove_flag(node, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(node, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    s_orb[idx] = lv_obj_create(node);
    lv_obj_set_size(s_orb[idx], idx == 2 ? 52 : 42, idx == 2 ? 52 : 42);
    lv_obj_set_style_radius(s_orb[idx], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_orb[idx], lv_color_hex(COL_CARD2), 0);
    lv_obj_set_style_bg_opa(s_orb[idx], LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_orb[idx], 2, 0);
    lv_obj_set_style_border_color(s_orb[idx], lv_color_hex(COL_BORDER), 0);
    lv_obj_set_style_pad_all(s_orb[idx], 0, 0);
    lv_obj_remove_flag(s_orb[idx], LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_orb[idx], LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    add_flow_icon(idx);
    lv_obj_t *caption = label(node, name, &lv_font_montserrat_12, COL_MUTED);
    fit_label(caption, width - 4);
    s_watts[idx] = label(node, "-", &lv_font_montserrat_16, COL_TEXT);
    fit_label(s_watts[idx], width - 4);
    s_nsub[idx] = label(node, "", &lv_font_montserrat_12, COL_MUTED);
    fit_label(s_nsub[idx], width - 4);
    s_node[idx] = node;
    return node;
}

static void place_flow_nodes(void)
{
    if (!s_flow) return;
    lv_obj_update_layout(s_flow);
    int w = lv_obj_get_width(s_flow);
    int h = lv_obj_get_height(s_flow);
    lv_obj_align(s_node[0], LV_ALIGN_TOP_MID, 0, 2);
    lv_obj_align(s_node[1], LV_ALIGN_LEFT_MID, 8, 0);
    lv_obj_align(s_node[2], LV_ALIGN_CENTER, 0, 0);
    lv_obj_align(s_node[3], LV_ALIGN_RIGHT_MID, -8, 0);
    lv_obj_align(s_node[4], LV_ALIGN_BOTTOM_MID, 0, -2);
    LV_UNUSED(w);
    LV_UNUSED(h);
}

static void orb_center(lv_obj_t *orb, lv_obj_t *map, int *x, int *y)
{
    lv_area_t a, b;
    lv_obj_get_coords(orb, &a);
    lv_obj_get_coords(map, &b);
    int inset_x = lv_obj_get_style_border_width(map, LV_PART_MAIN) + lv_obj_get_style_pad_left(map, LV_PART_MAIN);
    int inset_y = lv_obj_get_style_border_width(map, LV_PART_MAIN) + lv_obj_get_style_pad_top(map, LV_PART_MAIN);
    *x = (a.x1 + a.x2) / 2 - b.x1 - inset_x;
    *y = (a.y1 + a.y2) / 2 - b.y1 - inset_y;
}

static void set_line(int i, int x1, int y1, int x2, int y2, bool active, uint32_t color)
{
    if (!s_line[i]) return;
    if (s_pts[i][0].x != x1 || s_pts[i][0].y != y1 || s_pts[i][1].x != x2 || s_pts[i][1].y != y2) {
        s_pts[i][0].x = x1;
        s_pts[i][0].y = y1;
        s_pts[i][1].x = x2;
        s_pts[i][1].y = y2;
        lv_line_set_points(s_line[i], s_pts[i], 2);
        lv_obj_set_pos(s_line[i], 0, 0);
    }
    uint32_t line_color = active ? color : 0x243140;
    int line_width = active ? 4 : 2;
    if (s_line_color[i] != line_color) {
        lv_obj_set_style_line_color(s_line[i], lv_color_hex(line_color), 0);
        s_line_color[i] = line_color;
    }
    if (s_line_width[i] != line_width) {
        lv_obj_set_style_line_width(s_line[i], line_width, 0);
        lv_obj_set_style_line_rounded(s_line[i], true, 0);
        s_line_width[i] = line_width;
    }
}

static int orb_stop_radius(int idx)
{
    return (idx == 2 ? 26 : 21) + 4;
}

static void set_flow_line(int line, int from, int to, bool active, uint32_t color)
{
    int x1 = s_flow_cx[from];
    int y1 = s_flow_cy[from];
    int x2 = s_flow_cx[to];
    int y2 = s_flow_cy[to];
    float dx = (float)(x2 - x1);
    float dy = (float)(y2 - y1);
    float len = sqrtf(dx * dx + dy * dy);
    if (len > 1.0f) {
        float ux = dx / len;
        float uy = dy / len;
        int r1 = orb_stop_radius(from);
        int r2 = orb_stop_radius(to);
        x1 = (int)lroundf(x1 + ux * r1);
        y1 = (int)lroundf(y1 + uy * r1);
        x2 = (int)lroundf(x2 - ux * r2);
        y2 = (int)lroundf(y2 - uy * r2);
    }
    set_line(line, x1, y1, x2, y2, active, color);
}

static void update_flow(void)
{
    if (!s_flow || s_screen != SCR_DEVICE || s_tab != TAB_OVERVIEW) return;
    uint32_t now = now_ms();
    model_lock();
    device_live_t snap = *model_device(s_selected);
    model_unlock();
    device_view_state_t st = model_view_state(s_selected, now);
    flow_info_t f = flows_for(s_selected, st, &snap, now);

    set_text_if(s_story, f.story);
    uint32_t banner = st == DEV_VIEW_LIVE ? COL_OK : st == DEV_VIEW_STALE ? COL_WARN : COL_BAD;
    set_border_if(s_banner, &s_banner_color, banner);

    char buf[48];
    bool live_metrics = snap.metrics_valid;
    fmt_watts(buf, sizeof(buf), live_metrics, snap.pv_w);
    set_fmt_if(s_watts[0], "%s W", buf);
    set_fmt_if(s_nsub[0], live_metrics ? "%.1f V" : "-", snap.pv_v);
    fmt_watts(buf, sizeof(buf), live_metrics, snap.ac_in);
    set_fmt_if(s_watts[1], "%s W", buf);
    set_fmt_if(s_nsub[1], live_metrics ? "%.1f V" : "-", snap.grid_v);
    set_text_if(s_hub_status, st == DEV_VIEW_OFFLINE ? "Waiting" : model_status_text(snap.status_code));
    set_fmt_if(s_nsub[2], live_metrics ? "Out %.1f V" : "Out -", snap.out_v);
    fmt_watts(buf, sizeof(buf), live_metrics, snap.load_w);
    set_fmt_if(s_watts[3], "%s W", buf);
    set_fmt_if(s_nsub[3], live_metrics ? "%.0f%%" : "-", snap.load_pct);
    bool bms = settings_get()->devices[s_selected].jk[0] && jk_fresh(&snap, now);
    if (bms) {
        set_fmt_if(s_watts[4], "%d%%", (int)lroundf(snap.soc));
        set_fmt_if(s_nsub[4], "%d W", (int)lroundf(fabsf(snap.batt_w)));
        lv_arc_set_value(s_soc_arc, (int)lroundf(snap.soc));
    } else {
        set_text_if(s_watts[4], "-");
        set_text_if(s_nsub[4], f.batt);
        lv_arc_set_value(s_soc_arc, 0);
    }
    if (s_bypass) {
        bool hide_bypass = !(f.bypass && st != DEV_VIEW_OFFLINE);
        if (hide_bypass != lv_obj_has_flag(s_bypass, LV_OBJ_FLAG_HIDDEN)) {
            if (hide_bypass) lv_obj_add_flag(s_bypass, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_remove_flag(s_bypass, LV_OBJ_FLAG_HIDDEN);
        }
    }

    uint32_t hub = st == DEV_VIEW_FAULT ? COL_BAD : st == DEV_VIEW_STALE ? COL_WARN : st == DEV_VIEW_OFFLINE ? COL_BORDER : COL_ACCENT;
    set_border_if(s_orb[2], &s_orb_color[2], hub);
    set_border_if(s_orb[0], &s_orb_color[0], f.pv ? COL_PV : COL_BORDER);
    set_border_if(s_orb[1], &s_orb_color[1], f.grid ? COL_GRID : COL_BORDER);
    set_border_if(s_orb[3], &s_orb_color[3], f.load ? COL_OK : COL_BORDER);
    set_border_if(s_orb[4], &s_orb_color[4], (f.batt_to_inv || f.inv_to_batt) ? COL_BATT : COL_BORDER);
    tint_icon(0, f.pv ? COL_PV : COL_MUTED);
    tint_icon(1, f.grid ? COL_GRID : COL_MUTED);
    tint_icon(2, hub);
    tint_icon(3, f.load ? COL_OK : COL_MUTED);
    tint_icon(4, (f.batt_to_inv || f.inv_to_batt) ? COL_BATT : COL_MUTED);

    /* Geometry is fixed by node size/alignment. Re-measuring orb centres
     * on every 400 ms refresh caused lines to jump whenever the banner
     * layout recalculated (~5 s, the main poll interval). Cache the
     * centres once at the first layout and never recompute them; lines
     * are redrawn only when the cached endpoints change via set_line().
     * Place only on the first layout, then cache the orb centres. */
    if (!s_flow_geom) {
        place_flow_nodes();
        if (s_soc_arc && s_orb[4]) lv_obj_align_to(s_soc_arc, s_orb[4], LV_ALIGN_CENTER, 0, 0);
        if (s_bypass && s_orb[2]) lv_obj_align_to(s_bypass, s_orb[2], LV_ALIGN_TOP_RIGHT, 16, -6);
        if (s_banner) lv_obj_align(s_banner, LV_ALIGN_BOTTOM_RIGHT, -6, -6);
        for (int i = 0; i < 5; i++) {
            orb_center(s_orb[i], s_flow, &s_flow_cx[i], &s_flow_cy[i]);
        }
        s_flow_geom = true;
    }
    bool moving = st == DEV_VIEW_LIVE;
    set_flow_line(0, 0, 2, f.pv, COL_PV);
    set_flow_line(1, 1, 2, f.grid, COL_GRID);
    if (f.inv_to_batt) set_flow_line(2, 2, 4, true, COL_BATT);
    else set_flow_line(2, 4, 2, f.batt_to_inv, COL_BATT);
    set_flow_line(3, 2, 3, f.load, f.bypass ? COL_GRID : COL_OK);
    set_line(4, 0, 0, 0, 0, false, COL_BORDER);
    if (s_line[4] && !lv_obj_has_flag(s_line[4], LV_OBJ_FLAG_HIDDEN)) lv_obj_add_flag(s_line[4], LV_OBJ_FLAG_HIDDEN);

    bool active[4] = {f.pv, f.grid, f.inv_to_batt || f.batt_to_inv, f.load};
    uint32_t colors[4] = {COL_PV, COL_GRID, COL_BATT, f.bypass ? COL_GRID : COL_OK};
    for (int i = 0; i < 4; i++) {
        if (!s_dot[i]) continue;
        bool show = active[i] && moving;
        bool hidden = lv_obj_has_flag(s_dot[i], LV_OBJ_FLAG_HIDDEN);
        if (show) {
            if (hidden) lv_obj_remove_flag(s_dot[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_style_bg_color(s_dot[i], lv_color_hex(colors[i]), 0);
        } else if (!hidden) {
            lv_obj_add_flag(s_dot[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void build_overview(void)
{
    s_flow = lv_obj_create(s_body);
    lv_obj_set_size(s_flow, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_flow, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_border_width(s_flow, 1, 0);
    lv_obj_set_style_border_color(s_flow, lv_color_hex(COL_BORDER), 0);
    lv_obj_set_style_radius(s_flow, 12, 0);
    lv_obj_set_style_pad_all(s_flow, 4, 0);
    lv_obj_remove_flag(s_flow, LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < 5; i++) {
        s_line[i] = lv_line_create(s_flow);
        lv_obj_set_style_pad_all(s_line[i], 0, 0);
        lv_obj_set_style_bg_opa(s_line[i], LV_OPA_TRANSP, 0);
        lv_obj_set_pos(s_line[i], 0, 0);
        lv_obj_remove_flag(s_line[i], LV_OBJ_FLAG_CLICKABLE);
    }
    make_node(s_flow, 0, "SOLAR");
    make_node(s_flow, 1, "GRID");
    make_node(s_flow, 2, "INVERTER");
    s_hub_status = s_watts[2];
    lv_obj_set_style_text_font(s_hub_status, &lv_font_montserrat_12, 0);
    make_node(s_flow, 3, "LOAD");
    make_node(s_flow, 4, "BATTERY");
    s_soc_arc = lv_arc_create(s_flow);
    lv_obj_set_size(s_soc_arc, 56, 56);
    lv_obj_set_style_pad_all(s_soc_arc, 0, 0);
    lv_obj_set_style_bg_opa(s_soc_arc, LV_OPA_TRANSP, 0);
    lv_arc_set_rotation(s_soc_arc, 270);
    lv_arc_set_bg_angles(s_soc_arc, 0, 360);
    lv_arc_set_range(s_soc_arc, 0, 100);
    lv_obj_remove_style(s_soc_arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(s_soc_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_color(s_soc_arc, lv_color_hex(0x2a3644), LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_soc_arc, lv_color_hex(COL_BATT), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(s_soc_arc, 4, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_soc_arc, 4, LV_PART_INDICATOR);
    s_bypass = label(s_flow, "BYPASS", &lv_font_montserrat_12, COL_GRID);
    lv_obj_add_flag(s_bypass, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < 4; i++) {
        s_dot[i] = lv_obj_create(s_flow);
        lv_obj_set_size(s_dot[i], 8, 8);
        lv_obj_set_style_radius(s_dot[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(s_dot[i], 0, 0);
        lv_obj_set_style_pad_all(s_dot[i], 0, 0);
        lv_obj_set_style_bg_opa(s_dot[i], LV_OPA_COVER, 0);
        lv_obj_remove_flag(s_dot[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(s_dot[i], LV_OBJ_FLAG_HIDDEN);
        s_dot_t[i] = 0;
    }
    s_banner = lv_obj_create(s_flow);
    lv_obj_set_width(s_banner, 220);
    lv_obj_set_height(s_banner, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(s_banner, lv_color_hex(COL_CARD2), 0);
    lv_obj_set_style_bg_opa(s_banner, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_banner, 1, 0);
    lv_obj_set_style_radius(s_banner, 10, 0);
    lv_obj_set_style_pad_ver(s_banner, 6, 0);
    lv_obj_set_style_pad_hor(s_banner, 8, 0);
    lv_obj_remove_flag(s_banner, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(s_banner, LV_OBJ_FLAG_CLICKABLE);
    s_story = label(s_banner, "", &lv_font_montserrat_14, COL_TEXT);
    lv_obj_set_width(s_story, LV_PCT(100));
    lv_label_set_long_mode(s_story, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s_story, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(s_banner, LV_ALIGN_BOTTOM_RIGHT, -6, -6);
    update_flow();
}

static lv_obj_t *kv_row(lv_obj_t *parent, const char *key, lv_obj_t **value)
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

static lv_obj_t *panel(lv_obj_t *parent, const char *title)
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

static void ask_cmd(lv_event_t *e);
static void ask_bms(lv_event_t *e);

static void build_inverter(void)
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

static void build_battery(void)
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
    bool fresh = jk_fresh(model_device(s_selected), now);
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

static bool cmd_uses_jk(cmd_id_t cmd)
{
    return cmd >= CMD_CHG_ON && cmd <= CMD_EMG_OFF;
}

static bool cmd_is_strong(cmd_id_t cmd)
{
    return cmd == CMD_ON || cmd == CMD_OFF || cmd == CMD_RESET || cmd == CMD_DIS_OFF || cmd == CMD_EMG_ON;
}

static const char *cmd_leaf(cmd_id_t cmd)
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

static const char *cmd_word(cmd_id_t cmd)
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

static const char *cmd_title(cmd_id_t cmd)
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

static void ask_cmd_id(cmd_id_t cmd)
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

static void ask_cmd(lv_event_t *e)
{
    ask_cmd_id((cmd_id_t)(intptr_t)lv_event_get_user_data(e));
}

static void ask_bms(lv_event_t *e)
{
    int which = (int)(intptr_t)lv_event_get_user_data(e);
    model_lock();
    device_live_t *live = model_device(s_selected);
    bool seen = which == 0 ? live->charge_sw_seen : which == 1 ? live->discharge_sw_seen : live->emergency_sw_seen;
    bool on = which == 0 ? live->charge_sw : which == 1 ? live->discharge_sw : live->emergency_sw;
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

static void dialog_cancel(lv_event_t *e)
{
    LV_UNUSED(e);
    s_dialog = false;
    show_screen(SCR_DEVICE);
}

static void dialog_ok(lv_event_t *e)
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

static void build_controls(void)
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

static void select_tab(lv_event_t *e)
{
    s_tab = (tab_id_t)(intptr_t)lv_event_get_user_data(e);
    s_dialog = false;
    show_screen(SCR_DEVICE);
}

static void build_device(void)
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

static const char *field_label(field_id_t field)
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
        default: return "Command PIN";
    }
}

static void open_field(lv_event_t *e)
{
    s_field = (field_id_t)(intptr_t)lv_event_get_user_data(e);
    show_screen(SCR_ENTRY);
}

static char *field_buf(field_id_t field, size_t *len)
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

static void entry_done(lv_event_t *e)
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

static void build_entry(void)
{
    make_header(s_root, field_label(s_field), false, false);
    label(s_root, field_label(s_field), &lv_font_montserrat_14, COL_MUTED);
    lv_obj_align(lv_obj_get_child(s_root, -1), LV_ALIGN_TOP_LEFT, 16, 62);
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

static void choose_ssid(lv_event_t *e)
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

static void join_wifi(lv_event_t *e)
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

static void setup_nav(lv_event_t *e)
{
    s_setup = (setup_id_t)(intptr_t)lv_event_get_user_data(e);
    s_form_error[0] = '\0';
    s_hold_delete = false;
    if (s_setup == SETUP_WIFI) wifi_app_scan_start();
    show_screen(SCR_SETUP);
}

static void rescan_wifi(lv_event_t *e)
{
    LV_UNUSED(e);
    wifi_app_scan_start();
    show_screen(SCR_SETUP);
}

static void save_broker(lv_event_t *e)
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

static void toggle_tls(lv_event_t *e)
{
    LV_UNUSED(e);
    settings_get()->mqtt_tls = !settings_get()->mqtt_tls;
    show_screen(SCR_SETUP);
}

static void edit_slot(lv_event_t *e)
{
    s_edit_slot = (int)(intptr_t)lv_event_get_user_data(e);
    s_draft = settings_get()->devices[s_edit_slot];
    s_draft.pin[0] = '\0';
    s_setup = SETUP_EDIT;
    s_form_error[0] = '\0';
    s_hold_delete = false;
    show_screen(SCR_SETUP);
}

static int free_slot(void)
{
    display_settings_t *cfg = settings_get();
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        if (!cfg->devices[i].name[0]) return i;
    }
    return -1;
}

static void add_device(lv_event_t *e)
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

static void toggle_enable(lv_event_t *e)
{
    LV_UNUSED(e);
    s_draft.enabled = !s_draft.enabled;
    show_screen(SCR_SETUP);
}

static void save_device(lv_event_t *e)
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

static void delete_device(lv_event_t *e)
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

static lv_obj_t *field_btn(lv_obj_t *parent, const char *caption, const char *value, field_id_t field)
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

static void build_setup(void)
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

static void refresh_clock(void)
{
    if (!s_clock) return;
    time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    if (local.tm_year + 1900 < 2024) {
        set_text_if(s_clock, "-- --- ----  --:--:--");
        return;
    }
    char buf[32];
    strftime(buf, sizeof(buf), "%d %b %Y   %H:%M:%S", &local);
    set_text_if(s_clock, buf);
}

/* Short codes for the view==2 home "more" line: the full model names
 * ("Solar battery utility (SBU)") wrap to 2-3 lines in the narrow card. */
static const char *home_short_output_cfg(int code)
{
    switch (code) {
        case 0: return "SBU";
        case 1: return "Solar first";
        case 2: return "Utility first";
        case 3: return "SUB";
        default: return "Unknown";
    }
}

static const char *home_short_charge_cfg(int code)
{
    switch (code) {
        case 0: return "Solar first";
        case 1: return "Solar+utility";
        case 2: return "Only solar";
        default: return "Unknown";
    }
}

static void refresh_home(void)
{
    if (s_wifi_pill) {
        lv_label_set_text(s_wifi_pill, wifi_app_connected() ? "Wi-Fi" : "Wi-Fi down");
        lv_obj_set_style_text_color(s_wifi_pill, lv_color_hex(wifi_app_connected() ? COL_OK : COL_BAD), 0);
    }
    if (s_mqtt_pill) {
        lv_label_set_text(s_mqtt_pill, mqtt_mon_connected() ? "MQTT" : "MQTT down");
        lv_obj_set_style_text_color(s_mqtt_pill, lv_color_hex(mqtt_mon_connected() ? COL_OK : COL_BAD), 0);
    }
    uint32_t now = now_ms();
    display_settings_t *cfg = settings_get();
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        if (!s_home_cards[i]) continue;
        model_lock();
        device_live_t snap = *model_device(i);
        model_unlock();
        device_view_state_t st = model_view_state(i, now);
        lv_label_set_text(s_home_name[i], cfg->devices[i].name);
        lv_label_set_text(s_home_badge[i], state_label(st));
        lv_obj_set_style_text_color(s_home_badge[i], lv_color_hex(state_color(st)), 0);
        lv_obj_set_style_border_color(s_home_cards[i], lv_color_hex(st == DEV_VIEW_LIVE ? COL_BORDER : state_color(st)), 0);
        if (snap.metrics_valid) {
            lv_label_set_text_fmt(s_home_pv[i], "%d W", (int)lroundf(snap.pv_w));
            lv_label_set_text_fmt(s_home_load[i], "%d W", (int)lroundf(snap.load_w));
        } else {
            lv_label_set_text(s_home_pv[i], "-");
            lv_label_set_text(s_home_load[i], "-");
        }
        bool bms = cfg->devices[i].jk[0] && jk_fresh(&snap, now);
        if (bms) {
            int soc_pct = (int)lroundf(snap.soc);
            if (soc_pct < 0) soc_pct = 0;
            if (soc_pct > 100) soc_pct = 100;
            s_last_soc[i] = soc_pct;
            s_last_soc_valid[i] = true;
            lv_label_set_text_fmt(s_home_soc[i], "%d%%", soc_pct);
            /* Dark text only when the fill covers the glyphs (>=80%); light
             * text reads over the transparent icon at low SOC. */
            lv_obj_set_style_text_color(s_home_soc[i],
                lv_color_hex(soc_pct >= 80 ? 0x111111 : COL_TEXT), 0);
            if (s_home_batt_icon[i]) {
                lv_obj_set_style_border_color(s_home_batt_icon[i],
                    lv_color_hex(COL_TEXT), 0);
            }
            if (s_home_batt_fill[i]) {
                lv_obj_set_width(s_home_batt_fill[i],
                    soc_pct * s_home_batt_fill_max[i] / 100);
                lv_obj_set_style_bg_color(s_home_batt_fill[i],
                    lv_color_hex(soc_pct <= 10 ? COL_BAD :
                                  soc_pct <= 20 ? COL_WARN : COL_BATT_FILL), 0);
            }
            if (s_home_batt_nub[i]) {
                lv_obj_set_style_bg_color(s_home_batt_nub[i],
                    lv_color_hex(battery_is_charging(&snap) ? COL_ACCENT :
                                  battery_is_discharging(&snap) ? COL_PV : COL_BATT_FILL), 0);
            }
        } else if (cfg->devices[i].jk[0] && s_last_soc_valid[i]) {
            /* Stale BMS: retain the last good SOC, greyed, instead of
             * masquerading as 0% / "-". */
            lv_label_set_text_fmt(s_home_soc[i], "%d%%", s_last_soc[i]);
            /* Muted text on muted fill is invisible at high SOC: reuse the
             * live rule — dark text when the fill covers the glyphs. */
            lv_obj_set_style_text_color(s_home_soc[i],
                lv_color_hex(s_last_soc[i] >= 80 ? 0x111111 : COL_MUTED), 0);
            if (s_home_batt_icon[i]) {
                lv_obj_set_style_border_color(s_home_batt_icon[i],
                    lv_color_hex(COL_MUTED), 0);
            }
            if (s_home_batt_fill[i]) {
                lv_obj_set_width(s_home_batt_fill[i],
                    s_last_soc[i] * s_home_batt_fill_max[i] / 100);
                lv_obj_set_style_bg_color(s_home_batt_fill[i],
                    lv_color_hex(COL_MUTED), 0);
            }
            if (s_home_batt_nub[i]) {
                lv_obj_set_style_bg_color(s_home_batt_nub[i],
                    lv_color_hex(COL_MUTED), 0);
            }
        } else {
            lv_label_set_text(s_home_soc[i], "-");
            lv_obj_set_style_text_color(s_home_soc[i],
                lv_color_hex(COL_TEXT), 0);
            if (s_home_batt_icon[i]) {
                lv_obj_set_style_border_color(s_home_batt_icon[i],
                    lv_color_hex(COL_MUTED), 0);
            }
            if (s_home_batt_fill[i]) {
                lv_obj_set_width(s_home_batt_fill[i], 0);
                lv_obj_set_style_bg_color(s_home_batt_fill[i],
                    lv_color_hex(COL_MUTED), 0);
            }
            if (s_home_batt_nub[i]) {
                lv_obj_set_style_bg_color(s_home_batt_nub[i],
                    lv_color_hex(COL_MUTED), 0);
            }
        }
        if (s_home_pv_sub[i]) {
            if (snap.metrics_valid) lv_label_set_text_fmt(s_home_pv_sub[i], "%.0f V   %.1f A", snap.pv_v, snap.pv_a);
            else lv_label_set_text(s_home_pv_sub[i], "-");
        }
        if (s_home_load_sub[i]) {
            if (snap.metrics_valid) lv_label_set_text_fmt(s_home_load_sub[i], "%.0f%%   %.0f V", snap.load_pct, snap.out_v);
            else lv_label_set_text(s_home_load_sub[i], "-");
        }
        if (s_home_soc_sub[i]) {
            if (bms) lv_label_set_text_fmt(s_home_soc_sub[i], "%.2f V %+.1f A", snap.batt_v, snap.batt_a);
            else lv_label_set_text(s_home_soc_sub[i], cfg->devices[i].jk[0] ? "BMS stale" : "No BMS");
        }
        if (s_home_today[i]) {
            if (snap.metrics_valid) lv_label_set_text_fmt(s_home_today[i], "%.1f kWh", snap.today_kwh);
            else lv_label_set_text(s_home_today[i], "-");
        }
        if (s_home_load_today[i]) {
            if (snap.metrics_valid) lv_label_set_text_fmt(s_home_load_today[i], "%.1f kWh", snap.load_today_kwh);
            else lv_label_set_text(s_home_load_today[i], "-");
        }
        if (s_home_batt_pwr[i]) {
            if (!bms) lv_label_set_text(s_home_batt_pwr[i], cfg->devices[i].jk[0] ? "BMS stale" : "No BMS");
            else {
                /* Short codes fit the narrow BATTERY column: "2738 W charging" clipped to "2738 W ch:".
                 * Derive from current sign when the flags conflict. */
                const char *mode = battery_is_charging(&snap) ? "CHG" :
                                   battery_is_discharging(&snap) ? "DIS" : "IDLE";
                lv_label_set_text_fmt(s_home_batt_pwr[i], "%d W  %s", (int)lroundf(fabsf(snap.batt_w)), mode);
            }
        }
        if (s_home_flow[i]) {
            flow_info_t f = flows_for(i, st, &snap, now);
            lv_label_set_text(s_home_flow[i], f.story);
            lv_obj_set_style_text_color(s_home_flow[i], lv_color_hex(state_color(st)), 0);
        }
        if (s_home_avg_cell[i]) {
            if (bms && snap.avg_cell > 0) lv_label_set_text_fmt(s_home_avg_cell[i], "%.3f V", snap.avg_cell);
            else if (!bms) lv_label_set_text(s_home_avg_cell[i], cfg->devices[i].jk[0] ? "BMS stale" : "No BMS");
            else lv_label_set_text(s_home_avg_cell[i], "-");
        }
        if (s_home_delta[i]) {
            if (bms && snap.delta > 0) lv_label_set_text_fmt(s_home_delta[i], "%.3f V", snap.delta);
            else if (!bms) lv_label_set_text(s_home_delta[i], cfg->devices[i].jk[0] ? "BMS stale" : "No BMS");
            else lv_label_set_text(s_home_delta[i], "-");
        }
        if (s_home_minmax[i]) {
            if (bms && snap.min_cell > 0 && snap.max_cell > 0)
                lv_label_set_text_fmt(s_home_minmax[i], "%.3f / %.3f V", snap.min_cell, snap.max_cell);
            else if (!bms) lv_label_set_text(s_home_minmax[i], cfg->devices[i].jk[0] ? "BMS stale" : "No BMS");
            else lv_label_set_text(s_home_minmax[i], "-");
        }
        if (s_home_info[i]) {
            if (s_home_flow[i]) {
                if (!snap.metrics_valid) lv_label_set_text(s_home_info[i], "Waiting for inverter data");
                else lv_label_set_text_fmt(s_home_info[i], "Inverter %.1f °C", snap.inv_temp);
            } else if (!snap.metrics_valid) lv_label_set_text(s_home_info[i], "Waiting for inverter data");
            else if (s_home_today[i] && bms) {
                lv_label_set_text_fmt(s_home_info[i], "Grid %.0f V    Battery %.2f V  %+.1f A",
                                      snap.grid_v, snap.batt_v, snap.batt_a);
            } else if (s_home_today[i]) {
                lv_label_set_text_fmt(s_home_info[i], "Grid %.0f V    Output %.0f V",
                                      snap.grid_v, snap.out_v);
            } else if (bms) {
                lv_label_set_text_fmt(s_home_info[i], "Grid %.0f V    Battery %.2f V  %+.1f A    Today %.1f kWh",
                                      snap.grid_v, snap.batt_v, snap.batt_a, snap.today_kwh);
            } else {
                lv_label_set_text_fmt(s_home_info[i], "Grid %.0f V    Output %.0f V  %.1f Hz    Today %.1f kWh",
                                      snap.grid_v, snap.out_v, snap.out_hz, snap.today_kwh);
            }
        }
        if (s_home_more[i]) {
            if (s_home_flow[i]) {
                if (!snap.metrics_valid) lv_label_set_text(s_home_more[i], "");
                else if (cfg->devices[i].jk[0] && snap.jk_seen) {
                    lv_label_set_text_fmt(s_home_more[i], "Output %s | Charge %s | BMS %lus ago",
                                          home_short_output_cfg(snap.output_config), home_short_charge_cfg(snap.charge_config),
                                          (unsigned long)((now - snap.jk_ms) / 1000));
                } else {
                    lv_label_set_text_fmt(s_home_more[i], "Output %s | Charge %s",
                                          home_short_output_cfg(snap.output_config), home_short_charge_cfg(snap.charge_config));
                }
            } else if (!snap.metrics_valid) lv_label_set_text(s_home_more[i], "");
            else {
                lv_label_set_text_fmt(s_home_more[i], "Inverter %.1f °C    %s    Charge %s%s",
                                      snap.inv_temp, model_output_cfg(snap.output_config),
                                      model_charge_cfg(snap.charge_config),
                                      snap.errors[0] && strcmp(snap.errors, "None") != 0 ? "    Fault" : "");
            }
        }
        if (s_home_flow[i] && st == DEV_VIEW_LIVE) {
            if (snap.errors[0] && strcmp(snap.errors, "None") != 0 && strcmp(snap.errors, "No MQTT data") != 0) {
                lv_label_set_text(s_home_note[i], snap.errors);
            } else if (snap.bms_errors[0] && strcmp(snap.bms_errors, "None") != 0) {
                lv_label_set_text(s_home_note[i], snap.bms_errors);
            } else lv_label_set_text(s_home_note[i], model_status_text(snap.status_code));
        } else if (st == DEV_VIEW_LIVE) lv_label_set_text(s_home_note[i], model_status_text(snap.status_code));
        else if (st == DEV_VIEW_STALE) lv_label_set_text(s_home_note[i], "Last update is stale");
        else lv_label_set_text(s_home_note[i], snap.errors[0] ? snap.errors : "No MQTT data");
        lv_obj_set_style_text_color(s_home_note[i], lv_color_hex(st == DEV_VIEW_LIVE ? COL_OK : state_color(st)), 0);
    }
}

static void refresh_device(void)
{
    uint32_t now = now_ms();
    model_lock();
    device_live_t snap = *model_device(s_selected);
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

static void clear_ptrs(void)
{
    s_wifi_pill = s_mqtt_pill = s_clock = s_dev_title = s_dev_badge = s_body = NULL;
    s_banner = s_story = s_flow = s_hub_status = s_bypass = s_soc_arc = NULL;
    s_inv_out = s_inv_load = s_inv_prio = s_inv_chg = s_inv_energy = s_inv_temp = s_inv_heat = s_inv_mqtt = s_inv_err = NULL;
    s_bat_soc = s_bat_pack = s_bat_sub = s_bat_cells = s_bat_delta = s_bat_cell_sub = s_bat_mos = s_bat_age = s_bat_flags = s_bat_minmax = s_bat_err = NULL;
    for (int i = 0; i < 4; i++) s_prio_btn[i] = NULL;
    for (int i = 0; i < 3; i++) s_bms_btn[i] = NULL;
    s_ctrl_dev = s_ctrl_last = s_ctrl_pin = s_dialog_box = s_toast_lbl = s_setup_list = s_kb_ta = NULL;
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        s_home_cards[i] = NULL;
        s_home_name[i] = s_home_badge[i] = s_home_pv[i] = s_home_load[i] = s_home_soc[i] = s_home_note[i] = NULL;
        s_home_batt_icon[i] = s_home_batt_fill[i] = s_home_batt_nub[i] = NULL;
        s_home_batt_fill_max[i] = 0;
        s_last_soc[i] = 0;
        s_last_soc_valid[i] = false;
        s_home_pv_sub[i] = s_home_load_sub[i] = s_home_soc_sub[i] = s_home_info[i] = s_home_more[i] = NULL;
        s_home_today[i] = s_home_load_today[i] = s_home_batt_pwr[i] = NULL;
        s_home_flow[i] = s_home_avg_cell[i] = s_home_delta[i] = s_home_minmax[i] = NULL;
    }
    for (int i = 0; i < 16; i++) s_cell[i] = NULL;
    for (int i = 0; i < 5; i++) {
        s_node[i] = s_orb[i] = s_watts[i] = s_nsub[i] = s_line[i] = s_icon[i] = NULL;
        s_flow_cx[i] = s_flow_cy[i] = 0;
        s_icon_color[i] = s_orb_color[i] = 0;
        s_line_color[i] = 0;
        s_line_width[i] = 0;
        s_pts[i][0].x = s_pts[i][0].y = s_pts[i][1].x = s_pts[i][1].y = 0;
    }
    s_flow_geom = false;
    s_banner_color = 0;
    for (int i = 0; i < 4; i++) s_dot[i] = NULL;
}

static void show_screen(screen_id_t id)
{
    s_screen = id;
    clear_ptrs();
    lv_obj_clean(s_root);
    if (id == SCR_WELCOME) build_welcome();
    else if (id == SCR_HOME) build_home();
    else if (id == SCR_DEVICE) build_device();
    else if (id == SCR_ENTRY) build_entry();
    else build_setup();
    if (id == SCR_HOME) refresh_home();
    if (id == SCR_DEVICE) refresh_device();
}

static void on_tick(lv_timer_t *timer)
{
    LV_UNUSED(timer);
    refresh_clock();
    if (s_screen == SCR_HOME) refresh_home();
    else if (s_screen == SCR_DEVICE) refresh_device();
    else if (s_screen == SCR_SETUP && s_setup == SETUP_WIFI) {
        if (wifi_app_scan_count() != s_last_scan || wifi_app_scanning() != s_last_scanning) {
            s_last_scan = wifi_app_scan_count();
            s_last_scanning = wifi_app_scanning();
            if (!wifi_app_scanning()) show_screen(SCR_SETUP);
        }
    }
}

static void on_flow(lv_timer_t *timer)
{
    LV_UNUSED(timer);
    if (s_screen != SCR_DEVICE || s_tab != TAB_OVERVIEW || !s_flow) return;
    for (int i = 0; i < 4; i++) {
        if (!s_dot[i] || lv_obj_has_flag(s_dot[i], LV_OBJ_FLAG_HIDDEN)) continue;
        s_dot_t[i] += 0.04f;
        if (s_dot_t[i] > 1.0f) s_dot_t[i] = 0;
        float x = s_pts[i][0].x + (s_pts[i][1].x - s_pts[i][0].x) * s_dot_t[i];
        float y = s_pts[i][0].y + (s_pts[i][1].y - s_pts[i][0].y) * s_dot_t[i];
        lv_obj_set_pos(s_dot[i], (int)x - 4, (int)y - 4);
    }
}

void ui_start(void)
{
    lv_display_t *disp = lv_display_get_default();
    lv_theme_t *theme = lv_theme_default_init(disp, lv_color_hex(COL_ACCENT), lv_color_hex(COL_GRID), true, &lv_font_montserrat_14);
    lv_display_set_theme(disp, theme);
    s_root = lv_screen_active();
    style_screen(s_root);
    lv_obj_set_size(s_root, 800, 480);
    display_settings_t *cfg = settings_get();
    s_first_boot = !cfg->wifi_ssid[0] || !cfg->mqtt_host[0];
    strncpy(s_wifi_ssid, cfg->wifi_ssid, sizeof(s_wifi_ssid) - 1);
    strncpy(s_wifi_pass, cfg->wifi_pass, sizeof(s_wifi_pass) - 1);
    show_screen(s_first_boot ? SCR_WELCOME : SCR_HOME);
    lv_timer_create(on_tick, 400, NULL);
    lv_timer_create(on_flow, 40, NULL);
}
