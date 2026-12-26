/* Dedicated internal-DRAM task for esp_ota_end() / esp_ota_set_boot_partition().
 *
 * esp_image_verify() -> esp_mmu_map() -> esp_cache_freeze_caches_disable_interrupts()
 * asserts that the current task's stack pointer is in internal DRAM
 * (s_task_stack_is_sane_when_cache_frozen()). The httpd task's stack lives
 * in PSRAM (see ota_http.c), so calling esp_ota_end() from the httpd task
 * crashes the device after a successful upload ("esp_ota_begin OK" then
 * crash). The finalizer task is therefore created early in app_main(),
 * before LVGL / the net task exhaust internal heap, with a 16 KiB
 * internal stack, and performs only the freeze-sensitive calls.
 */

#pragma once

#include "esp_err.h"
#include "esp_partition.h"
#include "esp_ota_ops.h"

/* Creates the finalizer task (internal stack). Call once, early in
 * app_main(), before LVGL / net_task creation. */
void ota_finalize_start(void);

/* Whether the finalizer task was created successfully. */
bool ota_finalize_ready(void);

/* Runs esp_ota_end() and esp_ota_set_boot_partition() from the finalizer
 * task, blocking the caller until they complete (or timeout). The handle
 * is freed by esp_ota_end() on success or failure; on a 30 s wait timeout
 * (or a failed request wake), pending state is cleared and the handle is
 * aborted via esp_ota_abort() so no ambiguous state remains. Returns
 * ESP_OK only if both calls succeed. MQTT must be paused by the caller
 * before this. */
esp_err_t ota_finalize_begin(esp_ota_handle_t handle,
                             const esp_partition_t *update_partition);
