#include "ui.h"

#include "ui_common.h"
#include "ui_state.h"
#include "ui_flow.h"
#include "ui_home.h"
#include "ui_device.h"
#include "ui_setup.h"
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

/* All shared UI state (s_root, s_screen, s_home_*, s_flow_*, s_bat_*, …)
 * lives in ui_state.c — see ui_state.h. */


/* s_inv_*, s_bat_*, s_ctrl_*, s_dialog_*, s_setup_*, s_last_* also live in ui_state.c. */

/* Helpers (now_ms, style_screen, label, button, state_*, jk_fresh,
 * fmt_watts) live in ui_common.c — see ui_common.h. */

void show_screen(screen_id_t id);
static void refresh_clock(void);

void go_home(lv_event_t *e)
{
    LV_UNUSED(e);
    s_first_boot = false;
    show_screen(SCR_HOME);
}

void go_setup(lv_event_t *e)
{
    LV_UNUSED(e);
    s_setup = SETUP_WIFI;
    s_form_error[0] = '\0';
    wifi_app_scan_start();
    show_screen(SCR_SETUP);
}

void go_devices(lv_event_t *e)
{
    LV_UNUSED(e);
    s_setup = SETUP_DEVICES;
    show_screen(SCR_SETUP);
}

void go_back(lv_event_t *e)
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

lv_obj_t *make_header(lv_obj_t *parent, const char *title, bool home, bool device)
{
    lv_obj_t *hdr = lv_obj_create(parent);
    style_screen(hdr);
    lv_obj_set_size(hdr, SCREEN_W, HEADER_H);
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
        lv_obj_set_size(back, HEADER_BTN_W, HEADER_BTN_H);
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
        lv_obj_set_size(set, HEADER_BTN_W, HEADER_BTN_H);
        lv_obj_add_event_cb(set, go_setup, LV_EVENT_CLICKED, NULL);
    }
    return hdr;
}

void open_device(lv_event_t *e)
{
    s_selected = (int)(intptr_t)lv_event_get_user_data(e);
    s_tab = TAB_OVERVIEW;
    s_dialog = false;
    show_screen(SCR_DEVICE);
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
void show_screen(screen_id_t id)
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


void ui_start(void)
{
    lv_display_t *disp = lv_display_get_default();
    lv_theme_t *theme = lv_theme_default_init(disp, lv_color_hex(COL_ACCENT), lv_color_hex(COL_GRID), true, &lv_font_montserrat_14);
    lv_display_set_theme(disp, theme);
    s_root = lv_screen_active();
    style_screen(s_root);
    lv_obj_set_size(s_root, SCREEN_W, SCREEN_H);
    display_settings_t *cfg = settings_get();
    s_first_boot = !cfg->wifi_ssid[0] || !cfg->mqtt_host[0];
    strncpy(s_wifi_ssid, cfg->wifi_ssid, sizeof(s_wifi_ssid) - 1);
    strncpy(s_wifi_pass, cfg->wifi_pass, sizeof(s_wifi_pass) - 1);
    show_screen(s_first_boot ? SCR_WELCOME : SCR_HOME);
    lv_timer_create(on_tick, 400, NULL);
    lv_timer_create(on_flow, 40, NULL);
}
