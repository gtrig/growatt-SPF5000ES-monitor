#pragma once

#include "ui_common.h"
#include "ui_state.h"
#include "model.h"
#include "settings.h"
#include "lvgl.h"

/* flow_info_t and flows_for() live in logic.h. */
void build_overview(void);
/* Refreshes the Overview diagram (story, banner, node labels, arc, lines, dots) from the model. */
void update_flow(void);
/* Positions the flow nodes (top/left/centre/right/bottom) and forces layout. */
void place_flow_nodes(void);
/* Computes an orb's centre relative to the flow map (minus border/padding inset). */
void orb_center(lv_obj_t *orb, lv_obj_t *map, int *x, int *y);
/* Sets a flow line's endpoints (preserving dot position) and active/inactive style. */
void set_line(int i, int x1, int y1, int x2, int y2, bool active, uint32_t color);
/* Returns the radius at which a line stops at an orb (26/21 + 4). */
int orb_stop_radius(int idx);
/* Sets a line between two orbs, trimming endpoints by their orb radii. */
void set_flow_line(int line, int from, int to, bool active, uint32_t color);
/* Creates a flow node (orb, caption, watts, sub-label) with absolute orb positioning. */
lv_obj_t *make_node(lv_obj_t *parent, int idx, const char *name);
/* Draws the per-node icon (sun, grid, inverter, house, battery) inside an orb. */
void add_flow_icon(int idx);
/* Recolours an icon's children only if the colour changed (cached). */
void tint_icon(int idx, uint32_t color);
/* Creates a transparent, non-clickable icon container centred inside an orb. */
lv_obj_t *icon_box(lv_obj_t *orb);
/* Draws a polyline (stroke) inside an icon box. */
void icon_stroke(lv_obj_t *box, const lv_point_precise_t *pts, uint32_t count);
/* Creates a circular outline ring inside an icon box. */
lv_obj_t *icon_ring(lv_obj_t *box, int x, int y, int size);
/* 40 ms timer: animates dots along their lines. */
void on_flow(lv_timer_t *timer);
