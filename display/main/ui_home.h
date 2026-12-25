#pragma once

#include "ui_common.h"
#include "ui_state.h"
#include "ui_flow.h"
#include "model.h"
#include "settings.h"
#include "lvgl.h"

/* Home screen: device cards (1/2/4 layouts), battery icon, and refresh. */

int home_device_count(const display_settings_t *cfg);
lv_obj_t *home_card(lv_obj_t *parent, int index, int pad);
void home_title(lv_obj_t *card, int index, const char *name, const lv_font_t *font);
void home_metrics(lv_obj_t *card, int index, const lv_font_t *value_font, bool with_sub, int height);
void home_fill_card(lv_obj_t *card, int index, const char *name, int view);
void build_home(void);
const char *home_short_output_cfg(int code);
const char *home_short_charge_cfg(int code);
void refresh_home(void);

/* Shared header/navigation helpers used by build_home() and ui.c. */
lv_obj_t *make_header(lv_obj_t *parent, const char *title, bool home, bool device);
void open_device(lv_event_t *e);
void go_devices(lv_event_t *e);
