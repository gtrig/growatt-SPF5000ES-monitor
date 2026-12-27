/* Dedicated internal-DRAM task for esp_ota_begin(), esp_ota_end() and
 * esp_ota_set_boot_partition().
 *
 * With CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y, esp_ota_begin() calls
 * esp_ota_get_state_partition() / esp_ota_invalidate_inactive_ota_data_slot()
 * -> esp_mmu_map() -> esp_cache_freeze_caches_disable_interrupts(), which
 * asserts that the current task's stack pointer is in internal DRAM
 * (s_task_stack_is_sane_when_cache_frozen()). esp_image_verify() ->
 * esp_mmu_map() has the same requirement for esp_ota_end(). The inverter
 * httpd task stack lives in internal DRAM (web_ui_init() sets only
 * stack_size = 32768, no MALLOC_CAP_SPIRAM), so calling either from
 * the httpd task was the v1.2.2/1.2.4 hang/rollback path; the finalizer
 * task is therefore created early in app_main(), before web_ui_init(),
 * with a 16 KiB internal stack, and performs only the freeze-sensitive
 * calls. esp_ota_write() does not freeze caches and still runs on the
 * httpd task.
 */

#pragma once

#include "esp_err.h"
#include "esp_partition.h"
#include "esp_ota_ops.h"

/* Creates the finalizer task (internal stack). Call once, early in
 * app_main(), before web_ui_init(). */
void ota_finalize_start(void);

/* Whether the finalizer task was created successfully. */
bool ota_finalize_ready(void);

/* Runs esp_ota_begin() from the finalizer task, blocking the caller
 * until it completes (or a 30 s timeout). Returns ESP_OK and stores the
 * resulting handle in *out_handle only if esp_ota_begin() succeeds.
 * On failure, *out_handle is set to 0 and the caller must not call
 * esp_ota_abort(). polling_pause() / syslog_client_pause() must be
 * called by the caller before this. */
esp_err_t ota_finalize_begin_ota(const esp_partition_t *update_partition,
                                 esp_ota_handle_t *out_handle);

/* Runs esp_ota_end() and esp_ota_set_boot_partition() from the finalizer
 * task, blocking the caller until they complete (or timeout). The handle
 * is freed by esp_ota_end() on success or failure; on a 30 s wait timeout
 * (or a failed request wake), pending state is cleared and the handle is
 * aborted via esp_ota_abort() so no ambiguous state remains. Returns
 * ESP_OK only if both calls succeed. polling_pause() /
 * syslog_client_pause() must be called by the caller before this. */
esp_err_t ota_finalize_begin(esp_ota_handle_t handle,
                             const esp_partition_t *update_partition);
