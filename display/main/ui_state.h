#pragma once

#include "ui_common.h"
#include "settings.h"
#include "lvgl.h"

/* Shared UI state, grouped by screen. clear_ptrs() resets every pointer
 * and cached value for a new screen. Global state lives in g_ui; per-screen
 * widget arrays live in home_state, device_state, flow_state and setup_state. */

typedef struct {
    lv_obj_t *root;
    screen_id_t screen;
    setup_id_t setup;
    tab_id_t tab;
    field_id_t field;
    int selected;
    int edit_slot;
    bool first_boot;
    bool hold_delete;
    char form_error[96];
    char wifi_ssid[33];
    char wifi_pass[65];
    display_device_cfg_t draft;
    cmd_id_t pending_cmd;
    bool dialog;
    /* True when the confirmation dialog is for a TCP 1234 restart (not an
     * MQTT command). Reset by dialog_cancel()/dialog_ok(). */
    bool dialog_is_restart;
    char toast[64];
    uint32_t toast_until;
    /* Header widgets, rebuilt on every show_screen(). */
    lv_obj_t *wifi_icon;
    lv_obj_t *mqtt_icon;
    lv_obj_t *clock;
    /* Last-seen Wi-Fi scan signature, used to rebuild the setup list only
     * when the scan changes. */
    int last_scan;
    bool last_scanning;
} ui_global_state_t;

extern ui_global_state_t g_ui;

typedef struct {
    lv_obj_t *body; /* Home body container; rebuilt when the home page changes. */
    lv_obj_t *device_dots_container; /* Header flex-row container for per-device dots (home only). */
    lv_obj_t *device_dots[DISPLAY_MAX_DEVICES]; /* One dot per enabled device slot (0-3), keyed by slot index; NULL for disabled / no Growatt prefix. */
    int home_page; /* Current home page index (0-based), reset by clear_ptrs(). */
    int home_pages; /* Total pages for the current home_count / device count. */
    bool swipe_suppress_click; /* Set by a left/right swipe (LVGL gesture or
     * press/release swipe) when paging; consumed by open_device() on the
     * trailing click and cleared on the next card press, so a swipe whose
     * release was truncated by the rebuild does not swallow the next tap. */
    lv_obj_t *cards[DISPLAY_MAX_DEVICES];
    int view[DISPLAY_MAX_DEVICES]; /* 1 = single-device, 2 = dual, 3 = grid; set by home_fill_card() */
    lv_obj_t *name[DISPLAY_MAX_DEVICES];
    lv_obj_t *badge[DISPLAY_MAX_DEVICES];
    lv_obj_t *pv[DISPLAY_MAX_DEVICES];
    lv_obj_t *load[DISPLAY_MAX_DEVICES];
    lv_obj_t *soc[DISPLAY_MAX_DEVICES];
    lv_obj_t *batt_icon[DISPLAY_MAX_DEVICES];
    lv_obj_t *batt_fill[DISPLAY_MAX_DEVICES];
    lv_obj_t *batt_nub[DISPLAY_MAX_DEVICES];
    int batt_fill_max[DISPLAY_MAX_DEVICES];
    int last_soc[DISPLAY_MAX_DEVICES];
    bool last_soc_valid[DISPLAY_MAX_DEVICES];
    /* 1.3.2-rc1: last good trend estimate (retained like last_soc when
     * the estimate topic goes stale). Preserved by clear_home_widgets(). */
    float last_time_to_full_h[DISPLAY_MAX_DEVICES];
    float last_time_to_empty_h[DISPLAY_MAX_DEVICES];
    bool last_estimate_valid[DISPLAY_MAX_DEVICES];
    uint32_t last_estimate_ms[DISPLAY_MAX_DEVICES];
    lv_obj_t *note[DISPLAY_MAX_DEVICES];
    lv_obj_t *pv_sub[DISPLAY_MAX_DEVICES];
    lv_obj_t *load_sub[DISPLAY_MAX_DEVICES];
    lv_obj_t *soc_sub[DISPLAY_MAX_DEVICES];
    lv_obj_t *info[DISPLAY_MAX_DEVICES];
    lv_obj_t *more[DISPLAY_MAX_DEVICES];
    lv_obj_t *today[DISPLAY_MAX_DEVICES];
    lv_obj_t *load_today[DISPLAY_MAX_DEVICES];
    lv_obj_t *grid[DISPLAY_MAX_DEVICES];
    lv_obj_t *grid_today[DISPLAY_MAX_DEVICES];
    lv_obj_t *self_sufficiency[DISPLAY_MAX_DEVICES];
    lv_obj_t *load_pct[DISPLAY_MAX_DEVICES]; /* view 1: load % under CONSUMPTION */
    lv_obj_t *eta_caption[DISPLAY_MAX_DEVICES]; /* view 1: ETA FULL / ETA EMPTY / ETA */
    lv_obj_t *eta[DISPLAY_MAX_DEVICES]; /* view 1: ETA time value, e.g. 2h 15m */
    lv_obj_t *batt_pwr[DISPLAY_MAX_DEVICES];
    lv_obj_t *flow[DISPLAY_MAX_DEVICES];
    lv_obj_t *avg_cell[DISPLAY_MAX_DEVICES];
    lv_obj_t *delta[DISPLAY_MAX_DEVICES];
    lv_obj_t *minmax[DISPLAY_MAX_DEVICES];
} home_state_t;

