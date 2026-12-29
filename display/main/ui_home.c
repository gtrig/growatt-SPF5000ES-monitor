/* Home screen: device cards, battery icon, and refresh. */

#include "ui_home.h"

#include "ui_common.h"
#include "ui_state.h"
#include "ui_flow.h"
#include "model.h"
#include "mqtt_mon.h"
#include "settings.h"
#include "wifi_app.h"
#include "syslog_client.h"

#include <math.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include "lvgl.h"
#include "esp_log.h"

static const char *TAG = "ui_home";

/* Throttle for syslog forwarding of refresh_home diagnostics: at most
 * once per 10 s per device (refresh_home runs on the 400 ms LVGL tick).
 * The ESP_LOGI diagnostic itself is still emitted on every refresh. */
static uint32_t s_last_refresh_syslog_ms[DISPLAY_MAX_DEVICES] = {0};
#define REFRESH_HOME_SYSLOG_THROTTLE_MS 10000u

/* Children of a home card must not intercept the card's click. Generic
 * lv_obj instances are clickable by default, and LVGL hit-tests the deepest
 * child first, so a tap on a label/container returns that child instead of
 * the button. Make every card descendant non-clickable (labels already
 * are) so taps pass through to the card. */
/* Marks an object non-clickable so taps reach the parent card button. */
static void make_non_clickable(lv_obj_t *obj)
{
    lv_obj_set_clickable(obj, false);
}

/* Horizontal movement (px) that distinguishes a swipe from a tap on release.
 * LVGL's gesture_min_distance default is 50 px and a slow drag resets its
 * gesture_sum (velocity < 3 px/step), so a 40 px dominant-horizontal drag
 * is the manual release threshold: well above the 10 px scroll_limit that
 * makes a press "moved", and below the LVGL gesture threshold. */
#define SWIPE_THRESHOLD_PX 40

static bool s_press_active;
static int s_press_x;
static int s_press_y;

/* Forward declarations for the press/release swipe tracking. */
static void home_press(lv_event_t *e);
static void home_release(lv_event_t *e);
static void home_press_lost(lv_event_t *e);
static bool home_page_step(int delta);

/* Page-transition animation: the newly built home body slides in from the
 * side the finger swiped away from and settles at x=0. Short (300 ms,
 * ease-out) so a following swipe is never blocked. */
#define HOME_PAGE_ANIM_DURATION_MS 300
#define HOME_PAGE_ANIM_OFFSET_PX 160

static lv_anim_t s_home_page_anim;

/* lv_anim exec callback: animates the home body's x offset. */
static void home_page_anim_exec(void *obj, int32_t value)
{
    lv_obj_set_x((lv_obj_t *)obj, value);
}

/* Slides the current home body in from +/-HOME_PAGE_ANIM_OFFSET_PX to 0
 * after a page change. delta > 0 (next page) enters from the right;
 * delta < 0 (previous page) enters from the left. The caller passes the
 * raw swipe delta, not the wrapped page difference, so a last->first
 * wrap still slides in from the right (and first->last from the left).
 * early_apply applies the start offset immediately and removes any prior
 * x-animation on the body, so a rapid second swipe never leaves a stale
 * anim on a deleted body. */
static void animate_home_page(int delta)
{
    if (delta == 0 || !home_state.body) return;
    lv_anim_init(&s_home_page_anim);
    lv_anim_set_var(&s_home_page_anim, home_state.body);
    lv_anim_set_exec_cb(&s_home_page_anim, home_page_anim_exec);
    lv_anim_set_values(&s_home_page_anim,
        delta > 0 ? HOME_PAGE_ANIM_OFFSET_PX : -HOME_PAGE_ANIM_OFFSET_PX, 0);
    lv_anim_set_duration(&s_home_page_anim, HOME_PAGE_ANIM_DURATION_MS);
    lv_anim_set_path_cb(&s_home_page_anim, lv_anim_path_ease_out);
    lv_anim_set_early_apply(&s_home_page_anim, true);
    (void)lv_anim_start(&s_home_page_anim);
}

/* Counts enabled devices with a Growatt prefix (shown on the home screen). */
int home_device_count(const display_settings_t *cfg)
{
    int shown = 0;
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        if (cfg->devices[i].enabled && cfg->devices[i].growatt[0]) shown++;
    }
    return shown;
}

