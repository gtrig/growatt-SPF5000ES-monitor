#pragma once

#include "lvgl.h"
#include "model.h"
#include "logic.h"

/* Shared palette. Values are LVGL hex colours; use lv_color_hex(). */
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
/* Dark text used on accent (bright yellow) backgrounds. */
#define COL_DARK_TEXT 0x111111

/* Display firmware version, shown in the home header next to the brand. */
#define DISPLAY_VERSION "1.3.3-rc5"

/* Syslog (v1.2.0): compile-time enablement for RFC 5424 UDP syslog to
 * Sloggo. Runtime settings (syslog_enabled/host/port/tag/level) are in
 * NVS "lcdmon" (see display/main/settings.c). When SYSLOG_ENABLED is 0,
 * syslog_client is a no-op and its task is not created. */
#define SYSLOG_ENABLED 1
#define SYSLOG_DEFAULT_HOST "10.0.0.2"
/* Legacy default host (pre-v1.2.2): settings_init() migrates a stored
 * SYSLOG_LEGACY_DEFAULT_HOST to SYSLOG_DEFAULT_HOST on first boot after
 * the update, only when the stored value is exactly the legacy default. */
#define SYSLOG_LEGACY_DEFAULT_HOST "logs.arctosweblabs.gr"
#define SYSLOG_DEFAULT_PORT 5514
#define SYSLOG_DEFAULT_TAG "ESPGrowattDisplay"
/* Default runtime level: INFO (1) — INFO/WARN/ERROR are forwarded by
 * default (via syslog_client_info/debug helpers); DEBUG (0) is available
 * via the SETUP_SYSLOG page. No passwords/PINs/payloads are sent. */
#define SYSLOG_DEFAULT_LEVEL 1

/* Screen / layout geometry. All screen builds derive from these. */
#define SCREEN_W 800
#define SCREEN_H 480
#define HEADER_H 52
#define BODY_H (SCREEN_H - HEADER_H) /* 428 */
#define SIDEBAR_W 136
#define DEVICE_BODY_W (SCREEN_W - SIDEBAR_W) /* 664 */
#define HEADER_BTN_W 48
#define HEADER_BTN_H 44
#define ACTION_H 52
#define KEYBOARD_H 280

/* SOC thresholds (home battery icon only). */
#define BATTERY_SOC_HIGH_PCT 80
#define BATTERY_SOC_LOW_PCT 10
#define BATTERY_SOC_WARN_PCT 20
#define TOAST_DURATION_MS 1800u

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
    SETUP_EDIT,
    SETUP_MAIN,
    SETUP_HOME_COUNT,
    SETUP_SYSLOG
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
    FIELD_PIN,
    FIELD_DEVICE_IP,
    FIELD_SYSLOG_HOST,
    FIELD_SYSLOG_PORT,
    FIELD_SYSLOG_TAG
} field_id_t;

/* cmd_id_t lives in logic.h (pure logic, no LVGL). */
uint32_t now_ms(void);
/* Applies the standard opaque, borderless, non-scrollable background style to an object. */
void style_screen(lv_obj_t *obj);
/* Transparent flex-row action bar: width 100%, height ACTION_H, aligned end. */
lv_obj_t *action_row(lv_obj_t *parent);
/* Creates a label with the given text, font and colour. */
lv_obj_t *label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color);
/* Creates a button with a centred label, rounded corners and no shadow/border. */
lv_obj_t *button(lv_obj_t *parent, const char *text, uint32_t bg, uint32_t fg);
/* Returns the short display label (LIVE/STALE/FAULT/OFFLINE) for a view state. */
const char *state_label(device_view_state_t st);
/* Returns the colour for a view state (green LIVE, amber STALE, red otherwise). */
uint32_t state_color(device_view_state_t st);
/* Formats a wattage into buf, or '-' if the reading is invalid. */
void fmt_watts(char *buf, size_t n, bool valid, float w);
/* Sizes a label to the given width and font line height, truncates long text with a dot, centres it. */
void fit_label(lv_obj_t *lbl, int width);
/* Sets label text only if it differs from the current text (avoids redraw). */
void set_text_if(lv_obj_t *lbl, const char *text);
/* Formats a variadic string into a label via set_text_if. */
void set_fmt_if(lv_obj_t *lbl, const char *fmt, ...);
/* Sets border colour only when it differs from the cached colour. */
void set_border_if(lv_obj_t *obj, uint32_t *cached, uint32_t color);
