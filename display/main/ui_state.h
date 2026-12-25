#pragma once

#include "ui_common.h"
#include "settings.h"
#include "lvgl.h"

/* Shared UI state. All widget pointers and scalar state live here;
 * screen code includes this header and accesses the externs directly.
 * clear_ptrs() resets every pointer and cached value for a new screen. */

extern lv_obj_t *s_root;
extern screen_id_t s_screen;
extern setup_id_t s_setup;
extern tab_id_t s_tab;
extern field_id_t s_field;
extern int s_selected;
extern int s_edit_slot;
extern bool s_first_boot;
extern bool s_hold_delete;
extern char s_form_error[96];
extern char s_wifi_ssid[33];
extern char s_wifi_pass[65];
extern display_device_cfg_t s_draft;
extern cmd_id_t s_pending_cmd;
extern bool s_dialog;
extern char s_toast[64];
extern uint32_t s_toast_until;

extern lv_obj_t *s_wifi_pill;
extern lv_obj_t *s_mqtt_pill;
extern lv_obj_t *s_clock;
extern lv_obj_t *s_home_cards[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_name[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_badge[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_pv[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_load[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_soc[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_batt_icon[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_batt_fill[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_batt_nub[DISPLAY_MAX_DEVICES];
extern int s_home_batt_fill_max[DISPLAY_MAX_DEVICES];
extern int s_last_soc[DISPLAY_MAX_DEVICES];
extern bool s_last_soc_valid[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_note[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_pv_sub[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_load_sub[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_soc_sub[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_info[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_more[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_today[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_load_today[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_batt_pwr[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_flow[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_avg_cell[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_delta[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_home_minmax[DISPLAY_MAX_DEVICES];
extern lv_obj_t *s_dev_title;
extern lv_obj_t *s_dev_badge;
extern lv_obj_t *s_body;
extern lv_obj_t *s_banner;
extern lv_obj_t *s_story;
extern lv_obj_t *s_flow;
extern lv_obj_t *s_node[5];
extern lv_obj_t *s_orb[5];
extern lv_obj_t *s_watts[5];
extern lv_obj_t *s_nsub[5];
extern lv_obj_t *s_hub_status;
extern lv_obj_t *s_bypass;
extern lv_obj_t *s_soc_arc;
extern lv_obj_t *s_line[5];
extern lv_point_precise_t s_pts[5][2];
extern lv_obj_t *s_dot[5];
extern lv_obj_t *s_icon[5];
extern float s_dot_t[5];
extern bool s_flow_geom;
extern int s_flow_cx[5];
extern int s_flow_cy[5];
extern uint32_t s_icon_color[5];
extern uint32_t s_orb_color[5];
extern uint32_t s_banner_color;
extern uint32_t s_line_color[5];
extern int s_line_width[5];

extern lv_obj_t *s_inv_out;
extern lv_obj_t *s_inv_load;
extern lv_obj_t *s_inv_prio;
extern lv_obj_t *s_inv_chg;
extern lv_obj_t *s_inv_energy;
extern lv_obj_t *s_inv_temp;
extern lv_obj_t *s_inv_heat;
extern lv_obj_t *s_inv_mqtt;
extern lv_obj_t *s_inv_err;
extern lv_obj_t *s_prio_btn[4];
extern lv_obj_t *s_bms_btn[3];
extern lv_obj_t *s_bat_soc;
extern lv_obj_t *s_bat_pack;
extern lv_obj_t *s_bat_sub;
extern lv_obj_t *s_bat_cells;
extern lv_obj_t *s_bat_delta;
extern lv_obj_t *s_bat_cell_sub;
extern lv_obj_t *s_bat_mos;
extern lv_obj_t *s_bat_age;
extern lv_obj_t *s_bat_flags;
extern lv_obj_t *s_bat_minmax;
extern lv_obj_t *s_bat_err;
extern lv_obj_t *s_cell[16];
extern lv_obj_t *s_ctrl_dev;
extern lv_obj_t *s_ctrl_last;
extern lv_obj_t *s_ctrl_pin;
extern lv_obj_t *s_dialog_box;
extern lv_obj_t *s_toast_lbl;
extern lv_obj_t *s_setup_list;
extern lv_obj_t *s_kb_ta;
extern int s_last_scan;
extern bool s_last_scanning;

void clear_ptrs(void);