/* Creates a clickable device card button (stores it in home_state.cards). */
lv_obj_t *home_card(lv_obj_t *parent, int index, int pad)
{
    lv_obj_t *card = lv_button_create(parent);
    lv_obj_set_style_bg_color(card, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(COL_BORDER), 0);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_shadow_width(card, 0, 0);
    lv_obj_set_style_pad_all(card, pad, 0);
    lv_obj_set_style_pad_row(card, 8, 0);
    /* LVGL climbs gesture_bubble ancestors before dispatching a gesture, and
     * children (and the card itself, as a child of the body) default to
     * gesture_bubble=1. Without disabling it, the gesture event was sent to
     * the screen root, never reaching this card's gesture handlers. Disable
     * it on the card so a gesture targets the card itself; children still
     * bubble to the card. */
    lv_obj_set_gesture_bubble(card, false);
    lv_obj_add_event_cb(card, open_device, LV_EVENT_CLICKED, (void *)(intptr_t)index);
    lv_obj_add_event_cb(card, home_gesture, LV_EVENT_GESTURE_LEFT, NULL);
    lv_obj_add_event_cb(card, home_gesture, LV_EVENT_GESTURE_RIGHT, NULL);
    /* Manual press/release tracking: LVGL gesture is unreliable here
     * (50 px threshold + velocity reset), so record the press point and
     * page on a dominant-horizontal release movement. */
    lv_obj_add_event_cb(card, home_press, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(card, home_release, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(card, home_press_lost, LV_EVENT_PRESS_LOST, NULL);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    home_state.cards[index] = card;
    return card;
}

/* Adds a title row (device name + status badge) to a card. */
void home_title(lv_obj_t *card, int index, const char *name, const lv_font_t *font, int height)
{
    lv_obj_t *top = lv_obj_create(card);
    make_non_clickable(top);
    style_screen(top);
    lv_obj_set_style_bg_opa(top, LV_OPA_TRANSP, 0);
    lv_obj_set_width(top, LV_PCT(100));
    lv_obj_set_height(top, height);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    home_state.name[index] = label(top, name, font, COL_TEXT);
    home_state.badge[index] = label(top, "OFFLINE", &lv_font_montserrat_12, COL_BAD);
}

/* Battery icon: outline with terminal nub, fill bar showing SOC,
 * and the SOC % text centered inside the icon. Sized from the row height:
 * view 1 120 px, views 2/3 104 px (their columns are only 112-119 px wide).
 * The nub protrudes past the right edge of the outline as a terminal, not
 * inside it. Used by home_batt_row() (views 1/2) and home_metrics()
 * (view 3), so the icon logic is defined once. Text colour is set per
 * refresh: dark only when the fill covers the glyphs, light otherwise.
 * Vertical centring: LVGL draws text at the top of the label object, so a
 * label set to the full icon height appears offset up. Set the label height
 * to the font line height and centre the label in the icon instead, so the
 * glyphs are truly centred. */
static void home_batt_icon(lv_obj_t *col, int index, int height)
{
    int icon_w = height >= 108 ? 120 : height >= 100 ? 115 : 104;
    int icon_h = height >= 100 ? 38 : 34;
    int fill_h = icon_h - 8;
    int fill_max = icon_w - 6;
    home_state.batt_fill_max[index] = fill_max;
    lv_obj_t *icon = lv_obj_create(col);
    make_non_clickable(icon);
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
    home_state.batt_icon[index] = icon;
    lv_obj_t *fill = lv_obj_create(icon);
    make_non_clickable(fill);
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
    home_state.batt_fill[index] = fill;
    int nub_h = 18;
    lv_obj_t *nub = lv_obj_create(icon);
    make_non_clickable(nub);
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
    home_state.batt_nub[index] = nub;
    const lv_font_t *soc_font = height >= 100 ? &lv_font_montserrat_16 : &lv_font_montserrat_14;
    home_state.soc[index] = label(icon, "-", soc_font, COL_TEXT);
    lv_obj_set_style_text_font(home_state.soc[index], soc_font, 0);
    lv_obj_set_style_text_align(home_state.soc[index], LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(home_state.soc[index], icon_w);
    lv_obj_set_height(home_state.soc[index], lv_font_get_line_height(soc_font));
    lv_obj_align(home_state.soc[index], LV_ALIGN_CENTER, 0, 0);
    lv_obj_move_foreground(home_state.soc[index]);
}

/* Adds SOLAR/LOAD/BATTERY metrics (view 3 only), including the SOC battery
 * icon with fill and nub via home_batt_icon(). Views 1/2 build their own rows. */
void home_metrics(lv_obj_t *card, int index, const lv_font_t *value_font, int height,
                  const lv_font_t *caption_font)
{
    lv_obj_t *metrics = lv_obj_create(card);
    make_non_clickable(metrics);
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
    lv_obj_t **vals[] = {&home_state.pv[index], &home_state.load[index], &home_state.soc[index]};
    for (int m = 0; m < 3; m++) {
        lv_obj_t *col = lv_obj_create(metrics);
        make_non_clickable(col);
        style_screen(col);
        lv_obj_set_style_bg_opa(col, LV_OPA_TRANSP, 0);
        lv_obj_set_flex_grow(col, 1);
        lv_obj_set_height(col, LV_PCT(100));
        lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
        lv_obj_add_flag(col, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        label(col, caps[m], caption_font, COL_MUTED);
        if (m == 2) {
            home_batt_icon(col, index, height);
        } else {
            *vals[m] = label(col, "-", value_font, colors[m]);
        }
    }
}

/* Geometry and fonts of the three rows shared by views 1 and 2. Both views
 * show the same fields; only the sizes differ. */
typedef struct {
    int current_h;                /* row 1 height; row 2 flex-grows */
    int batt_h;                   /* row 3 height */
    int pad_row;                  /* caption/value gap inside a column */
    uint8_t side_grow, mid_grow;  /* column widths, equal in every row */
    const lv_font_t *caption;
    const lv_font_t *current;     /* row 1 values */
    const lv_font_t *value;       /* row 2, SELF-SUFFICIENCY and ETA values */
    const lv_font_t *batt_pwr;
    const char *today_caps[3];
} home_rows_layout_t;

static const home_rows_layout_t s_rows_single = {
    .current_h = 120, .batt_h = 108, .pad_row = 6, .side_grow = 1, .mid_grow = 1,
    .caption = &lv_font_montserrat_14, .current = &lv_font_montserrat_28,
    .value = &lv_font_montserrat_28, .batt_pwr = &lv_font_montserrat_28,
    .today_caps = {"SOLAR TODAY", "CONSUMPTION TODAY", "GRID TODAY"},
};

/* View 2: the card content is 363 px wide, so columns are 112 / 123 / 112 px.
 * The middle one holds the widest captions (SELF-SUFFICIENCY is 120 px in
 * Montserrat 12). CONSUMPTION TODAY is 142 px, so all three TODAY captions
 * break over two lines, which keeps their values aligned. */
static const home_rows_layout_t s_rows_dual = {
    .current_h = 84, .batt_h = 88, .pad_row = 6, .side_grow = 10, .mid_grow = 11,
    .caption = &lv_font_montserrat_12, .current = &lv_font_montserrat_24,
    .value = &lv_font_montserrat_20, .batt_pwr = &lv_font_montserrat_16,
    .today_caps = {"SOLAR\nTODAY", "CONSUMPTION\nTODAY", "GRID\nTODAY"},
};

/* Views 1/2 row 1 (current W): SOLAR / CONSUMPTION / GRID. Uses pv_w /
 * load_w / ac_in. CONSUMPTION also shows load_pct as a Montserrat 16 sub
 * (`11%`, or `-` when metrics are stale), coloured in refresh_home(). */
static void home_current_row(lv_obj_t *card, int index, const home_rows_layout_t *l)
{
    lv_obj_t *row = lv_obj_create(card);
    make_non_clickable(row);
    style_screen(row);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, l->current_h);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_add_flag(row, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_set_style_pad_column(row, 8, 0);
    const char *caps[3] = {"SOLAR", "CONSUMPTION", "GRID"};
    uint32_t colors[3] = {COL_PV, COL_TEXT, COL_GRID};
    lv_obj_t **vals[3] = {&home_state.pv[index], &home_state.load[index], &home_state.grid[index]};
    for (int m = 0; m < 3; m++) {
        lv_obj_t *col = lv_obj_create(row);
        make_non_clickable(col);
        style_screen(col);
        lv_obj_set_style_bg_opa(col, LV_OPA_TRANSP, 0);
        lv_obj_set_flex_grow(col, m == 1 ? l->mid_grow : l->side_grow);
        lv_obj_set_height(col, LV_PCT(100));
        lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(col, l->pad_row, 0);
        lv_obj_add_flag(col, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        label(col, caps[m], l->caption, COL_MUTED);
        *vals[m] = label(col, "-", l->current, colors[m]);
        lv_obj_set_width(*vals[m], LV_PCT(100));
        lv_label_set_long_mode(*vals[m], LV_LABEL_LONG_WRAP);
        lv_obj_add_flag(*vals[m], LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        if (m == 1) {
            home_state.load_pct[index] = label(col, "-", &lv_font_montserrat_16, COL_MUTED);
            lv_obj_set_width(home_state.load_pct[index], LV_PCT(100));
            lv_label_set_long_mode(home_state.load_pct[index], LV_LABEL_LONG_WRAP);
            lv_obj_add_flag(home_state.load_pct[index], LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        }
    }
}

/* Views 1/2 row 2 (today kWh, flex-grow): SOLAR TODAY / CONSUMPTION TODAY /
 * GRID TODAY. Uses today_kwh / load_today_kwh / grid_today_kwh, displayed
 * as %.1f kWh. */
static void home_today_row(lv_obj_t *card, int index, const home_rows_layout_t *l)
{
    lv_obj_t *row = lv_obj_create(card);
    make_non_clickable(row);
    style_screen(row);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_flex_grow(row, 1);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_add_flag(row, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_set_style_pad_column(row, 8, 0);
    uint32_t colors[3] = {COL_PV, COL_TEXT, COL_GRID};
    lv_obj_t **vals[3] = {&home_state.today[index], &home_state.load_today[index], &home_state.grid_today[index]};
    for (int m = 0; m < 3; m++) {
        lv_obj_t *col = lv_obj_create(row);
        make_non_clickable(col);
        style_screen(col);
        lv_obj_set_style_bg_opa(col, LV_OPA_TRANSP, 0);
        lv_obj_set_flex_grow(col, m == 1 ? l->mid_grow : l->side_grow);
        lv_obj_set_height(col, LV_PCT(100));
        lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(col, l->pad_row, 0);
        lv_obj_add_flag(col, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        label(col, l->today_caps[m], l->caption, COL_MUTED);
        *vals[m] = label(col, "-", l->value, colors[m]);
        lv_obj_set_width(*vals[m], LV_PCT(100));
        lv_label_set_long_mode(*vals[m], LV_LABEL_LONG_WRAP);
        lv_obj_add_flag(*vals[m], LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    }
}

/* Views 1/2 row 3 (battery / self-sufficiency / ETA): BATTERY (SOC icon +
 * power, via home_batt_icon()), SELF-SUFFICIENCY (today_kwh /
 * load_today_kwh * 100, capped 0-100, % in refresh_home()), and ETA
 * (caption ETA FULL / ETA EMPTY / ETA, value 2h 15m or -, via
 * battery_eta_block() in refresh_home()). */
static void home_batt_row(lv_obj_t *card, int index, const home_rows_layout_t *l)
{
    lv_obj_t *row = lv_obj_create(card);
    make_non_clickable(row);
    style_screen(row);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, l->batt_h);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_add_flag(row, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_set_style_pad_column(row, 8, 0);

    lv_obj_t *batt = lv_obj_create(row);
    make_non_clickable(batt);
    style_screen(batt);
    lv_obj_set_style_bg_opa(batt, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_grow(batt, l->side_grow);
    lv_obj_set_height(batt, LV_PCT(100));
    lv_obj_set_flex_flow(batt, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(batt, l->pad_row, 0);
    lv_obj_add_flag(batt, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    label(batt, "BATTERY", l->caption, COL_MUTED);
    home_batt_icon(batt, index, l->batt_h);
    home_state.batt_pwr[index] = label(batt, "-", l->batt_pwr, COL_BATT);
    lv_obj_set_width(home_state.batt_pwr[index], LV_PCT(100));
    lv_label_set_long_mode(home_state.batt_pwr[index], LV_LABEL_LONG_WRAP);
    lv_obj_add_flag(home_state.batt_pwr[index], LV_OBJ_FLAG_OVERFLOW_VISIBLE);

    lv_obj_t *self = lv_obj_create(row);
    make_non_clickable(self);
    style_screen(self);
    lv_obj_set_style_bg_opa(self, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_grow(self, l->mid_grow);
    lv_obj_set_height(self, LV_PCT(100));
    lv_obj_set_flex_flow(self, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(self, l->pad_row, 0);
    lv_obj_add_flag(self, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    label(self, "SELF-SUFFICIENCY", l->caption, COL_MUTED);
    home_state.self_sufficiency[index] = label(self, "-", l->value, COL_TEXT);
    lv_obj_set_width(home_state.self_sufficiency[index], LV_PCT(100));
    lv_label_set_long_mode(home_state.self_sufficiency[index], LV_LABEL_LONG_WRAP);
    lv_obj_add_flag(home_state.self_sufficiency[index], LV_OBJ_FLAG_OVERFLOW_VISIBLE);

    lv_obj_t *eta = lv_obj_create(row);
    make_non_clickable(eta);
    style_screen(eta);
    lv_obj_set_style_bg_opa(eta, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_grow(eta, l->side_grow);
    lv_obj_set_height(eta, LV_PCT(100));
    lv_obj_set_flex_flow(eta, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(eta, l->pad_row, 0);
    lv_obj_add_flag(eta, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    home_state.eta_caption[index] = label(eta, "ETA", l->caption, COL_MUTED);
    home_state.eta[index] = label(eta, "-", l->value, COL_TEXT);
    lv_obj_set_width(home_state.eta[index], LV_PCT(100));
    lv_label_set_long_mode(home_state.eta[index], LV_LABEL_LONG_WRAP);
    lv_obj_add_flag(home_state.eta[index], LV_OBJ_FLAG_OVERFLOW_VISIBLE);
}

/* View 3 extra row: SOLAR TODAY / LOAD TODAY / BATTERY power (36 px,
 * Montserrat 14). Views 1/2 use home_today_row() / home_batt_row() instead.
 * grow selects flex-grow vs fixed height. */
static void home_extra_row(lv_obj_t *card, int index, int height, bool grow,
                           const lv_font_t *caption_font, const lv_font_t *value_font, int pad_row)
{
    lv_obj_t *extra = lv_obj_create(card);
    make_non_clickable(extra);
    style_screen(extra);
    lv_obj_set_style_bg_opa(extra, LV_OPA_TRANSP, 0);
    lv_obj_set_width(extra, LV_PCT(100));
    if (grow) lv_obj_set_flex_grow(extra, 1);
    else lv_obj_set_height(extra, height);
    lv_obj_set_flex_flow(extra, LV_FLEX_FLOW_ROW);
    lv_obj_add_flag(extra, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_set_style_pad_column(extra, 8, 0);
    const char *caps[3] = {"SOLAR TODAY", "LOAD TODAY", "BATTERY"};
    uint32_t colors[3] = {COL_PV, COL_TEXT, COL_BATT};
    lv_obj_t **vals[3] = {&home_state.today[index], &home_state.load_today[index], &home_state.batt_pwr[index]};
    for (int m = 0; m < 3; m++) {
        lv_obj_t *col = lv_obj_create(extra);
        make_non_clickable(col);
        style_screen(col);
        lv_obj_set_style_bg_opa(col, LV_OPA_TRANSP, 0);
        lv_obj_set_flex_grow(col, 1);
        lv_obj_set_height(col, LV_PCT(100));
        lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(col, pad_row, 0);
        lv_obj_add_flag(col, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        label(col, caps[m], caption_font, COL_MUTED);
        *vals[m] = label(col, "-", value_font, colors[m]);
        lv_obj_set_width(*vals[m], LV_PCT(100));
        lv_label_set_long_mode(*vals[m], LV_LABEL_LONG_WRAP);
        lv_obj_add_flag(*vals[m], LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    }
}

/* View 3 health row: AVG CELL / CELL DIFF / MIN / MAX (36 px, Montserrat
 * 14). Views 1/2 have no health row. */
static void home_health_row(lv_obj_t *card, int index, int height, bool grow,
                            const lv_font_t *caption_font, const lv_font_t *value_font,
                            const lv_font_t *minmax_font, int pad_row)
{
    lv_obj_t *health = lv_obj_create(card);
    make_non_clickable(health);
    style_screen(health);
    lv_obj_set_style_bg_opa(health, LV_OPA_TRANSP, 0);
    lv_obj_set_width(health, LV_PCT(100));
    if (grow) lv_obj_set_flex_grow(health, 1);
    else lv_obj_set_height(health, height);
    lv_obj_set_flex_flow(health, LV_FLEX_FLOW_ROW);
    lv_obj_add_flag(health, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_set_style_pad_column(health, 8, 0);
    const char *caps[3] = {"AVG CELL", "CELL DIFF", "MIN / MAX"};
    const lv_font_t *fonts[3] = {value_font, value_font, minmax_font};
    lv_obj_t **vals[3] = {&home_state.avg_cell[index], &home_state.delta[index], &home_state.minmax[index]};
    for (int m = 0; m < 3; m++) {
        lv_obj_t *col = lv_obj_create(health);
        make_non_clickable(col);
        style_screen(col);
        lv_obj_set_style_bg_opa(col, LV_OPA_TRANSP, 0);
        lv_obj_set_flex_grow(col, 1);
        lv_obj_set_height(col, LV_PCT(100));
        lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(col, pad_row, 0);
        lv_obj_add_flag(col, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        label(col, caps[m], caption_font, COL_MUTED);
        *vals[m] = label(col, "-", fonts[m], COL_BATT);
        lv_obj_set_width(*vals[m], LV_PCT(100));
        lv_label_set_long_mode(*vals[m], LV_LABEL_LONG_WRAP);
        lv_obj_add_flag(*vals[m], LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    }
}

/* View 3 flow-story label row (36 px). Views 1/2 have no flow story. */
static void home_flow_row(lv_obj_t *card, int index, int height, const lv_font_t *font)
{
    home_state.flow[index] = label(card, "No inverter data", font, COL_TEXT);
    lv_obj_set_width(home_state.flow[index], LV_PCT(100));
    lv_obj_set_height(home_state.flow[index], height);
    lv_label_set_long_mode(home_state.flow[index], LV_LABEL_LONG_WRAP);
}

/* Adds the full-width inverter-temperature (info) and output/charge/BMS-age
 * (more) lines at the bottom of a view 1/2 card. Heights are fixed so the
 * flex layout cannot squeeze them against the card border. */
static void home_info_rows(lv_obj_t *card, int index, const lv_font_t *more_font,
                           int more_h, lv_label_long_mode_t more_mode)
{
    home_state.info[index] = label(card, "", &lv_font_montserrat_16, COL_TEXT);
    lv_obj_set_width(home_state.info[index], LV_PCT(100));
    lv_obj_set_height(home_state.info[index], 20);
    lv_obj_set_style_min_height(home_state.info[index], 20, 0);
    lv_label_set_long_mode(home_state.info[index], LV_LABEL_LONG_CLIP);
    lv_obj_add_flag(home_state.info[index], LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    home_state.more[index] = label(card, "", more_font, COL_MUTED);
    lv_obj_set_width(home_state.more[index], LV_PCT(100));
    lv_obj_set_height(home_state.more[index], more_h);
    lv_obj_set_style_min_height(home_state.more[index], more_h, 0);
    lv_label_set_long_mode(home_state.more[index], more_mode);
    lv_obj_add_flag(home_state.more[index], LV_OBJ_FLAG_OVERFLOW_VISIBLE);
}

/* Fills a home card for the 1/2/4-device layout (view 1/2/3). Views 1 and 2
 * show the same fields and differ only in sizes. */
void home_fill_card(lv_obj_t *card, int index, const char *name, int view)
{
    if (view == 1) {
        /* Full-page card: 408 px tall (428 px body minus 2 x 10 px padding). */
        lv_obj_set_style_pad_all(card, 12, 0);
        lv_obj_set_style_pad_row(card, 4, 0);
        home_title(card, index, name, &lv_font_montserrat_28, 32);
        home_current_row(card, index, &s_rows_single);
        home_today_row(card, index, &s_rows_single);
        home_batt_row(card, index, &s_rows_single);
        home_info_rows(card, index, &lv_font_montserrat_16, 20, LV_LABEL_LONG_CLIP);
        return;
    }
    if (view == 2) {
        /* Half-width card: 385 x 408 px, 363 x 386 px of content. */
        lv_obj_set_style_pad_all(card, 10, 0);
        lv_obj_set_style_pad_row(card, 8, 0);
        home_title(card, index, name, &lv_font_montserrat_24, 32);
        /* Keep a long name clear of the badge. */
        lv_obj_set_flex_grow(home_state.name[index], 1);
        lv_obj_set_height(home_state.name[index], lv_font_get_line_height(&lv_font_montserrat_24));
        lv_label_set_long_mode(home_state.name[index], LV_LABEL_LONG_DOT);
        lv_obj_set_style_pad_column(lv_obj_get_parent(home_state.name[index]), 8, 0);
        home_current_row(card, index, &s_rows_dual);
        home_today_row(card, index, &s_rows_dual);
        home_batt_row(card, index, &s_rows_dual);
        /* The longest output/charge/BMS-age text needs two lines here. */
        home_info_rows(card, index, &lv_font_montserrat_14, 34, LV_LABEL_LONG_WRAP);
        return;
    }
    /* View 3 (grid): compact card with 36 px extra/flow/health rows,
     * Montserrat 14 values, a 24 px title and a 48 px metrics row. It has no
     * room for the view 1/2 rows or their info/more lines. */
    lv_obj_set_style_pad_all(card, 6, 0);
    lv_obj_set_style_pad_row(card, 4, 0);
    home_title(card, index, name, &lv_font_montserrat_20, 24);
    home_metrics(card, index, &lv_font_montserrat_24, 48, &lv_font_montserrat_12);
    home_extra_row(card, index, 36, false, &lv_font_montserrat_12,
                   &lv_font_montserrat_14, 4);
    home_flow_row(card, index, 36, &lv_font_montserrat_16);
    home_health_row(card, index, 36, false, &lv_font_montserrat_12,
                    &lv_font_montserrat_14, &lv_font_montserrat_14, 4);
}

/* Rebuilds the home body only (header preserved), showing home_state.home_page.
 * Preserves last_soc across rebuilds (clear_home_widgets, not clear_ptrs). */
void rebuild_home_body(void)
{
    if (home_state.body) {
        lv_obj_delete(home_state.body);
        home_state.body = NULL;
    }
    clear_home_widgets();

    display_settings_t *cfg = settings_get();
    int shown = home_device_count(cfg);
    int count = settings_home_count();
    home_state.home_pages = home_page_count(shown, count);
    /* Safety clamp for a stale home_page after a settings/device change;
     * swipe navigation itself wraps via home_page_step(). */
    if (home_state.home_page < 0) home_state.home_page = 0;
    if (home_state.home_pages > 0 && home_state.home_page >= home_state.home_pages)
        home_state.home_page = home_state.home_pages - 1;

    lv_obj_t *body = lv_obj_create(g_ui.root);
    home_state.body = body;
    style_screen(body);
    lv_obj_set_size(body, SCREEN_W, BODY_H);
    lv_obj_align(body, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_pad_all(body, 10, 0);

    if (!shown) {
        lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(body, 12, 0);
        label(body, "No devices yet", &lv_font_montserrat_28, COL_TEXT);
        lv_obj_t *p = label(body, "Add an inverter and its MQTT topic prefixes.", &lv_font_montserrat_16, COL_MUTED);
        lv_obj_set_style_text_align(p, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_t *btn = button(body, "Add a device", COL_ACCENT, COL_DARK_TEXT);
        lv_obj_set_size(btn, 220, ACTION_H);
        lv_obj_add_event_cb(btn, go_devices, LV_EVENT_CLICKED, NULL);
        return;
    }

    /* Collect enabled device slots in config order, then slice by page. */
    int enabled_idx[DISPLAY_MAX_DEVICES];
    int enabled_n = 0;
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        if (cfg->devices[i].enabled && cfg->devices[i].growatt[0])
            enabled_idx[enabled_n++] = i;
    }
    int page_start = home_state.home_page * count;
    int page_count = home_page_count(shown, count) == 0 ? 0 :
        (home_state.home_page + 1) * count <= shown ? count : shown - page_start;
    if (page_count < 0) page_count = 0;
    if (page_start >= shown) page_count = 0;
    int view = home_view_for_page(page_count);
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
    for (int k = page_start; k < page_start + page_count && k < enabled_n; k++) {
        int i = enabled_idx[k];
        lv_obj_t *card = home_card(body, i, view == 1 ? 16 : 12);
        if (view == 1) {
            lv_obj_set_size(card, LV_PCT(100), LV_PCT(100));
        } else if (view == 2) {
            lv_obj_set_grid_cell(card, LV_GRID_ALIGN_STRETCH, slot, 1, LV_GRID_ALIGN_STRETCH, 0, 2);
        } else if (page_count == 3 && slot == 2) {
            lv_obj_set_grid_cell(card, LV_GRID_ALIGN_STRETCH, 0, 2, LV_GRID_ALIGN_STRETCH, 1, 1);
        } else {
            lv_obj_set_grid_cell(card, LV_GRID_ALIGN_STRETCH, slot % 2, 1, LV_GRID_ALIGN_STRETCH, slot / 2, 1);
        }
        home_fill_card(card, i, cfg->devices[i].name, view);
        slot++;
    }
}

/* Builds the home screen: header plus the current home page. */
void build_home(void)
{
    /* Reset any stale device/edit selection when returning home: a previous
     * device or edit slot must not survive into the next device or setup
     * screen. Handlers that open a device or edit a slot set the index
     * before calling show_screen(), so clear_ptrs() must preserve it. */
    g_ui.selected = -1;
    g_ui.edit_slot = -1;
    make_header(g_ui.root, "", true, false);
    home_state.home_page = 0;
    rebuild_home_body();
}

/* Shared page-step: apply delta modulo pages (circular pagination),
 * rebuild the home body, refresh, and suppress the trailing click.
 * Stepping past the last page wraps to page 0 and stepping before
 * page 0 wraps to the last page. delta > 0 goes to the next page,
 * delta < 0 to the previous page. Returns true when a page actually
 * changed. After the rebuild, the new body is animated in from the
 * swipe side using the raw delta (see animate_home_page()), so a wrap
 * keeps its direction. */
static bool home_page_step(int delta)
{
    if (g_ui.screen != SCR_HOME || delta == 0) return false;
    display_settings_t *cfg = settings_get();
    int shown = home_device_count(cfg);
    int pages = home_page_count(shown, settings_home_count());
    if (pages <= 1) return false;
    int next = home_next_page(home_state.home_page, pages, delta);
    if (next == home_state.home_page) return false;
    home_state.home_page = next;
    home_state.swipe_suppress_click = true;
    rebuild_home_body();
    refresh_home();
    animate_home_page(delta);
    return true;
}

/* Tap a header device dot: jump directly to the page containing that
 * device. The user-data is the device slot index (0-3); its enabled-order
 * index maps to a page via enabled_index / settings_home_count(). Does not
 * open the device card. Rebuilds the home body, refreshes (which re-borders
 * the dots for the new page), and slides the new page in from the side it
 * was entered from (positive delta = from the right, negative = from the
 * left), reusing animate_home_page()'s direction rule. */
void home_device_dot_clicked(lv_event_t *e)
{
    if (g_ui.screen != SCR_HOME) return;
    int index = (int)(intptr_t)lv_event_get_user_data(e);
    if (index < 0 || index >= DISPLAY_MAX_DEVICES) return;
    display_settings_t *cfg = settings_get();
    if (!cfg->devices[index].enabled || !cfg->devices[index].growatt[0]) return;
    int count = settings_home_count();
    if (count <= 0) return;
    int enabled_index = 0;
    for (int i = 0; i <= index; i++) {
        if (cfg->devices[i].enabled && cfg->devices[i].growatt[0]) enabled_index++;
    }
    /* enabled_index is now 1-based (count of enabled devices up to slot);
     * the 0-based enabled-order index is enabled_index - 1. */
    int target = (enabled_index - 1) / count;
    int pages = home_page_count(home_device_count(cfg), count);
    if (pages <= 1 || target < 0 || target >= pages || target == home_state.home_page) return;
    int old_page = home_state.home_page;
    home_state.home_page = target;
    rebuild_home_body();
    refresh_home();
    animate_home_page(target > old_page ? 1 : -1);
}

/* Event handler: swipe gesture on a home card -> next/previous page, reversed
 * in v1.1.2: LEFT (finger moves left) -> next page, RIGHT -> previous page.
 * In v1.1.3 home_page_step() wraps circularly, so swiping past the last
 * (or first) page moves to the first (or last) page. Kept as a fast-path
 * fallback; LVGL gesture fires during PRESSING when the accumulated
 * movement exceeds 50 px. home_release() dedupes via
 * swipe_suppress_click, so a gesture and a manual release never double-page. */
void home_gesture(lv_event_t *e)
{
    int code = lv_event_get_code(e);
    if (code == LV_EVENT_GESTURE_LEFT) (void)home_page_step(+1);
    else if (code == LV_EVENT_GESTURE_RIGHT) (void)home_page_step(-1);
}

/* Records the press point and clears any stale suppression from a previous
 * swipe. A stale flag would otherwise block the first tap after a swipe
 * whose LVGL release (and therefore LV_EVENT_CLICKED) was truncated by the
 * rebuild that the gesture handler performed. */
static void home_press_lost(lv_event_t *e)
{
    LV_UNUSED(e);
    /* Finger left the card before release: no swipe is in progress. The
     * next PRESS clears stale suppression, so a tap after a lost press is
     * not swallowed by an old swipe flag. */
    s_press_active = false;
}

static void home_press(lv_event_t *e)
{
    if (g_ui.screen != SCR_HOME) return;
    lv_indev_t *indev = lv_event_get_indev(e);
    if (!indev) return;
    lv_point_t point;
    lv_indev_get_point(indev, &point);
    s_press_x = point.x;
    s_press_y = point.y;
    s_press_active = true;
    home_state.swipe_suppress_click = false;
}

/* On release, page only on a dominant-horizontal movement beyond
 * SWIPE_THRESHOLD_PX, reversed in v1.1.2: a leftward swipe (dx < 0) goes
 * to the next page, a rightward swipe (dx > 0) to the previous page.
 * In v1.1.3 home_page_step() wraps circularly at the ends. A genuine tap
 * (small movement) leaves swipe_suppress_click clear, so the subsequent
 * LV_EVENT_CLICKED opens the device. If a gesture already paged during
 * this press, the flag is set and release does not page again. */
static void home_release(lv_event_t *e)
{
    if (!s_press_active) return;
    s_press_active = false;
    if (g_ui.screen != SCR_HOME) return;
    if (home_state.swipe_suppress_click) return;
    lv_indev_t *indev = lv_event_get_indev(e);
    if (!indev) return;
    lv_point_t point;
    lv_indev_get_point(indev, &point);
    int dx = point.x - s_press_x;
    int dy = point.y - s_press_y;
    if (abs(dx) <= SWIPE_THRESHOLD_PX || abs(dx) <= abs(dy)) return;
    (void)home_page_step(dx < 0 ? +1 : -1);
}

/* Maps an output_config to a short label (SBU/Solar first/Utility first/SUB). */
const char *home_short_output_cfg(int code)
{
    switch (code) {
        case 0: return "SBU";
        case 1: return "Solar first";
        case 2: return "Utility first";
        case 3: return "SUB";
        default: return "Unknown";
    }
}

/* Maps a charge_config to a short label (Solar first/Solar+utility/Only solar). */
const char *home_short_charge_cfg(int code)
{
    switch (code) {
        case 0: return "Solar first";
        case 1: return "Solar+utility";
        case 2: return "Only solar";
        default: return "Unknown";
    }
}

/* Refreshes header icons and every home card from the live model snapshot. */
void refresh_home(void)
{
    /* Header device dots: fill each dot by model_view_state() and border
     * dots whose enabled-order index falls on the current home page. Runs
     * on every 400 ms tick (and after a page change via rebuild/refresh);
     * dots are header objects, so tolerate NULL/unbuilt entries. */
    if (home_state.device_dots_container) {
        display_settings_t *cfg = settings_get();
        int shown = home_device_count(cfg);
        int count = settings_home_count();
        int pages = home_page_count(shown, count);
        home_state.home_pages = pages;
        int page_start = home_state.home_page * count;
        int page_count = pages == 0 ? 0 :
            (home_state.home_page + 1) * count <= shown ? count : shown - page_start;
        if (page_count < 0) page_count = 0;
        if (page_start >= shown) page_count = 0;
        int enabled_index = 0;
        for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
            if (!cfg->devices[i].enabled || !cfg->devices[i].growatt[0]) continue;
            lv_obj_t *dot = home_state.device_dots[i];
            if (!dot) continue;
            bool selected = page_start <= enabled_index && enabled_index < page_start + page_count;
            uint32_t now = now_ms();
            lv_obj_set_style_bg_color(dot, lv_color_hex(state_color(model_view_state(i, now))), 0);
            if (selected) {
                lv_obj_set_style_border_width(dot, 2, 0);
                lv_obj_set_style_border_color(dot, lv_color_hex(COL_TEXT), 0);
            } else {
                lv_obj_set_style_border_width(dot, 0, 0);
            }
            enabled_index++;
        }
    }
    /* Header icons: colour only (no text). COL_OK when connected,
     * COL_BAD when down — the same green/red states as the former pills. */
    if (g_ui.wifi_icon) {
        lv_obj_set_style_text_color(g_ui.wifi_icon, lv_color_hex(wifi_app_connected() ? COL_OK : COL_BAD), 0);
    }
    if (g_ui.mqtt_icon) {
        lv_obj_set_style_text_color(g_ui.mqtt_icon, lv_color_hex(mqtt_mon_connected() ? COL_OK : COL_BAD), 0);
    }
    uint32_t now = now_ms();
    display_settings_t *cfg = settings_get();
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        if (!home_state.cards[i]) continue;
        model_lock();
        device_live_t *live = model_device(i);
        if (!live) {
            model_unlock();
            continue;
        }
        device_live_t snap = *live;
        model_unlock();
        device_view_state_t st = model_view_state(i, now);
        /* Freshness, not just validity: metrics_valid is set on every parse
         * and never cleared, so a stale snapshot would keep showing frozen
         * current/today/LOAD% values while the badge says STALE. Require
         * the 60 s METRICS_STALE_MS window for metric rows (SOC keeps its
         * own last-good retention below). */
        bool metrics_fresh = snap.metrics_valid && (now - snap.metrics_ms <= METRICS_STALE_MS);
        set_text_if(home_state.name[i], cfg->devices[i].name);
        set_text_if(home_state.badge[i], state_label(st));
        lv_obj_set_style_text_color(home_state.badge[i], lv_color_hex(state_color(st)), 0);
        lv_obj_set_style_border_color(home_state.cards[i], lv_color_hex(st == DEV_VIEW_LIVE ? COL_BORDER : state_color(st)), 0);
        if (metrics_fresh) {
            set_fmt_if(home_state.pv[i], "%d W", (int)lroundf(snap.pv_w));
            set_fmt_if(home_state.load[i], "%d W", (int)lroundf(snap.load_w));
            if (home_state.grid[i]) set_fmt_if(home_state.grid[i], "%d W", (int)lroundf(snap.ac_in));
        } else {
            set_text_if(home_state.pv[i], "-");
            set_text_if(home_state.load[i], "-");
            if (home_state.grid[i]) set_text_if(home_state.grid[i], "-");
        }
        bool bms = cfg->devices[i].jk[0] && jk_fresh(&snap, now);
        /* SOC display must wait for the SOC topic itself: other JK messages
         * (current, voltage) make jk_fresh() true without carrying SOC,
         * and would otherwise show a stale/unreceived 0% as live. */
        bool soc_ok = cfg->devices[i].jk[0] && soc_fresh(&snap, now);
        if (soc_ok) {
            int soc_pct = (int)lroundf(snap.soc);
            if (soc_pct < 0) soc_pct = 0;
            if (soc_pct > 100) soc_pct = 100;
            home_state.last_soc[i] = soc_pct;
            home_state.last_soc_valid[i] = true;
            set_fmt_if(home_state.soc[i], "%d%%", soc_pct);
            /* Dark text only when the fill covers the glyphs (>=80%); light
             * text reads over the transparent icon at low SOC. */
            lv_obj_set_style_text_color(home_state.soc[i],
                lv_color_hex(soc_pct >= BATTERY_SOC_HIGH_PCT ? COL_DARK_TEXT : COL_TEXT), 0);
            if (home_state.batt_icon[i]) {
                lv_obj_set_style_border_color(home_state.batt_icon[i],
                    lv_color_hex(COL_TEXT), 0);
            }
            if (home_state.batt_fill[i]) {
                lv_obj_set_width(home_state.batt_fill[i],
                    soc_pct * home_state.batt_fill_max[i] / 100);
                lv_obj_set_style_bg_color(home_state.batt_fill[i],
                    lv_color_hex(soc_pct <= BATTERY_SOC_LOW_PCT ? COL_BAD :
                                  soc_pct <= BATTERY_SOC_WARN_PCT ? COL_WARN : COL_BATT_FILL), 0);
            }
            if (home_state.batt_nub[i]) {
                lv_obj_set_style_bg_color(home_state.batt_nub[i],
                    lv_color_hex(battery_is_charging(&snap) ? COL_OK :
                                  battery_is_discharging(&snap) ? COL_BAD : COL_BATT_FILL), 0);
            }
        } else if (cfg->devices[i].jk[0] && home_state.last_soc_valid[i]) {
            /* Stale BMS: retain the last good SOC, greyed, instead of
             * masquerading as 0% / "-". */
            set_fmt_if(home_state.soc[i], "%d%%", home_state.last_soc[i]);
            /* Muted text on muted fill is invisible at high SOC: reuse the
             * live rule — dark text when the fill covers the glyphs. */
            lv_obj_set_style_text_color(home_state.soc[i],
                lv_color_hex(home_state.last_soc[i] >= BATTERY_SOC_HIGH_PCT ? COL_DARK_TEXT : COL_MUTED), 0);
            if (home_state.batt_icon[i]) {
                lv_obj_set_style_border_color(home_state.batt_icon[i],
                    lv_color_hex(COL_MUTED), 0);
            }
            if (home_state.batt_fill[i]) {
                lv_obj_set_width(home_state.batt_fill[i],
                    home_state.last_soc[i] * home_state.batt_fill_max[i] / 100);
                lv_obj_set_style_bg_color(home_state.batt_fill[i],
                    lv_color_hex(COL_MUTED), 0);
            }
            if (home_state.batt_nub[i]) {
                lv_obj_set_style_bg_color(home_state.batt_nub[i],
                    lv_color_hex(COL_MUTED), 0);
            }
        } else {
            set_text_if(home_state.soc[i], "-");
            lv_obj_set_style_text_color(home_state.soc[i],
                lv_color_hex(COL_TEXT), 0);
            if (home_state.batt_icon[i]) {
                lv_obj_set_style_border_color(home_state.batt_icon[i],
                    lv_color_hex(COL_MUTED), 0);
            }
            if (home_state.batt_fill[i]) {
                lv_obj_set_width(home_state.batt_fill[i], 0);
                lv_obj_set_style_bg_color(home_state.batt_fill[i],
                    lv_color_hex(COL_MUTED), 0);
            }
            if (home_state.batt_nub[i]) {
                lv_obj_set_style_bg_color(home_state.batt_nub[i],
                    lv_color_hex(COL_MUTED), 0);
            }
        }
        /* ETA block (views 1/2): battery_time_estimate_text() applies the
         * MQTT/estimate_valid freshness gate, the last good estimate is
         * retained when it goes stale, and battery_eta_block() splits the
         * result into caption and value. */
        {
            char estimate_buf[32] = "—";
            device_live_t estimate_snap = snap;
            bool estimate_shown = false;
            battery_time_estimate_text(&estimate_snap, now, estimate_buf, sizeof(estimate_buf));
            if (strcmp(estimate_buf, "—") != 0) {
                home_state.last_time_to_full_h[i] = snap.time_to_full_h;
                home_state.last_time_to_empty_h[i] = snap.time_to_empty_h;
                home_state.last_estimate_valid[i] = true;
                home_state.last_estimate_ms[i] = snap.estimate_ms;
                estimate_shown = true;
            } else if (home_state.last_estimate_valid[i]) {
                /* Stale BMS: retain the last good estimate (like last_soc)
                 * instead of masquerading as "—" / voltage. */
                estimate_snap.time_to_full_h = home_state.last_time_to_full_h[i];
                estimate_snap.time_to_empty_h = home_state.last_time_to_empty_h[i];
                estimate_snap.estimate_valid = true;
                estimate_snap.estimate_ms = now;
                battery_time_estimate_text(&estimate_snap, now, estimate_buf, sizeof(estimate_buf));
                estimate_shown = strcmp(estimate_buf, "—") != 0;
            }
            if (home_state.eta[i]) {
                char eta_cap[16];
                char eta_val[16];
                const device_live_t *eta_src = estimate_shown ? &estimate_snap : &snap;
                battery_eta_block(eta_src, now, eta_cap, sizeof(eta_cap), eta_val, sizeof(eta_val));
                if (!estimate_shown) {
                    snprintf(eta_val, sizeof(eta_val), "-");
                }
                set_text_if(home_state.eta_caption[i], eta_cap);
                set_text_if(home_state.eta[i], eta_val);
                lv_obj_set_style_text_color(home_state.eta[i],
                    lv_color_hex(estimate_shown ? COL_TEXT : COL_MUTED), 0);
            }
        }
        if (home_state.today[i]) {
            if (metrics_fresh) set_fmt_if(home_state.today[i], "%.1f kWh", snap.today_kwh);
            else set_text_if(home_state.today[i], "-");
        }
        if (home_state.load_today[i]) {
            if (metrics_fresh) set_fmt_if(home_state.load_today[i], "%.1f kWh", snap.load_today_kwh);
            else set_text_if(home_state.load_today[i], "-");
        }
        if (home_state.grid_today[i]) {
            if (metrics_fresh) set_fmt_if(home_state.grid_today[i], "%.1f kWh", snap.grid_today_kwh);
            else set_text_if(home_state.grid_today[i], "-");
        }
        /* Diagnostic: log the snapshot refresh_home() is about to render for
         * SELF-SUFFICIENCY / load %, so a 7%/7% display can be traced to the
         * snapshot (metrics_fresh, snap values, computed ss) rather than
         * a set_text_if() / widget mix-up. */
        if (home_state.self_sufficiency[i] || home_state.load_pct[i]) {
            float ss_diag = (metrics_fresh && snap.load_today_kwh > 0)
                ? snap.today_kwh / snap.load_today_kwh * 100.0f : -1.0f;
            if (ss_diag > -1.0f && ss_diag < 0) ss_diag = 0;
            if (ss_diag > 100) ss_diag = 100;
            ESP_LOGI(TAG, "refresh_home[%d]: metrics_fresh=%d load_pct=%.1f today=%.1f load_today=%.1f ss=%d%% metrics_ms=%" PRIu32,
                     i, (int)metrics_fresh, snap.load_pct, snap.today_kwh, snap.load_today_kwh,
                     (int)lroundf(ss_diag), snap.metrics_ms);
            if (now_ms() - s_last_refresh_syslog_ms[i] >= REFRESH_HOME_SYSLOG_THROTTLE_MS) {
                s_last_refresh_syslog_ms[i] = now_ms();
                syslog_client_info("refresh_home[%d]: metrics_fresh=%d load_pct=%.1f today=%.1f load_today=%.1f ss=%d%% metrics_ms=%" PRIu32,
                                   i, (int)metrics_fresh, snap.load_pct, snap.today_kwh, snap.load_today_kwh,
                                   (int)lroundf(ss_diag), snap.metrics_ms);
            }
        }
        if (home_state.self_sufficiency[i]) {
            if (metrics_fresh && snap.load_today_kwh > 0) {
                float ss = snap.today_kwh / snap.load_today_kwh * 100.0f;
                if (ss < 0) ss = 0;
                if (ss > 100) ss = 100;
                set_fmt_if(home_state.self_sufficiency[i], "%d%%", (int)lroundf(ss));
                lv_obj_set_style_text_color(home_state.self_sufficiency[i], lv_color_hex(COL_TEXT), 0);
            } else {
                set_text_if(home_state.self_sufficiency[i], "-");
                lv_obj_set_style_text_color(home_state.self_sufficiency[i], lv_color_hex(COL_MUTED), 0);
            }
        }
        if (home_state.load_pct[i]) {
            if (metrics_fresh) {
                set_fmt_if(home_state.load_pct[i], "%d%%", (int)lroundf(snap.load_pct));
                lv_obj_set_style_text_color(home_state.load_pct[i],
                    lv_color_hex(snap.load_pct < 20 ? COL_GRID :
                                  snap.load_pct <= 80 ? COL_OK : COL_BAD), 0);
            } else {
                set_text_if(home_state.load_pct[i], "-");
                lv_obj_set_style_text_color(home_state.load_pct[i], lv_color_hex(COL_MUTED), 0);
            }
        }
        /* v1.1.4: grid_w/inv_out/energy_total (detail row) removed from view 1,
        * so their refresh blocks are gone. */
        if (home_state.batt_pwr[i]) {
            if (!bms) {
                set_text_if(home_state.batt_pwr[i], cfg->devices[i].jk[0] ? "BMS stale" : "No BMS");
                lv_obj_set_style_text_color(home_state.batt_pwr[i], lv_color_hex(COL_MUTED), 0);
            } else {
                /* Short codes fit the narrow BATTERY column: "2738 W charging" clipped to "2738 W ch:".
                 * Derive from current sign when the flags conflict. */
                const char *mode = battery_is_charging(&snap) ? "CHG" :
                                   battery_is_discharging(&snap) ? "DIS" : "IDLE";
                set_fmt_if(home_state.batt_pwr[i], "%d W  %s", (int)lroundf(fabsf(snap.batt_w)), mode);
                lv_obj_set_style_text_color(home_state.batt_pwr[i],
                    lv_color_hex(battery_is_charging(&snap) ? COL_OK :
                                  battery_is_discharging(&snap) ? COL_BAD : COL_BATT), 0);
            }
        }
        /* Flow story and battery-health row exist in view 3 only. */
        if (home_state.flow[i]) {
            flow_info_t f = flows_for(cfg->devices[i].jk[0] != '\0', st, &snap, now);
            set_text_if(home_state.flow[i], f.story);
            lv_obj_set_style_text_color(home_state.flow[i], lv_color_hex(state_color(st)), 0);
        }
        if (home_state.avg_cell[i]) {
            if (bms && snap.avg_cell > 0) set_fmt_if(home_state.avg_cell[i], "%.3f V", snap.avg_cell);
            else if (!bms) set_text_if(home_state.avg_cell[i], cfg->devices[i].jk[0] ? "BMS stale" : "No BMS");
            else set_text_if(home_state.avg_cell[i], "-");
        }
        if (home_state.delta[i]) {
            if (bms && snap.delta > 0) set_fmt_if(home_state.delta[i], "%.3f V", snap.delta);
            else if (!bms) set_text_if(home_state.delta[i], cfg->devices[i].jk[0] ? "BMS stale" : "No BMS");
            else set_text_if(home_state.delta[i], "-");
        }
        if (home_state.minmax[i]) {
            if (bms && snap.min_cell > 0 && snap.max_cell > 0)
                set_fmt_if(home_state.minmax[i], "%.3f / %.3f V", snap.min_cell, snap.max_cell);
            else if (!bms) set_text_if(home_state.minmax[i], cfg->devices[i].jk[0] ? "BMS stale" : "No BMS");
            else set_text_if(home_state.minmax[i], "-");
        }
        if (home_state.info[i]) {
            if (!metrics_fresh) set_text_if(home_state.info[i], "Waiting for inverter data");
            else set_fmt_if(home_state.info[i], "Inverter %.1f °C", snap.inv_temp);
        }
        if (home_state.more[i]) {
            if (!metrics_fresh) set_text_if(home_state.more[i], "");
            else if (cfg->devices[i].jk[0] && snap.jk_seen) {
                set_fmt_if(home_state.more[i], "Output %s | Charge %s | BMS %lus ago",
                                      home_short_output_cfg(snap.output_config), home_short_charge_cfg(snap.charge_config),
                                      (unsigned long)((now - snap.jk_ms) / 1000));
            } else {
                set_fmt_if(home_state.more[i], "Output %s | Charge %s",
                                      home_short_output_cfg(snap.output_config), home_short_charge_cfg(snap.charge_config));
            }
        }
    }
}
