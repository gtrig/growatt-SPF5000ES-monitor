/* Shared LVGL helpers: time, styles, labels/buttons, and guarded text updates. */

#include "ui_common.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_timer.h"

/* Returns the current time in milliseconds (esp_timer). */
uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

/* Applies the standard opaque, borderless, non-scrollable background style to an object. */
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

/* Creates a transparent flex-row action bar, width 100% and height ACTION_H, items aligned end. */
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

/* Creates a label with the given text, font and colour. */
lv_obj_t *label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *lbl = lv_label_create(parent);
    lv_label_set_text(lbl, text);
    lv_obj_set_style_text_font(lbl, font, 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(color), 0);
    return lbl;
}

/* Creates a button with a centred label, rounded corners and no shadow/border. */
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

/* Returns the short display label (LIVE/STALE/FAULT/OFFLINE) for a view state. */
const char *state_label(device_view_state_t st)
{
    switch (st) {
        case DEV_VIEW_LIVE: return "LIVE";
        case DEV_VIEW_STALE: return "STALE";
        case DEV_VIEW_FAULT: return "FAULT";
        default: return "OFFLINE";
    }
}

/* Returns the colour for a view state (green LIVE, amber STALE, red otherwise). */
uint32_t state_color(device_view_state_t st)
{
    switch (st) {
        case DEV_VIEW_LIVE: return COL_OK;
        case DEV_VIEW_STALE: return COL_WARN;
        default: return COL_BAD;
    }
}

/* Formats a wattage into buf, or '-' if the reading is invalid. */
void fmt_watts(char *buf, size_t n, bool valid, float w)
{
    if (!valid) snprintf(buf, n, "-");
    else snprintf(buf, n, "%d", (int)lroundf(w));
}

/* Sizes a label to the given width and font line height, truncates long text with a dot, centres it. */
void fit_label(lv_obj_t *lbl, int width)
{
    const lv_font_t *font = lv_obj_get_style_text_font(lbl, LV_PART_MAIN);
    lv_obj_set_width(lbl, width);
    lv_obj_set_height(lbl, lv_font_get_line_height(font));
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
}

/* Sets label text only if it differs from the current text (avoids redraw). */
void set_text_if(lv_obj_t *lbl, const char *text)
{
    if (!lbl || !text) return;
    const char *cur = lv_label_get_text(lbl);
    if (cur && strcmp(cur, text) == 0) return;
    lv_label_set_text(lbl, text);
}

/* Formats a variadic string into a label via set_text_if. */
void set_fmt_if(lv_obj_t *lbl, const char *fmt, ...)
{
    char buf[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    set_text_if(lbl, buf);
}

/* Sets border colour only when it differs from the cached colour. */
void set_border_if(lv_obj_t *obj, uint32_t *cached, uint32_t color)
{
    if (!obj || *cached == color) return;
    lv_obj_set_style_border_color(obj, lv_color_hex(color), 0);
    *cached = color;
}

/* battery_is_* / jk_fresh live in logic.c — see logic.h. */
