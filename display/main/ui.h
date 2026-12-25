#pragma once

#include "lvgl.h"

/* Initialises LVGL theme, root screen, first-boot routing and refresh timers. */
void ui_start(void);
/* Event handler: return to the home screen (clears first-boot flag). */
void go_home(lv_event_t *e);
/* Event handler: start Wi-Fi setup scan and show the setup screen. */
void go_setup(lv_event_t *e);
/* Event handler: back navigation — entry->setup, first-boot Wi-Fi->welcome, edit->devices, else home. */
void go_back(lv_event_t *e);
/* Event handler: switch the setup screen to the device list. */
void go_devices(lv_event_t *e);
