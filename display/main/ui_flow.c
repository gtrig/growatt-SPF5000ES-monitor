/* Overview power-flow diagram: nodes, orbs, lines, dots and the SOC arc. */

#include "ui_flow.h"

#include "ui.h"
#include "ui_common.h"
#include "ui_state.h"
#include "model.h"
#include "settings.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "lvgl.h"

static const lv_point_precise_t s_sun_ray[8][2] = {
    {{12, 1}, {12, 4}}, {{12, 20}, {12, 23}}, {{1, 12}, {4, 12}}, {{20, 12}, {23, 12}},
    {{4, 4}, {6, 6}}, {{18, 18}, {20, 20}}, {{4, 20}, {6, 18}}, {{18, 6}, {20, 4}},
};
static const lv_point_precise_t s_grid_mast[] = {{12, 2}, {12, 22}};
static const lv_point_precise_t s_grid_base[] = {{7, 22}, {17, 22}};
static const lv_point_precise_t s_grid_arm1[] = {{7, 8}, {12, 5}, {17, 8}};
static const lv_point_precise_t s_grid_arm2[] = {{5, 13}, {12, 10}, {19, 13}};
static const lv_point_precise_t s_grid_arm3[] = {{4, 18}, {12, 15}, {20, 18}};
static const lv_point_precise_t s_inv_wave[] = {{5, 12}, {8, 12}, {10, 7}, {13, 17}, {15, 12}, {19, 12}};
static const lv_point_precise_t s_load_house[] = {{3, 11}, {12, 3}, {21, 11}, {21, 21}, {3, 21}, {3, 11}};
static const lv_point_precise_t s_load_door[] = {{10, 21}, {10, 14}, {14, 14}, {14, 21}};
static const lv_point_precise_t s_batt_term[] = {{19, 10}, {21, 10}, {21, 14}, {19, 14}};
static const lv_point_precise_t s_batt_bar[] = {{7, 12}, {13, 12}};

/* Validates a device index before any settings_get()->devices[index] access. */
static bool valid_device_index(int index)
{
    return index >= 0 && index < DISPLAY_MAX_DEVICES;
}

/* flows_for() lives in logic.c — see logic.h. */

