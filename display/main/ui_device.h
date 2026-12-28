#pragma once

#include "ui_common.h"
#include "ui_state.h"
#include "ui_flow.h"
#include "ui_home.h"
#include "model.h"
#include "settings.h"
#include "lvgl.h"

/* Device detail screens: Inverter, Battery, Controls tabs, dialog, refresh. */

/* Creates a key/value row inside a panel and stores the value label pointer. */
lv_obj_t *kv_row(lv_obj_t *parent, const char *key, lv_obj_t **value);
/* Creates a bordered, rounded panel (optionally titled) in a parent. */
lv_obj_t *panel(lv_obj_t *parent, const char *title);
/* Builds the Inverter tab (output, energy, heat, priority) or an offline placeholder. */
void build_inverter(void);
/* Builds the Battery tab (SOC, pack, cells, MOSFETs) or a no-BMS/offline placeholder. */
void build_battery(void);
/* Returns whether the command targets a JK-BMS device. */
bool cmd_uses_jk(cmd_id_t cmd);
/* Returns whether the command is a strong/irreversible action. */
bool cmd_is_strong(cmd_id_t cmd);
/* Returns the MQTT leaf for the command (default "reset"). */
const char *cmd_leaf(cmd_id_t cmd);
/* Returns the command word for the payload (default "reset"). */
const char *cmd_word(cmd_id_t cmd);
/* Returns the confirmation-dialog title for the command. */
const char *cmd_title(cmd_id_t cmd);
/* Asks before sending a command: requires a PIN, then shows the confirmation dialog. */
void ask_cmd_id(cmd_id_t cmd);
/* Event handler: ask_cmd_id for a command from the Controls grid. */
void ask_cmd(lv_event_t *e);
/* Event handler: toggles a BMS switch (charge/discharge/emergency), toasting if state unseen. */
void ask_bms(lv_event_t *e);
/* Event handler: dismiss the confirmation dialog. */
void dialog_cancel(lv_event_t *e);
/* Event handler: send the pending command via MQTT (JK or Growatt) and toast the result. */
void dialog_ok(lv_event_t *e);
/* Builds the Controls tab (device info + 6 command buttons). */
void build_controls(void);
/* Event handler: start an ICMP ping for the selected device. */
void ask_ping(lv_event_t *e);
/* Event handler: ask for confirmation before restarting via TCP 1234. */
void ask_restart(lv_event_t *e);
/* Event handler: switch the device tab and rebuild the device screen. */
void select_tab(lv_event_t *e);
/* Builds the device screen: header, tab body, right sidebar tabs, toast and confirmation dialog. */
void build_device(void);
/* Refreshes the device screen from the live model snapshot (badge, tabs, flow). */
void refresh_device(void);

/* Navigation shared with ui.c. */
void show_screen(screen_id_t id);
