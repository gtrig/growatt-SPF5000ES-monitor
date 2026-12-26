/* Orchestration: screen switching, header, navigation, and the 400 ms refresh tick. */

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

/* All shared UI state (g_ui.root, g_ui.screen, s_home_*, s_flow_*, s_bat_*, …)
 * lives in ui_state.c — see ui_state.h. */


/* home_state.*, device_state.*, flow_state.* and setup_state.* also live in ui_state.c. */

/* Helpers (now_ms, style_screen, label, button, state_*, jk_fresh,
 * fmt_watts) live in ui_common.c — see ui_common.h. */

void show_screen(screen_id_t id);
static void refresh_clock(void);

/* Event handler: return to the home screen (clears first-boot flag). */
void go_home(lv_event_t *e)
{
    LV_UNUSED(e);
    g_ui.first_boot = false;
    show_screen(SCR_HOME);
}

/* Event handler: first setup goes to the Wi-Fi wizard (with scan); post-setup opens the Settings landing page (no scan). */
void go_setup(lv_event_t *e)
{
    LV_UNUSED(e);
    g_ui.form_error[0] = '\0';
    if (g_ui.first_boot) {
        g_ui.setup = SETUP_WIFI;
        wifi_app_scan_start();
    } else {
        g_ui.setup = SETUP_MAIN;
    }
    show_screen(SCR_SETUP);
}

/* Event handler: switch the setup screen to the device list. */
void go_devices(lv_event_t *e)
{
    LV_UNUSED(e);
    g_ui.setup = SETUP_DEVICES;
    show_screen(SCR_SETUP);
}

/* Event handler: back navigation — entry->setup, first-boot Wi-Fi->welcome, edit->devices, main->home, first-boot previous step, else Settings landing. */
void go_back(lv_event_t *e)
{
    LV_UNUSED(e);
    if (g_ui.screen == SCR_ENTRY) {
        show_screen(SCR_SETUP);
        return;
    }
    if (g_ui.first_boot && g_ui.screen == SCR_SETUP && g_ui.setup == SETUP_WIFI) {
        show_screen(SCR_WELCOME);
        return;
    }
    if (g_ui.setup == SETUP_EDIT) {
        g_ui.setup = SETUP_DEVICES;
        show_screen(SCR_SETUP);
        return;
    }
    if (g_ui.setup == SETUP_HOME_COUNT) {
        g_ui.setup = SETUP_MAIN;
        show_screen(SCR_SETUP);
        return;
    }
    if (g_ui.setup == SETUP_MAIN) {
        g_ui.first_boot = false;
        show_screen(SCR_HOME);
        return;
    }
    if (g_ui.first_boot && g_ui.screen == SCR_SETUP) {
        if (g_ui.setup == SETUP_MQTT) {
            g_ui.setup = SETUP_WIFI;
            wifi_app_scan_start();
            show_screen(SCR_SETUP);
            return;
        }
        if (g_ui.setup == SETUP_DEVICES) {
            g_ui.setup = SETUP_MQTT;
            show_screen(SCR_SETUP);
            return;
        }
    }
    g_ui.first_boot = false;
    show_screen(SCR_HOME);
}

/* Builds the shared header (back/brand, title, clock, Wi-Fi/MQTT pills, badge, settings button). */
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
        label(hdr, "v" DISPLAY_VERSION, &lv_font_montserrat_16, COL_MUTED);
    }
    lv_obj_t *ttl = label(hdr, title, &lv_font_montserrat_20, COL_TEXT);
    lv_obj_set_style_max_width(ttl, 220, 0);
    lv_label_set_long_mode(ttl, LV_LABEL_LONG_DOT);
    if (device) device_state.title = ttl;

    g_ui.clock = label(hdr, "-- --- ----  --:--:--", &lv_font_montserrat_16, COL_TEXT);
    lv_obj_add_flag(g_ui.clock, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_align(g_ui.clock, LV_ALIGN_CENTER, 0, 0);
    refresh_clock();

    lv_obj_t *spacer = lv_obj_create(hdr);
    style_screen(spacer);
    lv_obj_set_style_bg_opa(spacer, LV_OPA_TRANSP, 0);
    lv_obj_set_height(spacer, 1);
    lv_obj_set_flex_grow(spacer, 1);
    lv_obj_remove_flag(spacer, LV_OBJ_FLAG_CLICKABLE);

    if (home) {
        g_ui.wifi_pill = label(hdr, "Wi-Fi", &lv_font_montserrat_12, COL_MUTED);
        g_ui.mqtt_pill = label(hdr, "MQTT", &lv_font_montserrat_12, COL_MUTED);
        /* Page indicator for multi-page home layouts; refresh_home() sets
         * "n / pages" and hides it when there is a single page. */
        home_state.page_indicator = label(hdr, "", &lv_font_montserrat_12, COL_MUTED);
        lv_obj_add_flag(home_state.page_indicator, LV_OBJ_FLAG_HIDDEN);
    }
    if (device) {
        device_state.badge = label(hdr, "OFFLINE", &lv_font_montserrat_12, COL_BAD);
    }
    if (home || device) {
        lv_obj_t *set = button(hdr, LV_SYMBOL_SETTINGS, COL_CARD, COL_TEXT);
        lv_obj_set_size(set, HEADER_BTN_W, HEADER_BTN_H);
        lv_obj_add_event_cb(set, go_setup, LV_EVENT_CLICKED, NULL);
    }
    return hdr;
}

