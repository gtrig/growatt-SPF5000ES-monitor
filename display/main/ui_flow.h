#pragma once

#include "ui_common.h"
#include "ui_state.h"
#include "model.h"
#include "settings.h"
#include "lvgl.h"

typedef struct {
    bool pv, grid, batt_to_inv, inv_to_batt, load, bypass;
    const char *load_from;
    const char *batt;
    char story[128];
} flow_info_t;

flow_info_t flows_for(int index, device_view_state_t st, const device_live_t *d, uint32_t now);
void build_overview(void);
void update_flow(void);
void place_flow_nodes(void);
void orb_center(lv_obj_t *orb, lv_obj_t *map, int *x, int *y);
void set_line(int i, int x1, int y1, int x2, int y2, bool active, uint32_t color);
int orb_stop_radius(int idx);
void set_flow_line(int line, int from, int to, bool active, uint32_t color);
lv_obj_t *make_node(lv_obj_t *parent, int idx, const char *name);
void add_flow_icon(int idx);
void tint_icon(int idx, uint32_t color);
lv_obj_t *icon_box(lv_obj_t *orb);
void icon_stroke(lv_obj_t *box, const lv_point_precise_t *pts, uint32_t count);
lv_obj_t *icon_ring(lv_obj_t *box, int x, int y, int size);
void on_flow(lv_timer_t *timer);