/* Creates a transparent, non-clickable icon container centred inside an orb. */
lv_obj_t *icon_box(lv_obj_t *orb)
{
    lv_obj_t *box = lv_obj_create(orb);
    lv_obj_set_size(box, 24, 24);
    lv_obj_center(box);
    lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(box, 0, 0);
    lv_obj_set_style_pad_all(box, 0, 0);
    lv_obj_set_style_radius(box, 0, 0);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(box, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    return box;
}

/* Draws a polyline (stroke) inside an icon box. */
void icon_stroke(lv_obj_t *box, const lv_point_precise_t *pts, uint32_t count)
{
    lv_obj_t *line = lv_line_create(box);
    lv_line_set_points(line, pts, count);
    lv_obj_set_pos(line, 0, 0);
    lv_obj_set_style_line_width(line, 2, 0);
    lv_obj_set_style_line_rounded(line, true, 0);
    lv_obj_set_style_line_color(line, lv_color_hex(COL_MUTED), 0);
    lv_obj_remove_flag(line, LV_OBJ_FLAG_CLICKABLE);
}

/* Creates a circular outline ring inside an icon box. */
lv_obj_t *icon_ring(lv_obj_t *box, int x, int y, int size)
{
    lv_obj_t *ring = lv_obj_create(box);
    lv_obj_set_pos(ring, x, y);
    lv_obj_set_size(ring, size, size);
    lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ring, 2, 0);
    lv_obj_set_style_border_color(ring, lv_color_hex(COL_MUTED), 0);
    lv_obj_set_style_pad_all(ring, 0, 0);
    lv_obj_remove_flag(ring, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(ring, LV_OBJ_FLAG_CLICKABLE);
    return ring;
}

/* Draws the per-node icon (sun, grid, inverter, house, battery) inside an orb. */
void add_flow_icon(int idx)
{
    lv_obj_t *box = icon_box(flow_state.orb[idx]);
    flow_state.icon[idx] = box;
    if (idx == 0) {
        icon_ring(box, 8, 8, 8);
        for (int i = 0; i < 8; i++) icon_stroke(box, s_sun_ray[i], 2);
    } else if (idx == 1) {
        icon_stroke(box, s_grid_mast, 2);
        icon_stroke(box, s_grid_base, 2);
        icon_stroke(box, s_grid_arm1, 3);
        icon_stroke(box, s_grid_arm2, 3);
        icon_stroke(box, s_grid_arm3, 3);
    } else if (idx == 2) {
        lv_obj_t *body = lv_obj_create(box);
        lv_obj_set_pos(body, 3, 5);
        lv_obj_set_size(body, 18, 14);
        lv_obj_set_style_radius(body, 2, 0);
        lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(body, 2, 0);
        lv_obj_set_style_border_color(body, lv_color_hex(COL_MUTED), 0);
        lv_obj_set_style_pad_all(body, 0, 0);
        lv_obj_remove_flag(body, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(body, LV_OBJ_FLAG_CLICKABLE);
        icon_stroke(box, s_inv_wave, 6);
    } else if (idx == 3) {
        icon_stroke(box, s_load_house, 6);
        icon_stroke(box, s_load_door, 4);
    } else {
        lv_obj_t *body = lv_obj_create(box);
        lv_obj_set_pos(body, 2, 7);
        lv_obj_set_size(body, 17, 10);
        lv_obj_set_style_radius(body, 2, 0);
        lv_obj_set_style_bg_opa(body, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(body, 2, 0);
        lv_obj_set_style_border_color(body, lv_color_hex(COL_MUTED), 0);
        lv_obj_set_style_pad_all(body, 0, 0);
        lv_obj_remove_flag(body, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(body, LV_OBJ_FLAG_CLICKABLE);
        icon_stroke(box, s_batt_term, 4);
        icon_stroke(box, s_batt_bar, 2);
    }
}

/* Recolours an icon's children only if the colour changed (cached). */
void tint_icon(int idx, uint32_t color)
{
    if (!flow_state.icon[idx] || flow_state.icon_color[idx] == color) return;
    uint32_t count = lv_obj_get_child_count(flow_state.icon[idx]);
    for (uint32_t i = 0; i < count; i++) {
        lv_obj_t *child = lv_obj_get_child(flow_state.icon[idx], i);
        lv_obj_set_style_line_color(child, lv_color_hex(color), 0);
        lv_obj_set_style_border_color(child, lv_color_hex(color), 0);
    }
    flow_state.icon_color[idx] = color;
}

/* Creates a flow node (orb, caption, watts, sub-label) with absolute orb positioning. */
lv_obj_t *make_node(lv_obj_t *parent, int idx, const char *name)
{
    int width = idx == 2 ? 196 : 148;
    int height = idx == 2 ? 118 : 108;
    lv_obj_t *node = lv_obj_create(parent);
    style_screen(node);
    lv_obj_set_style_bg_opa(node, LV_OPA_TRANSP, 0);
    lv_obj_set_size(node, width, height);
    /* No flex: the orb is positioned absolutely so its centre is fixed and
     * independent of label text heights (a flex reflow used to move the orb
     * while the cached line endpoints stayed put). */
    lv_obj_remove_flag(node, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(node, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    int orb_w = idx == 2 ? 52 : 42;
    flow_state.orb[idx] = lv_obj_create(node);
    lv_obj_set_pos(flow_state.orb[idx], (width - orb_w) / 2, 4);
    lv_obj_set_size(flow_state.orb[idx], orb_w, orb_w);
    lv_obj_set_style_radius(flow_state.orb[idx], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(flow_state.orb[idx], lv_color_hex(COL_CARD2), 0);
    lv_obj_set_style_bg_opa(flow_state.orb[idx], LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(flow_state.orb[idx], 2, 0);
    lv_obj_set_style_border_color(flow_state.orb[idx], lv_color_hex(COL_BORDER), 0);
    lv_obj_set_style_pad_all(flow_state.orb[idx], 0, 0);
    lv_obj_remove_flag(flow_state.orb[idx], LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(flow_state.orb[idx], LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    add_flow_icon(idx);
    /* Stack the labels below the orb at fixed offsets (line heights are
     * constant), so the orb centre does not depend on label text. */
    int caption_y = 4 + orb_w + 4;
    lv_obj_t *caption = label(node, name, &lv_font_montserrat_12, COL_MUTED);
    lv_obj_set_pos(caption, 2, caption_y);
    fit_label(caption, width - 4);
    int watts_y = caption_y + lv_font_get_line_height(&lv_font_montserrat_12) + 2;
    flow_state.watts[idx] = label(node, "-", &lv_font_montserrat_16, COL_TEXT);
    lv_obj_set_pos(flow_state.watts[idx], 2, watts_y);
    fit_label(flow_state.watts[idx], width - 4);
    int nsub_y = watts_y + lv_font_get_line_height(&lv_font_montserrat_16) + 2;
    flow_state.nsub[idx] = label(node, "", &lv_font_montserrat_12, COL_MUTED);
    lv_obj_set_pos(flow_state.nsub[idx], 2, nsub_y);
    fit_label(flow_state.nsub[idx], width - 4);
    flow_state.node[idx] = node;
    return node;
}

/* Positions the flow nodes (top/left/centre/right/bottom) and forces layout. */
void place_flow_nodes(void)
{
    if (!flow_state.flow) return;
    lv_obj_update_layout(flow_state.flow);
    lv_obj_align(flow_state.node[0], LV_ALIGN_TOP_MID, 0, 2);
    lv_obj_align(flow_state.node[1], LV_ALIGN_LEFT_MID, 8, 0);
    lv_obj_align(flow_state.node[2], LV_ALIGN_CENTER, 0, 0);
    lv_obj_align(flow_state.node[3], LV_ALIGN_RIGHT_MID, -8, 0);
    lv_obj_align(flow_state.node[4], LV_ALIGN_BOTTOM_MID, 0, -2);
    /* Alignments only mark the layout dirty; force it now so the caller
     * measures orb centres after the nodes have settled. */
    lv_obj_update_layout(flow_state.flow);
}

/* Computes an orb's centre relative to the flow map (minus border/padding inset). */
void orb_center(lv_obj_t *orb, lv_obj_t *map, int *x, int *y)
{
    lv_area_t a, b;
    lv_obj_get_coords(orb, &a);
    lv_obj_get_coords(map, &b);
    int inset_x = lv_obj_get_style_border_width(map, LV_PART_MAIN) + lv_obj_get_style_pad_left(map, LV_PART_MAIN);
    int inset_y = lv_obj_get_style_border_width(map, LV_PART_MAIN) + lv_obj_get_style_pad_top(map, LV_PART_MAIN);
    *x = (a.x1 + a.x2) / 2 - b.x1 - inset_x;
    *y = (a.y1 + a.y2) / 2 - b.y1 - inset_y;
}

/* Sets a flow line's endpoints (preserving dot position) and active/inactive style. */
void set_line(int i, int x1, int y1, int x2, int y2, bool active, uint32_t color)
{
    if (!flow_state.line[i]) return;
    if (flow_state.pts[i][0].x != x1 || flow_state.pts[i][0].y != y1 || flow_state.pts[i][1].x != x2 || flow_state.pts[i][1].y != y2) {
        /* Preserve the dot's absolute position across the line change:
         * project its old position onto the new segment instead of
         * restarting dot_t, so the dot does not jump on an MQTT poll. */
        float ox = flow_state.pts[i][0].x + (flow_state.pts[i][1].x - flow_state.pts[i][0].x) * flow_state.dot_t[i];
        float oy = flow_state.pts[i][0].y + (flow_state.pts[i][1].y - flow_state.pts[i][0].y) * flow_state.dot_t[i];
        float dx = (float)(x2 - x1), dy = (float)(y2 - y1);
        float len2 = dx * dx + dy * dy;
        if (len2 > 0.0f) {
            flow_state.dot_t[i] = ((ox - x1) * dx + (oy - y1) * dy) / len2;
            flow_state.dot_t[i] = LV_CLAMP(flow_state.dot_t[i], 0.0f, 1.0f);
        } else {
            flow_state.dot_t[i] = 0;
        }
        flow_state.pts[i][0].x = x1;
        flow_state.pts[i][0].y = y1;
        flow_state.pts[i][1].x = x2;
        flow_state.pts[i][1].y = y2;
        lv_line_set_points(flow_state.line[i], flow_state.pts[i], 2);
        lv_obj_set_pos(flow_state.line[i], 0, 0);
    }
    uint32_t line_color = active ? color : 0x243140;
    int line_width = active ? 4 : 2;
    if (flow_state.line_color[i] != line_color) {
        lv_obj_set_style_line_color(flow_state.line[i], lv_color_hex(line_color), 0);
        flow_state.line_color[i] = line_color;
    }
    if (flow_state.line_width[i] != line_width) {
        lv_obj_set_style_line_width(flow_state.line[i], line_width, 0);
        lv_obj_set_style_line_rounded(flow_state.line[i], true, 0);
        flow_state.line_width[i] = line_width;
    }
}

/* Returns the radius at which a line stops at an orb (26/21 + 4). */
int orb_stop_radius(int idx)
{
    return (idx == 2 ? 26 : 21) + 4;
}

/* Sets a line between two orbs, trimming endpoints by their orb radii. */
void set_flow_line(int line, int from, int to, bool active, uint32_t color)
{
    int x1 = flow_state.cx[from];
    int y1 = flow_state.cy[from];
    int x2 = flow_state.cx[to];
    int y2 = flow_state.cy[to];
    float dx = (float)(x2 - x1);
    float dy = (float)(y2 - y1);
    float len = sqrtf(dx * dx + dy * dy);
    if (len > 1.0f) {
        float ux = dx / len;
        float uy = dy / len;
        int r1 = orb_stop_radius(from);
        int r2 = orb_stop_radius(to);
        x1 = (int)lroundf(x1 + ux * r1);
        y1 = (int)lroundf(y1 + uy * r1);
        x2 = (int)lroundf(x2 - ux * r2);
        y2 = (int)lroundf(y2 - uy * r2);
    }
    set_line(line, x1, y1, x2, y2, active, color);
}

/* Refreshes the Overview diagram (story, banner, node labels, arc, lines, dots) from the model. */
void update_flow(void)
{
    if (!flow_state.flow || g_ui.screen != SCR_DEVICE || g_ui.tab != TAB_OVERVIEW) return;
    if (!valid_device_index(g_ui.selected)) return;
    uint32_t now = now_ms();
    model_lock();
    device_live_t *live = model_device(g_ui.selected);
    if (!live) {
        model_unlock();
        return;
    }
    device_live_t snap = *live;
    model_unlock();
    device_view_state_t st = model_view_state(g_ui.selected, now);
    flow_info_t f = flows_for(settings_get()->devices[g_ui.selected].jk[0] != '\0', st, &snap, now);

    set_text_if(flow_state.story, f.story);
    uint32_t banner = st == DEV_VIEW_LIVE ? COL_OK : st == DEV_VIEW_STALE ? COL_WARN : COL_BAD;
    set_border_if(flow_state.banner, &flow_state.banner_color, banner);

    char buf[48];
    bool live_metrics = snap.metrics_valid;
    fmt_watts(buf, sizeof(buf), live_metrics, snap.pv_w);
    set_fmt_if(flow_state.watts[0], "%s W", buf);
    set_fmt_if(flow_state.nsub[0], live_metrics ? "%.1f V" : "-", snap.pv_v);
    fmt_watts(buf, sizeof(buf), live_metrics, snap.ac_in);
    set_fmt_if(flow_state.watts[1], "%s W", buf);
    set_fmt_if(flow_state.nsub[1], live_metrics ? "%.1f V" : "-", snap.grid_v);
    set_text_if(flow_state.hub_status, st == DEV_VIEW_OFFLINE ? "Waiting" : model_status_text(snap.status_code));
    set_fmt_if(flow_state.nsub[2], live_metrics ? "Out %.1f V" : "Out -", snap.out_v);
    fmt_watts(buf, sizeof(buf), live_metrics, snap.load_w);
    set_fmt_if(flow_state.watts[3], "%s W", buf);
    set_fmt_if(flow_state.nsub[3], live_metrics ? "%.0f%%" : "-", snap.load_pct);
    bool bms = settings_get()->devices[g_ui.selected].jk[0] && jk_fresh(&snap, now);
    /* SOC % and arc need the SOC topic itself; other JK messages only make
     * jk_fresh() true and would otherwise overwrite a good value with 0%.
     * Like home, retain the last good SOC (greyed by the stale view) instead
     * of clearing the arc to 0 on stale. */
    bool soc_ok = settings_get()->devices[g_ui.selected].jk[0] && soc_fresh(&snap, now);
    if (soc_ok) {
        int soc_pct = (int)lroundf(snap.soc);
        if (soc_pct < 0) soc_pct = 0;
        if (soc_pct > 100) soc_pct = 100;
        flow_state.last_soc = soc_pct;
        flow_state.last_soc_valid = true;
        set_fmt_if(flow_state.watts[4], "%d%%", soc_pct);
        if (soc_pct != flow_state.arc_value) {
            flow_state.arc_value = soc_pct;
            lv_arc_set_value(flow_state.soc_arc, soc_pct);
        }
    } else if (flow_state.last_soc_valid) {
        /* Stale BMS: retain the last good SOC and arc, instead of clearing
         * them to 0 / "-" as before. */
        set_fmt_if(flow_state.watts[4], "%d%%", flow_state.last_soc);
        if (flow_state.last_soc != flow_state.arc_value) {
            flow_state.arc_value = flow_state.last_soc;
            lv_arc_set_value(flow_state.soc_arc, flow_state.last_soc);
        }
    } else {
        set_text_if(flow_state.watts[4], "-");
        if (flow_state.arc_value != 0) {
            flow_state.arc_value = 0;
            lv_arc_set_value(flow_state.soc_arc, 0);
        }
    }
    if (bms) {
        set_fmt_if(flow_state.nsub[4], "%d W", (int)lroundf(fabsf(snap.batt_w)));
    } else {
        set_text_if(flow_state.nsub[4], f.batt);
    }
    if (flow_state.bypass) {
        bool hide_bypass = !(f.bypass && st != DEV_VIEW_OFFLINE);
        if (hide_bypass != lv_obj_has_flag(flow_state.bypass, LV_OBJ_FLAG_HIDDEN)) {
            if (hide_bypass) lv_obj_add_flag(flow_state.bypass, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_remove_flag(flow_state.bypass, LV_OBJ_FLAG_HIDDEN);
        }
    }

    uint32_t hub = st == DEV_VIEW_FAULT ? COL_BAD : st == DEV_VIEW_STALE ? COL_WARN : st == DEV_VIEW_OFFLINE ? COL_BORDER : COL_ACCENT;
    set_border_if(flow_state.orb[2], &flow_state.orb_color[2], hub);
    set_border_if(flow_state.orb[0], &flow_state.orb_color[0], f.pv ? COL_PV : COL_BORDER);
    set_border_if(flow_state.orb[1], &flow_state.orb_color[1], f.grid ? COL_GRID : COL_BORDER);
    set_border_if(flow_state.orb[3], &flow_state.orb_color[3], f.load ? COL_OK : COL_BORDER);
    set_border_if(flow_state.orb[4], &flow_state.orb_color[4], f.inv_to_batt ? COL_OK : f.batt_to_inv ? COL_BAD : (f.batt_to_inv || f.inv_to_batt) ? COL_BATT : COL_BORDER);
    tint_icon(0, f.pv ? COL_PV : COL_MUTED);
    tint_icon(1, f.grid ? COL_GRID : COL_MUTED);
    tint_icon(2, hub);
    tint_icon(3, f.load ? COL_OK : COL_MUTED);
    tint_icon(4, f.inv_to_batt ? COL_OK : f.batt_to_inv ? COL_BAD : (f.batt_to_inv || f.inv_to_batt) ? COL_BATT : COL_MUTED);

    /* Geometry is fixed by node size/alignment. Re-measuring orb centres
     * on every 400 ms refresh caused lines to jump whenever the banner
     * layout recalculated (~5 s, the main poll interval). Cache the
     * centres once at the first layout and never recompute them; lines
     * are redrawn only when the cached endpoints change via set_line().
     * Place only on the first layout, then cache the orb centres. */
    if (!flow_state.geom) {
        place_flow_nodes();
        if (flow_state.soc_arc && flow_state.orb[4]) lv_obj_align_to(flow_state.soc_arc, flow_state.orb[4], LV_ALIGN_CENTER, 0, 0);
        if (flow_state.bypass && flow_state.orb[2]) lv_obj_align_to(flow_state.bypass, flow_state.orb[2], LV_ALIGN_TOP_RIGHT, 16, -6);
        /* LV_ALIGN offsets are relative to the parent's content area (inset by
         * its padding), not the outer edge. +2, not -6, leaves a 6 px gap
         * from the flow's outer bottom-right corner. */
        if (flow_state.banner) lv_obj_align(flow_state.banner, LV_ALIGN_BOTTOM_RIGHT, 2, 2);
        lv_obj_update_layout(flow_state.flow);
        for (int i = 0; i < 5; i++) {
            orb_center(flow_state.orb[i], flow_state.flow, &flow_state.cx[i], &flow_state.cy[i]);
        }
        flow_state.geom = true;
    }
    bool moving = st == DEV_VIEW_LIVE;
    set_flow_line(0, 0, 2, f.pv, COL_PV);
    set_flow_line(1, 1, 2, f.grid, COL_GRID);
    if (f.inv_to_batt) set_flow_line(2, 2, 4, true, COL_OK);
    else set_flow_line(2, 4, 2, f.batt_to_inv, COL_BAD);
    set_flow_line(3, 2, 3, f.load, f.bypass ? COL_GRID : COL_OK);

    bool active[4] = {f.pv, f.grid, f.inv_to_batt || f.batt_to_inv, f.load};
    uint32_t colors[4] = {COL_PV, COL_GRID, f.inv_to_batt ? COL_OK : f.batt_to_inv ? COL_BAD : COL_BATT, f.bypass ? COL_GRID : COL_OK};
    for (int i = 0; i < 4; i++) {
        if (!flow_state.dot[i]) continue;
        bool show = active[i] && moving;
        bool hidden = lv_obj_has_flag(flow_state.dot[i], LV_OBJ_FLAG_HIDDEN);
        if (show) {
            if (hidden) {
                lv_obj_remove_flag(flow_state.dot[i], LV_OBJ_FLAG_HIDDEN);
                flow_state.dot_t[i] = 0;
            }
            if (flow_state.dot_color[i] != colors[i]) {
                flow_state.dot_color[i] = colors[i];
                lv_obj_set_style_bg_color(flow_state.dot[i], lv_color_hex(colors[i]), 0);
            }
        } else if (!hidden) {
            lv_obj_add_flag(flow_state.dot[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
}

/* Builds the Overview screen (lines, nodes, icons, SOC arc, bypass, banner). */
void build_overview(void)
{
    flow_state.flow = lv_obj_create(device_state.body);
    lv_obj_set_size(flow_state.flow, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(flow_state.flow, lv_color_hex(COL_CARD), 0);
    lv_obj_set_style_border_width(flow_state.flow, 1, 0);
    lv_obj_set_style_border_color(flow_state.flow, lv_color_hex(COL_BORDER), 0);
    lv_obj_set_style_radius(flow_state.flow, 12, 0);
    lv_obj_set_style_pad_all(flow_state.flow, 4, 0);
    lv_obj_remove_flag(flow_state.flow, LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < 4; i++) {
        flow_state.line[i] = lv_line_create(flow_state.flow);
        lv_obj_set_style_pad_all(flow_state.line[i], 0, 0);
        lv_obj_set_style_bg_opa(flow_state.line[i], LV_OPA_TRANSP, 0);
        lv_obj_set_pos(flow_state.line[i], 0, 0);
        lv_obj_remove_flag(flow_state.line[i], LV_OBJ_FLAG_CLICKABLE);
    }
    make_node(flow_state.flow, 0, "SOLAR");
    make_node(flow_state.flow, 1, "GRID");
    make_node(flow_state.flow, 2, "INVERTER");
    flow_state.hub_status = flow_state.watts[2];
    lv_obj_set_style_text_font(flow_state.hub_status, &lv_font_montserrat_12, 0);
    make_node(flow_state.flow, 3, "LOAD");
    make_node(flow_state.flow, 4, "BATTERY");
    flow_state.soc_arc = lv_arc_create(flow_state.flow);
    lv_obj_set_size(flow_state.soc_arc, 56, 56);
    lv_obj_set_style_pad_all(flow_state.soc_arc, 0, 0);
    lv_obj_set_style_bg_opa(flow_state.soc_arc, LV_OPA_TRANSP, 0);
    lv_arc_set_rotation(flow_state.soc_arc, 270);
    lv_arc_set_bg_angles(flow_state.soc_arc, 0, 360);
    lv_arc_set_range(flow_state.soc_arc, 0, 100);
    lv_obj_remove_style(flow_state.soc_arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(flow_state.soc_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_color(flow_state.soc_arc, lv_color_hex(0x2a3644), LV_PART_MAIN);
    lv_obj_set_style_arc_color(flow_state.soc_arc, lv_color_hex(COL_BATT), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(flow_state.soc_arc, 4, LV_PART_MAIN);
    lv_obj_set_style_arc_width(flow_state.soc_arc, 4, LV_PART_INDICATOR);
    flow_state.bypass = label(flow_state.flow, "BYPASS", &lv_font_montserrat_12, COL_GRID);
    lv_obj_add_flag(flow_state.bypass, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < 4; i++) {
        flow_state.dot[i] = lv_obj_create(flow_state.flow);
        lv_obj_set_size(flow_state.dot[i], 8, 8);
        lv_obj_set_style_radius(flow_state.dot[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(flow_state.dot[i], 0, 0);
        lv_obj_set_style_pad_all(flow_state.dot[i], 0, 0);
        lv_obj_set_style_bg_opa(flow_state.dot[i], LV_OPA_COVER, 0);
        lv_obj_remove_flag(flow_state.dot[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(flow_state.dot[i], LV_OBJ_FLAG_HIDDEN);
        flow_state.dot_t[i] = 0;
    }
    flow_state.banner = lv_obj_create(flow_state.flow);
    lv_obj_set_width(flow_state.banner, 220);
    /* Fixed height: LV_SIZE_CONTENT made the banner reflow on every story
     * update, re-laying out the whole flow diagram. */
    lv_obj_set_height(flow_state.banner, 100);
    lv_obj_set_style_bg_color(flow_state.banner, lv_color_hex(COL_CARD2), 0);
    lv_obj_set_style_bg_opa(flow_state.banner, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(flow_state.banner, 1, 0);
    lv_obj_set_style_radius(flow_state.banner, 10, 0);
    lv_obj_set_style_pad_ver(flow_state.banner, 6, 0);
    lv_obj_set_style_pad_hor(flow_state.banner, 8, 0);
    lv_obj_remove_flag(flow_state.banner, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(flow_state.banner, LV_OBJ_FLAG_CLICKABLE);
    flow_state.story = label(flow_state.banner, "", &lv_font_montserrat_14, COL_TEXT);
    /* Center the text horizontally and vertically in the banner: LVGL has
     * no vertical text-align style, so size the label to its text and
     * LV_ALIGN_CENTER it in the banner's content area. The 8 px horizontal /
     * 6 px vertical padding then provides the inset. */
    lv_label_set_long_mode(flow_state.story, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(flow_state.story, LV_PCT(100));
    lv_obj_set_height(flow_state.story, LV_SIZE_CONTENT);
    lv_obj_align(flow_state.story, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_text_align(flow_state.story, LV_TEXT_ALIGN_CENTER, 0);
    /* Same offset correction as in update_flow(): +2 leaves a 6 px gap from
     * the flow's outer bottom-right corner. */
    lv_obj_align(flow_state.banner, LV_ALIGN_BOTTOM_RIGHT, 2, 2);
    update_flow();
}

/* 40 ms timer: animates dots along their lines. */
void on_flow(lv_timer_t *timer)
{
    LV_UNUSED(timer);
    /* 1.3.0-rc10: suspend flow animation while the OTA popup is active,
     * so 40 ms dot animation does not contend with httpd_req_recv(). */
    if (ui_ota_updating()) return;
    if (g_ui.screen != SCR_DEVICE || g_ui.tab != TAB_OVERVIEW || !flow_state.flow) return;
    for (int i = 0; i < 4; i++) {
        if (!flow_state.dot[i] || lv_obj_has_flag(flow_state.dot[i], LV_OBJ_FLAG_HIDDEN)) continue;
        flow_state.dot_t[i] += 0.04f;
        if (flow_state.dot_t[i] > 1.0f) flow_state.dot_t[i] = 0;
        float x = flow_state.pts[i][0].x + (flow_state.pts[i][1].x - flow_state.pts[i][0].x) * flow_state.dot_t[i];
        float y = flow_state.pts[i][0].y + (flow_state.pts[i][1].y - flow_state.pts[i][0].y) * flow_state.dot_t[i];
        lv_obj_set_pos(flow_state.dot[i], (int)x - 4, (int)y - 4);
    }
}
