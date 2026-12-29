/* Shared UI state storage; clear_ptrs() resets every pointer before a rebuild. */

#include "ui_state.h"

ui_global_state_t g_ui = { .last_scan = -1 };
home_state_t home_state;
device_state_t device_state;
flow_state_t flow_state;
setup_state_t setup_state;

/* Resets every widget pointer and cached value (called before rebuilding a screen).
 * g_ui.selected / g_ui.edit_slot are intentionally preserved here: show_screen()
 * invokes clear_ptrs() after open_device()/edit_slot() have set them, so
 * resetting them would discard a valid selection. They are reset in
 * build_home() when the user returns home. */
void clear_ptrs(void)
{
    g_ui.wifi_icon = g_ui.mqtt_icon = g_ui.clock = NULL;

    device_state.title = device_state.badge = device_state.body = NULL;
    device_state.badge_color = 0;
    device_state.inv_out = device_state.inv_load = device_state.inv_prio = device_state.inv_chg = NULL;
    device_state.inv_energy = device_state.inv_temp = device_state.inv_heat = device_state.inv_mqtt = device_state.inv_err = NULL;
    for (int i = 0; i < 4; i++) device_state.prio_btn[i] = NULL;
    for (int i = 0; i < 3; i++) device_state.bms_btn[i] = NULL;
    device_state.bat_soc = device_state.bat_pack = device_state.bat_sub = device_state.bat_cells = NULL;
    device_state.bat_delta = device_state.bat_cell_sub = device_state.bat_mos = device_state.bat_age = NULL;
    device_state.bat_flags = device_state.bat_minmax = device_state.bat_err = NULL;
    device_state.ctrl_dev = device_state.ctrl_last = device_state.ctrl_pin = NULL;
    device_state.ctrl_ip = device_state.ctrl_status = NULL;
    device_state.ctrl_ping_btn = device_state.ctrl_restart_btn = NULL;
    device_state.dialog_box = device_state.toast_lbl = NULL;
    for (int i = 0; i < 16; i++) {
        device_state.cell[i] = NULL;
        device_state.cell_tile[i] = NULL;
    }

    flow_state.banner = flow_state.story = flow_state.flow = NULL;
    flow_state.hub_status = flow_state.bypass = flow_state.soc_arc = NULL;
    for (int i = 0; i < 5; i++) {
        flow_state.node[i] = flow_state.orb[i] = flow_state.watts[i] = flow_state.nsub[i] = NULL;
        flow_state.line[i] = flow_state.icon[i] = NULL;
        flow_state.cx[i] = flow_state.cy[i] = 0;
        flow_state.icon_color[i] = flow_state.orb_color[i] = 0;
        flow_state.line_color[i] = 0;
        flow_state.line_width[i] = 0;
        flow_state.pts[i][0].x = flow_state.pts[i][0].y = flow_state.pts[i][1].x = flow_state.pts[i][1].y = 0;
    }
    flow_state.geom = false;
    flow_state.banner_color = 0;
    flow_state.arc_value = -1;
    flow_state.last_soc = 0;
    flow_state.last_soc_valid = false;
    for (int i = 0; i < 4; i++) {
        flow_state.dot[i] = NULL;
        flow_state.dot_color[i] = 0;
    }

    setup_state.list = setup_state.kb_ta = NULL;

    home_state.body = NULL;
    home_state.device_dots_container = NULL;
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) home_state.device_dots[i] = NULL;
    home_state.home_page = 0;
    home_state.home_pages = 0;
    home_state.swipe_suppress_click = false;

    clear_home_widgets();
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        home_state.last_soc[i] = 0;
        home_state.last_soc_valid[i] = false;
        home_state.last_time_to_full_h[i] = -1.0f;
        home_state.last_time_to_empty_h[i] = -1.0f;
        home_state.last_estimate_valid[i] = false;
        home_state.last_estimate_ms[i] = 0;
    }
}

/* Clears home card/widget pointers only, preserving last_soc, home_page and
 * the header device-dots container/array (used when only the home body is
 * rebuilt for a new home page). Device dots are header objects, cleared
 * in clear_ptrs() when the header is rebuilt. */
void clear_home_widgets(void)
{
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        home_state.cards[i] = NULL;
        home_state.view[i] = 0;
        home_state.name[i] = home_state.badge[i] = home_state.pv[i] = home_state.load[i] = home_state.soc[i] = home_state.note[i] = NULL;
        home_state.batt_icon[i] = home_state.batt_fill[i] = home_state.batt_nub[i] = NULL;
        home_state.batt_fill_max[i] = 0;
        home_state.pv_sub[i] = home_state.load_sub[i] = home_state.soc_sub[i] = home_state.info[i] = home_state.more[i] = NULL;
        home_state.today[i] = home_state.load_today[i] = home_state.grid[i] = home_state.grid_today[i] = NULL;
        home_state.self_sufficiency[i] = home_state.load_pct[i] = home_state.batt_pwr[i] = NULL;
        home_state.eta_caption[i] = home_state.eta[i] = NULL;
        home_state.flow[i] = home_state.avg_cell[i] = home_state.delta[i] = home_state.minmax[i] = NULL;
    }
}
