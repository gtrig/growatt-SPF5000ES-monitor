#pragma once

#include "ui_common.h"
#include "ui_state.h"
#include "ui_home.h"
#include "ui_device.h"
#include "model.h"
#include "settings.h"
#include "lvgl.h"

/* Setup / entry screens: welcome, Wi-Fi, broker, device list, edit, keyboard entry. */

/* Builds the first-boot welcome screen with a Start setup button. */
void build_welcome(void);
/* Maps a field_id to its human-readable label. */
const char *field_label(field_id_t field);
/* Event handler: open the entry/keyboard screen for the given field. */
void open_field(lv_event_t *e);
/* Returns the storage buffer (and length) for a field's value. */
char *field_buf(field_id_t field, size_t *len);
/* Event handler: commit the keyboard entry (port as int, others as string) and return to setup. */
void entry_done(lv_event_t *e);
/* Builds the entry/keyboard screen for the currently selected field. */
void build_entry(void);
/* Event handler: select a scanned Wi-Fi network for joining. */
void choose_ssid(lv_event_t *e);
/* Event handler: join the selected Wi-Fi network with the entered password. */
void join_wifi(lv_event_t *e);
/* Event handler: skip Wi-Fi (first setup) or return to the Settings landing page (edit mode). */
void skip_wifi(lv_event_t *e);
/* Event handler: navigate between setup pages (Wi-Fi/MQTT/devices). */
void setup_nav(lv_event_t *e);
/* Event handler: re-scan for Wi-Fi networks. */
void rescan_wifi(lv_event_t *e);
/* Event handler: save MQTT broker settings. */
void save_broker(lv_event_t *e);
/* Event handler: toggle TLS for the MQTT broker. */
void toggle_tls(lv_event_t *e);
/* Event handler: edit a device slot's fields. */
void edit_slot(lv_event_t *e);
/* Returns the first free device slot (name and growatt empty), or -1. */
int free_slot(void);
/* Event handler: add a new device. */
void add_device(lv_event_t *e);
/* Event handler: enable/disable a device. */
void toggle_enable(lv_event_t *e);
/* Event handler: save a device's settings. */
void save_device(lv_event_t *e);
/* Event handler: delete a device. */
void delete_device(lv_event_t *e);
/* Creates a labelled field button in the setup list. */
lv_obj_t *field_btn(lv_obj_t *parent, const char *caption, const char *value, field_id_t field);
/* Event handler: choose a home display count (1, 2, or 4) and save it. */
void set_home_count(lv_event_t *e);
/* Builds the setup screen for the current setup_id (Wi-Fi/MQTT/devices/edit). */
void build_setup(void);
/* Builds the post-setup Settings landing page: current Wi-Fi, broker, and devices summary. */
void build_settings_main(void);