extern home_state_t home_state;

typedef struct {
    lv_obj_t *title;
    lv_obj_t *badge;
    uint32_t badge_color; /* cached badge text colour, 0 = uninitialized */
    lv_obj_t *body;
    lv_obj_t *inv_out;
    lv_obj_t *inv_load;
    lv_obj_t *inv_prio;
    lv_obj_t *inv_chg;
    lv_obj_t *inv_energy;
    lv_obj_t *inv_temp;
    lv_obj_t *inv_heat;
    lv_obj_t *inv_mqtt;
    lv_obj_t *inv_err;
    lv_obj_t *out_prio_dd; /* Output source priority dropdown (holding reg 1) */
    lv_obj_t *chg_prio_dd; /* Charger source priority dropdown (holding reg 2) */
    lv_obj_t *bms_btn[3];
    lv_obj_t *bat_soc;
    lv_obj_t *bat_pack;
    lv_obj_t *bat_sub;
    lv_obj_t *bat_cells;
    lv_obj_t *bat_delta;
    lv_obj_t *bat_cell_sub;
    lv_obj_t *bat_mos;
    lv_obj_t *bat_age;
    lv_obj_t *bat_flags;
    lv_obj_t *bat_minmax;
    lv_obj_t *bat_err;
    lv_obj_t *cell[16];
    lv_obj_t *cell_tile[16]; /* Panel for each cell; hidden beyond cell_count */
    lv_obj_t *ctrl_dev;
    lv_obj_t *ctrl_last;
    lv_obj_t *ctrl_pin;
    lv_obj_t *ctrl_ip;
    lv_obj_t *ctrl_status;
    lv_obj_t *ctrl_ping_btn;
    lv_obj_t *ctrl_restart_btn;
    lv_obj_t *dialog_box;
    lv_obj_t *toast_lbl;
} device_state_t;

extern device_state_t device_state;

typedef struct {
    lv_obj_t *banner;
    lv_obj_t *story;
    lv_obj_t *flow;
    lv_obj_t *node[5];
    lv_obj_t *orb[5];
    lv_obj_t *watts[5];
    lv_obj_t *nsub[5];
    lv_obj_t *hub_status;
    lv_obj_t *bypass;
    lv_obj_t *soc_arc;
    lv_obj_t *line[5];
    lv_point_precise_t pts[5][2];
    lv_obj_t *dot[5];
    lv_obj_t *icon[5];
    float dot_t[5];
    bool geom;
    int cx[5];
    int cy[5];
    uint32_t icon_color[5];
    uint32_t orb_color[5];
    uint32_t banner_color;
    uint32_t line_color[5];
    int line_width[5];
    int arc_value; /* -1 = uninitialized; only redraws the arc when SOC changes */
    int last_soc; /* Last good SOC % retained when the SOC topic goes stale */
    bool last_soc_valid; /* True once a fresh SOC has been seen */
    uint32_t dot_color[4]; /* cached dot colours, 0 = uninitialized */
} flow_state_t;

extern flow_state_t flow_state;

typedef struct {
    lv_obj_t *list;
    lv_obj_t *kb_ta;
} setup_state_t;

extern setup_state_t setup_state;

/* Resets every widget pointer and cached value (called before rebuilding a screen). */
void clear_ptrs(void);
/* Clears home card/widget pointers only, preserving last_soc and home_page
 * (used when only the home body is rebuilt for a new home page). */
void clear_home_widgets(void);
