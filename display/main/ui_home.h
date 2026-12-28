#pragma once

#include "ui_common.h"
#include "ui_state.h"
#include "ui_flow.h"
#include "model.h"
#include "settings.h"
#include "lvgl.h"

/* Home screen: device cards (1/2/4 layouts), battery icon, and refresh. */

/* Counts enabled devices with a Growatt prefix (shown on the home screen). */
int home_device_count(const display_settings_t *cfg);
/* Creates a clickable device card button (stores it in home_state.cards). */
lv_obj_t *home_card(lv_obj_t *parent, int index, int pad);
/* Adds a title row (device name + status badge) to a card. height is the
 * title container height (32 for views 1/2, 24 for the compact view 3 grid). */
void home_title(lv_obj_t *card, int index, const char *name, const lv_font_t *font, int height);
/* Adds SOLAR/LOAD/BATTERY metrics (views 2/3 only; view 1 builds its own
 * SOLAR/CONSUMPTION/GRID, TODAY, and BATTERY/SELF-SUFFICIENCY/LOAD% rows),
 * including the SOC battery icon with fill and nub.
 * caption_font/sub_font let view 1 use larger caption/sub fonts (v1.1.5) while
 * views 2/3 keep Montserrat 12/14. The battery icon creation is factored
 * into a helper reused by home_metrics() and view 1's BATTERY row. */
void home_metrics(lv_obj_t *card, int index, const lv_font_t *value_font, bool with_sub, int height,
                  const lv_font_t *caption_font, const lv_font_t *sub_font);
/* Fills a home card for the 1/2/4-device layout (view 1/2/3). View 3 is
 * the compact 204 px grid: extra/flow/health rows (36 px, Montserrat 14
 * values), a 24 px title and a 48 px metrics row, with no info/more/note
 * tail (the 204 px row cannot fit view 2's 52/56 px rows). */
void home_fill_card(lv_obj_t *card, int index, const char *name, int view);
/* Builds the home screen: header plus 1/2/4 device cards, or a no-devices placeholder. */
void build_home(void);
/* Rebuilds the home body only (header preserved), showing home_state.home_page. */
void rebuild_home_body(void);
/* Event handler: swipe gesture on a home card -> next/previous page, reversed
 * in v1.1.2 (left swipe -> next page, right swipe -> previous page). In
 * v1.1.3 home_page_step() wraps circularly at the ends (last -> first,
 * first -> last). The card disables gesture bubbling so the gesture
 * reaches the card itself, and manual PRESS/RELEASE tracking pages on a
 * dominant-horizontal movement beyond 40 px, distinguishing swipes from
 * taps. See home_card(). */
void home_gesture(lv_event_t *e);
/* Maps an output_config to a short label (SBU/Solar first/Utility first/SUB). */
const char *home_short_output_cfg(int code);
/* Maps a charge_config to a short label (Solar first/Solar+utility/Only solar). */
const char *home_short_charge_cfg(int code);
/* Refreshes header icons and every home card from the live model snapshot. */
void refresh_home(void);
/* Event handler: tap a home header device dot -> jump to the page containing
 * that device (does not open the device card). */
void home_device_dot_clicked(lv_event_t *e);

/* Shared header/navigation helpers used by build_home() and ui.c. */
lv_obj_t *make_header(lv_obj_t *parent, const char *title, bool home, bool device);
/* Event handler: select a device card and open its Overview tab. */
void open_device(lv_event_t *e);
/* Event handler: switch the setup screen to the device list. */
void go_devices(lv_event_t *e);
