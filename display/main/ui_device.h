#pragma once

#include "ui_common.h"
#include "ui_state.h"
#include "ui_flow.h"
#include "ui_home.h"
#include "model.h"
#include "settings.h"
#include "lvgl.h"

/* Device detail screens: Inverter, Battery, Controls tabs, dialog, refresh. */

lv_obj_t *kv_row(lv_obj_t *parent, const char *key, lv_obj_t **value);
lv_obj_t *panel(lv_obj_t *parent, const char *title);
void build_inverter(void);
void build_battery(void);
bool cmd_uses_jk(cmd_id_t cmd);
bool cmd_is_strong(cmd_id_t cmd);
const char *cmd_leaf(cmd_id_t cmd);
const char *cmd_word(cmd_id_t cmd);
const char *cmd_title(cmd_id_t cmd);
void ask_cmd_id(cmd_id_t cmd);
void ask_cmd(lv_event_t *e);
void ask_bms(lv_event_t *e);
void dialog_cancel(lv_event_t *e);
void dialog_ok(lv_event_t *e);
void build_controls(void);
void select_tab(lv_event_t *e);
void build_device(void);
void refresh_device(void);

/* Navigation shared with ui.c. */
void show_screen(screen_id_t id);
