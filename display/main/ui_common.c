#include "ui_common.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_timer.h"

uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

void style_screen(lv_obj_t *obj)
{
    lv_obj_set_style_bg_color(obj, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(COL_TEXT), 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
}

lv_obj_t *action_row(lv_obj_t *parent)
{
    lv_obj_t *row = lv_obj_create(parent);
    style_screen(row);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, ACTION_H);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 8, 0);
    return row;
}

lv_obj_t *label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *lbl = lv_label_create(parent);
    lv_label_set_text(lbl, text);
    lv_obj_set_style_text_font(lbl, font, 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(color), 0);
    return lbl;
}

lv_obj_t *button(lv_obj_t *parent, const char *text, uint32_t bg, uint32_t fg)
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

const char *state_label(device_view_state_t st)
{
    switch (st) {
        case DEV_VIEW_LIVE: return "LIVE";
        case DEV_VIEW_STALE: return "STALE";
        case DEV_VIEW_FAULT: return "FAULT";
        default: return "OFFLINE";
    }
}

uint32_t state_color(device_view_state_t st)
{
    switch (st) {
        case DEV_VIEW_LIVE: return COL_OK;
        case DEV_VIEW_STALE: return COL_WARN;
        default: return COL_BAD;
    }
}

bool jk_fresh(const device_live_t *d, uint32_t now)
{
    return d->jk_seen && (now - d->jk_ms) <= JK_FRESH_MS;
}

void fmt_watts(char *buf, size_t n, bool valid, float w)
{
    if (!valid) snprintf(buf, n, "-");
    else snprintf(buf, n, "%d", (int)lroundf(w));
}

void fit_label(lv_obj_t *lbl, int width)
{
    const lv_font_t *font = lv_obj_get_style_text_font(lbl, LV_PART_MAIN);
    lv_obj_set_width(lbl, width);
    lv_obj_set_height(lbl, lv_font_get_line_height(font));
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
}

void set_text_if(lv_obj_t *lbl, const char *text)
{
    if (!lbl || !text) return;
    const char *cur = lv_label_get_text(lbl);
    if (cur && strcmp(cur, text) == 0) return;
    lv_label_set_text(lbl, text);
}

void set_fmt_if(lv_obj_t *lbl, const char *fmt, ...)
{
    char buf[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    set_text_if(lbl, buf);
}

void set_border_if(lv_obj_t *obj, uint32_t *cached, uint32_t color)
{
    if (!obj || *cached == color) return;
    lv_obj_set_style_border_color(obj, lv_color_hex(color), 0);
    *cached = color;
}

/* Derive charging/discharging from the battery current sign (positive =
 * charging, negative = discharging), falling back to the MOSFET flags
 * when the current is near zero. The flags alone can conflict (e.g.
 * a -4.1 A reading while the charge MOSFET flag is ON) and report CHG
 * while the battery is actually discharging. */
bool battery_is_charging(const device_live_t *d)
{
    if (fabsf(d->batt_a) > BATTERY_CURRENT_THRESHOLD_A) return d->batt_a > 0.0f;
    return d->charging;
}

bool battery_is_discharging(const device_live_t *d)
{
    if (fabsf(d->batt_a) > BATTERY_CURRENT_THRESHOLD_A) return d->batt_a < 0.0f;
    return d->discharging;
}
