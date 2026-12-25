#pragma once

#include "lvgl.h"
#include "model.h"

/* Power-flow diagram for the device Overview tab:
 * 5-node SOLAR / GRID / INVERTER / LOAD / BATTERY flow, lines, dots,
 * banner and SOC arc. Geometry is cached on first layout. */

typedef struct {
    bool pv, grid, batt_to_inv, inv_to_batt, load, bypass;
    const char *load_from;
    const char *batt;
    char story[128];
} flow_info_t;

flow_info_t flows_for(int index, device_view_state_t st, const device_live_t *d, uint32_t now);
void build_overview(void);
void update_flow(void);
void on_flow(lv_timer_t *timer);