/* Event handler: select a device card and open its Overview tab. */
void open_device(lv_event_t *e)
{
    /* A swipe that just paged the home screen must not also open a device:
     * LVGL still sends LV_EVENT_CLICKED on release after a gesture. */
    if (home_state.swipe_suppress_click) {
        home_state.swipe_suppress_click = false;
        return;
    }
    g_ui.selected = (int)(intptr_t)lv_event_get_user_data(e);
    g_ui.tab = TAB_OVERVIEW;
    g_ui.dialog = false;
    show_screen(SCR_DEVICE);
}


/* Refreshes the header clock label (or shows a placeholder before 2024). */
static void refresh_clock(void)
{
    if (!g_ui.clock) return;
    time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    if (local.tm_year + 1900 < 2024) {
        set_text_if(g_ui.clock, "-- --- ----  --:--:--");
        return;
    }
    char buf[32];
    strftime(buf, sizeof(buf), "%d %b %Y   %H:%M:%S", &local);
    set_text_if(g_ui.clock, buf);
}

/* Short codes for the view==2 home "more" line: the full model names
 * ("Solar battery utility (SBU)") wrap to 2-3 lines in the narrow card. */
/* Rebuilds the root for the given screen and refreshes it (home/device). */
void show_screen(screen_id_t id)
{
    g_ui.screen = id;
    clear_ptrs();
    lv_obj_clean(g_ui.root);
    if (id == SCR_WELCOME) build_welcome();
    else if (id == SCR_HOME) build_home();
    else if (id == SCR_DEVICE) build_device();
    else if (id == SCR_ENTRY) build_entry();
    else build_setup();
    if (id == SCR_HOME) refresh_home();
    if (id == SCR_DEVICE) refresh_device();
}

/* 400 ms LVGL timer: refresh clock, home/device, and Wi-Fi scan state. */
static void on_tick(lv_timer_t *timer)
{
    LV_UNUSED(timer);
    refresh_clock();
    if (g_ui.screen == SCR_HOME) refresh_home();
    else if (g_ui.screen == SCR_DEVICE) refresh_device();
    else if (g_ui.screen == SCR_SETUP && g_ui.setup == SETUP_WIFI) {
        if (wifi_app_scan_count() != g_ui.last_scan || wifi_app_scanning() != g_ui.last_scanning) {
            g_ui.last_scan = wifi_app_scan_count();
            g_ui.last_scanning = wifi_app_scanning();
            if (!wifi_app_scanning()) show_screen(SCR_SETUP);
        }
    }
}


/* Initialises LVGL theme, root screen, first-boot routing and refresh timers. */
void ui_start(void)
{
    lv_display_t *disp = lv_display_get_default();
    lv_theme_t *theme = lv_theme_default_init(disp, lv_color_hex(COL_ACCENT), lv_color_hex(COL_GRID), true, &lv_font_montserrat_14);
    lv_display_set_theme(disp, theme);
    g_ui.root = lv_screen_active();
    style_screen(g_ui.root);
    lv_obj_set_size(g_ui.root, SCREEN_W, SCREEN_H);
    display_settings_t *cfg = settings_get();
    g_ui.first_boot = !cfg->wifi_ssid[0] || !cfg->mqtt_host[0];
    strncpy(g_ui.wifi_ssid, cfg->wifi_ssid, sizeof(g_ui.wifi_ssid) - 1);
    strncpy(g_ui.wifi_pass, cfg->wifi_pass, sizeof(g_ui.wifi_pass) - 1);
    show_screen(g_ui.first_boot ? SCR_WELCOME : SCR_HOME);
    lv_timer_create(on_tick, 400, NULL);
    lv_timer_create(on_flow, 40, NULL);
}
