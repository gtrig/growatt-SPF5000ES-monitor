#pragma once

#include "lvgl.h"

/* Initialises LVGL theme, root screen, first-boot routing and refresh timers. */
void ui_start(void);
/* Sets the OTA-update flag only. This is called from the httpd task, so it
 * must not touch LVGL; the 400 ms LVGL tick / show_screen() creates and
 * destroys the centred, non-dismissible OTA popup from this flag. The
 * flag stays set until reboot (fresh boot) or an OTA abort clears it. */
void ui_set_ota_updating(bool show);
/* Returns whether the OTA popup is active (the flag set by
 * ui_set_ota_updating()); LVGL timers use this to skip home/device
 * refreshes while an OTA upload is in progress. */
bool ui_ota_updating(void);
/* Sets the OTA upload progress (0..100) only. Called from the httpd task
 * after each successful esp_ota_write(), computed as received/expected
 * from Content-Length; the LVGL tick renders the popup's progress bar
 * from this flag-only counter, and the popup is never touched here. */
void ui_set_ota_progress(int percent);
/* Sets the OTA finalizing flag only: true while ota_finalize_begin()
 * verifies the image and switches the boot partition (bar stays at 100%
 * and the popup shows "Verifying firmware..."), false on abort/failure. */
void ui_set_ota_finalizing(bool finalizing);
/* Event handler: return to the home screen (clears first-boot flag). */
void go_home(lv_event_t *e);
/* Event handler: start Wi-Fi setup scan and show the setup screen. */
void go_setup(lv_event_t *e);
/* Event handler: back navigation — entry->setup, first-boot Wi-Fi->welcome, edit->devices, else home. Back on Welcome is a no-op (preserves first_boot). */
void go_back(lv_event_t *e);
/* Event handler: switch the setup screen to the device list. */
void go_devices(lv_event_t *e);
