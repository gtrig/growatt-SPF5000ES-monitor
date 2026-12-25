#pragma once

#include "lvgl.h"
#include "model.h"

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

uint32_t now_ms(void);
void style_screen(lv_obj_t *obj);
lv_obj_t *label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color);
lv_obj_t *button(lv_obj_t *parent, const char *text, uint32_t bg, uint32_t fg);
const char *state_label(device_view_state_t st);
uint32_t state_color(device_view_state_t st);
bool jk_fresh(const device_live_t *d, uint32_t now);
void fmt_watts(char *buf, size_t n, bool valid, float w);
void fit_label(lv_obj_t *lbl, int width);
void set_text_if(lv_obj_t *lbl, const char *text);
void set_fmt_if(lv_obj_t *lbl, const char *fmt, ...);
void set_border_if(lv_obj_t *obj, uint32_t *cached, uint32_t color);
bool battery_is_charging(const device_live_t *d);
bool battery_is_discharging(const device_live_t *d);
