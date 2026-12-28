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

/* Event handler: back navigation — entry->setup, first-boot Wi-Fi->welcome, edit->devices, main->home, first-boot previous step, else Settings landing. Back on the Welcome screen is a no-op: it must not jump to Home or clear first_boot. */
void go_back(lv_event_t *e)
{
    LV_UNUSED(e);
    if (g_ui.screen == SCR_WELCOME) return;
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

/* Builds the shared header (back/brand, title, clock, Wi-Fi/MQTT icons, badge, settings button). */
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
        /* Icon-only status indicators (non-clickable): LV_SYMBOL_WIFI for
         * Wi-Fi and LV_SYMBOL_LOOP (0xF079) for the MQTT broker — the
         * circular/loop symbol, better suited to MQTT's publish/subscribe
         * loop than the former envelope. Colour is refreshed by
         * refresh_home(): COL_OK when connected, COL_BAD when down.
         * No text is set — the icon alone indicates state. */
        g_ui.wifi_icon = label(hdr, LV_SYMBOL_WIFI, &lv_font_montserrat_16, COL_MUTED);
        lv_obj_set_size(g_ui.wifi_icon, 24, 24);
        lv_obj_set_style_text_align(g_ui.wifi_icon, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_remove_flag(g_ui.wifi_icon, LV_OBJ_FLAG_CLICKABLE);
        g_ui.mqtt_icon = label(hdr, LV_SYMBOL_LOOP, &lv_font_montserrat_16, COL_MUTED);
        lv_obj_set_size(g_ui.mqtt_icon, 24, 24);
        lv_obj_set_style_text_align(g_ui.mqtt_icon, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_remove_flag(g_ui.mqtt_icon, LV_OBJ_FLAG_CLICKABLE);
        /* Device dots: one circle per enabled device slot (config order),
         * keyed by slot index. refresh_home() fills each dot with its
         * state colour and borders dots on the current home page; tapping
         * a dot jumps to that device's page. */
        home_state.device_dots_container = lv_obj_create(hdr);
        style_screen(home_state.device_dots_container);
        lv_obj_set_style_bg_opa(home_state.device_dots_container, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(home_state.device_dots_container, 0, 0);
        lv_obj_set_style_radius(home_state.device_dots_container, 0, 0);
        lv_obj_set_flex_flow(home_state.device_dots_container, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(home_state.device_dots_container, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(home_state.device_dots_container, 8, 0);
        lv_obj_set_height(home_state.device_dots_container, HEADER_H);
        lv_obj_remove_flag(home_state.device_dots_container, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_remove_flag(home_state.device_dots_container, LV_OBJ_FLAG_SCROLLABLE);
        display_settings_t *cfg = settings_get();
        for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
            home_state.device_dots[i] = NULL;
            if (!cfg->devices[i].enabled || !cfg->devices[i].growatt[0]) continue;
            lv_obj_t *dot = lv_obj_create(home_state.device_dots_container);
            style_screen(dot);
            lv_obj_set_style_bg_color(dot, lv_color_hex(state_color(model_view_state(i, now_ms()))), 0);
            lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(dot, 0, 0);
            lv_obj_set_style_border_color(dot, lv_color_hex(COL_TEXT), 0);
            lv_obj_set_style_radius(dot, 8, 0); /* 50% of 16 px */
            lv_obj_set_style_shadow_width(dot, 0, 0);
            lv_obj_set_style_pad_all(dot, 0, 0);
            lv_obj_set_size(dot, 16, 16);
            lv_obj_remove_flag(dot, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_add_event_cb(dot, home_device_dot_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);
            home_state.device_dots[i] = dot;
        }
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
    g_ui.dialog_is_restart = false;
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
/* OTA popup: flags/counters set from the httpd task (ota_http.c),
 * rendered only from LVGL context (on_tick / show_screen). The popup is
 * a full-screen dim overlay with a centred, non-dismissible panel; the
 * overlay is created last, so it is on top and absorbs touches before
 * any card underneath. No buttons or handlers: it blocks touch/navigation
 * until the flag is cleared (OTA abort) or the device reboots. In v1.1.8
 * the panel children are centred vertically (flex_align CENTER, fixing
 * the top-aligned mis-centring) and the warning is a separate red
 * (COL_BAD) "DO NOT TURN OFF" label on its own line. In v1.1.9 a progress
 * bar and a status label under the three text lines show the upload
 * percentage (received / Content-Length, set flag-only by the httpd
 * task); while ota_finalize_begin() runs, the bar stays at 100% and the
 * status reads "Verifying firmware...". */
static volatile bool s_ota_updating;
static volatile int s_ota_progress;
static volatile bool s_ota_finalizing;
static lv_obj_t *s_ota_popup;
static lv_obj_t *s_ota_bar;
static lv_obj_t *s_ota_status;

void ui_set_ota_updating(bool show)
{
    /* Flag only — no LVGL access from the httpd task. */
    s_ota_updating = show;
}

bool ui_ota_updating(void)
{
    return s_ota_updating;
}

void ui_set_ota_progress(int percent)
{
    /* Flag only — clamp to the bar's 0..100 range, no LVGL access. */
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    s_ota_progress = percent;
}

void ui_set_ota_finalizing(bool finalizing)
{
    /* Flag only — no LVGL access from the httpd/finalizer path. */
    s_ota_finalizing = finalizing;
}

static void update_ota_popup_contents(void)
{
    if (!s_ota_bar || !s_ota_status) return;
    int pct = s_ota_progress;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    lv_bar_set_value(s_ota_bar, pct, false);
    /* During finalize the upload is complete: show a separate
     * "verifying" state instead of the percentage. */
    if (s_ota_finalizing) {
        set_text_if(s_ota_status, "Verifying firmware...");
    } else {
        char buf[32];
        snprintf(buf, sizeof(buf), "Uploading: %d%%", pct);
        set_text_if(s_ota_status, buf);
    }
}

static void refresh_ota_popup(void)
{
    if (!s_ota_updating) {
        if (s_ota_popup) {
            lv_obj_delete(s_ota_popup);
            s_ota_popup = NULL;
            s_ota_bar = NULL;
            s_ota_status = NULL;
        }
        return;
    }
    if (s_ota_popup) {
        update_ota_popup_contents();
        return; /* Already on top; refresh the bar/status on every tick. */
    }
    if (!g_ui.root) return;

    lv_obj_t *overlay = lv_obj_create(g_ui.root);
    lv_obj_set_size(overlay, SCREEN_W, SCREEN_H);
    lv_obj_set_style_bg_color(overlay, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(overlay, LV_OPA_60, 0);
    lv_obj_set_style_border_width(overlay, 0, 0);
    lv_obj_remove_flag(overlay, LV_OBJ_FLAG_SCROLLABLE);
    /* Keep overlay clickable (no handler) so touches hit it, not the cards. */

    lv_obj_t *panel = lv_obj_create(overlay);
    /* 560x260 (was 560x200): room for the progress bar and status line
     * under the three text lines, with flex centring preserved. */
    lv_obj_set_size(panel, 560, 260);
    lv_obj_center(panel);
    lv_obj_set_style_bg_color(panel, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(panel, 1, 0);
    lv_obj_set_style_border_color(panel, lv_color_hex(COL_WARN), 0);
    lv_obj_set_style_radius(panel, 12, 0);
    lv_obj_set_style_pad_all(panel, 16, 0);
    lv_obj_set_style_pad_row(panel, 12, 0);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    /* Centre children vertically (and horizontally) in the fixed 260 px
     * panel. The default flex alignment (START/START) top-aligned the
     * labels, leaving the bottom ~2/3 of the panel empty and making the
     * text appear vertically misaligned. LV_ALIGN_CENTER on the panel
     * only positions the panel itself, not its contents. */
    lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *title = label(panel, "The device is updating.",
                            &lv_font_montserrat_24, COL_TEXT);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(title, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(title, LV_PCT(100));
    /* Separate red warning line: its own label, so it renders on its
     * own line, distinct from the two surrounding lines. */
    lv_obj_t *warn = label(panel, "DO NOT TURN OFF",
                           &lv_font_montserrat_24, COL_BAD);
    lv_obj_set_style_text_align(warn, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(warn, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(warn, LV_PCT(100));
    lv_obj_t *sub = label(panel, "The device will reboot automatically",
                          &lv_font_montserrat_16, COL_TEXT);
    lv_obj_set_style_text_align(sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(sub, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(sub, LV_PCT(100));
    /* Progress bar under the text lines, driven by the httpd task's
     * flag-only progress counter on every 400 ms tick. No event handler
     * or clickability: the overlay still absorbs touches. */
    lv_obj_t *bar = lv_bar_create(panel);
    lv_obj_set_size(bar, LV_PCT(100), 18);
    lv_bar_set_min_value(bar, 0);
    lv_bar_set_max_value(bar, 100);
    lv_bar_set_value(bar, s_ota_progress < 0 ? 0 : (s_ota_progress > 100 ? 100 : s_ota_progress), false);
    lv_obj_set_style_bg_color(bar, lv_color_hex(COL_CARD2), LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar, lv_color_hex(COL_ACCENT), LV_PART_INDICATOR);
    lv_obj_set_style_radius(bar, 6, 0);
    lv_obj_set_style_border_width(bar, 1, 0);
    lv_obj_set_style_border_color(bar, lv_color_hex(COL_BORDER), 0);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
    /* Status line: percentage while uploading, "Verifying firmware..."
     * while the finalizer runs (bar held at 100%). */
    lv_obj_t *status = label(panel, s_ota_finalizing ? "Verifying firmware..." : "Uploading: 0%",
                             &lv_font_montserrat_14, COL_MUTED);
    lv_obj_set_style_text_align(status, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(status, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(status, LV_PCT(100));
    s_ota_popup = overlay;
    s_ota_bar = bar;
    s_ota_status = status;
    update_ota_popup_contents();
}

/* Rebuilds the root for the given screen and refreshes it (home/device). */
void show_screen(screen_id_t id)
{
    g_ui.screen = id;
    clear_ptrs();
    s_ota_popup = NULL; /* Old popup, if any, is deleted by lv_obj_clean. */
    s_ota_bar = NULL;
    s_ota_status = NULL;
    lv_obj_clean(g_ui.root);
    if (id == SCR_WELCOME) build_welcome();
    else if (id == SCR_HOME) build_home();
    else if (id == SCR_DEVICE) build_device();
    else if (id == SCR_ENTRY) build_entry();
    else build_setup();
    if (id == SCR_HOME) refresh_home();
    if (id == SCR_DEVICE) refresh_device();
    /* Re-apply the OTA popup after a screen rebuild (lv_obj_clean deleted
     * it); the flag persists across rebuilds, so an OTA in progress stays
     * visible on every screen until abort or reboot. */
    refresh_ota_popup();
}

/* 400 ms LVGL timer: refresh clock, home/device, and Wi-Fi scan state.
 * 1.3.0-rc10: while the OTA popup is active, refresh ONLY the popup
 * (flag-only progress) and skip clock/home/device refreshes, so the
 * 800x480 home/device redraws do not compete with httpd_req_recv() on
 * the weak link. The popup stays visible; touch/navigation already
 * blocked by the overlay. */
static void on_tick(lv_timer_t *timer)
{
    LV_UNUSED(timer);
    if (s_ota_updating) {
        refresh_ota_popup();
        return;
    }
    refresh_ota_popup();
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
    g_ui.wifi_ssid[sizeof(g_ui.wifi_ssid) - 1] = '\0';
    strncpy(g_ui.wifi_pass, cfg->wifi_pass, sizeof(g_ui.wifi_pass) - 1);
    g_ui.wifi_pass[sizeof(g_ui.wifi_pass) - 1] = '\0';
    show_screen(g_ui.first_boot ? SCR_WELCOME : SCR_HOME);
    lv_timer_create(on_tick, 400, NULL);
    lv_timer_create(on_flow, 40, NULL);
}
