#pragma once

#include "ui_common.h"
#include "ui_state.h"
#include "ui_home.h"
#include "ui_device.h"
#include "model.h"
#include "settings.h"
#include "lvgl.h"

/* Setup / entry screens: welcome, Wi-Fi, broker, device list, edit, keyboard entry. */

void build_welcome(void);
const char *field_label(field_id_t field);
void open_field(lv_event_t *e);
char *field_buf(field_id_t field, size_t *len);
void entry_done(lv_event_t *e);
void build_entry(void);
void choose_ssid(lv_event_t *e);
void join_wifi(lv_event_t *e);
void setup_nav(lv_event_t *e);
void rescan_wifi(lv_event_t *e);
void save_broker(lv_event_t *e);
void toggle_tls(lv_event_t *e);
void edit_slot(lv_event_t *e);
int free_slot(void);
void add_device(lv_event_t *e);
void toggle_enable(lv_event_t *e);
void save_device(lv_event_t *e);
void delete_device(lv_event_t *e);
lv_obj_t *field_btn(lv_obj_t *parent, const char *caption, const char *value, field_id_t field);
void build_setup(void);
