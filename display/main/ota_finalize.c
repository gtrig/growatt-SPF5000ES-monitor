/* Finalizer task for OTA verification / boot-partition switch.
 *
 * See ota_finalize.h: esp_ota_end() / esp_ota_set_boot_partition() freeze
 * the external-memory cache and assert a DRAM stack pointer, so they must
 * not run on the PSRAM-backed httpd task. This task uses a plain internal
 * stack (xTaskCreatePinnedToCore, no MALLOC_CAP_SPIRAM) and waits idle
 * until an OTA upload hands it a handle.
 */

#include "ota_finalize.h"

#include <stdio.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"

static const char *TAG = "ota_finalize";

#define FINALIZE_STACK_SIZE 16384
#define FINALIZE_TIMEOUT_MS 30000

static TaskHandle_t s_finalizer = NULL;
static SemaphoreHandle_t s_request_sem = NULL;
static SemaphoreHandle_t s_done_sem = NULL;
static volatile bool s_ready;
static volatile esp_err_t s_result;
static volatile esp_ota_handle_t s_pending_handle;
static const esp_partition_t *s_pending_partition;

static void ota_finalize_task(void *arg)
{
    (void)arg;
    while (true) {
        if (xSemaphoreTake(s_request_sem, portMAX_DELAY) != pdPASS) {
            continue;
        }
        esp_ota_handle_t handle = s_pending_handle;
        const esp_partition_t *partition = s_pending_partition;
        s_pending_handle = 0;
        s_pending_partition = NULL;
        s_result = ESP_OK;

        if (!handle || !partition) {
            s_result = ESP_ERR_INVALID_ARG;
            ESP_LOGE(TAG, "finalize: no pending handle/partition");
        } else {
            esp_err_t end_err = esp_ota_end(handle);
            if (end_err != ESP_OK) {
                ESP_LOGE(TAG, "esp_ota_end failed: %d (%s)",
                         (int)end_err, esp_err_to_name(end_err));
                s_result = end_err;
            } else {
                /* esp_ota_end only validates the image; explicitly switch
                 * boot partition. This also freezes caches via esp_mmu_map. */
                esp_err_t boot_err = esp_ota_set_boot_partition(partition);
                if (boot_err != ESP_OK) {
                    ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %d (%s)",
                             (int)boot_err, esp_err_to_name(boot_err));
                    s_result = boot_err;
                } else {
                    ESP_LOGI(TAG, "OTA finalize OK, boot partition set");
                }
            }
        }
        if (xSemaphoreGive(s_done_sem) != pdPASS) {
            ESP_LOGE(TAG, "finalize: xSemaphoreGive(s_done_sem) failed");
        }
    }
}

void ota_finalize_start(void)
{
    if (s_ready) return;
    s_request_sem = xSemaphoreCreateBinary();
    s_done_sem = xSemaphoreCreateBinary();
    if (!s_request_sem || !s_done_sem) {
        ESP_LOGE(TAG, "finalize: semaphore creation failed");
        return;
    }
    ESP_LOGI(TAG, "finalize: free_internal=%d before task creation",
             (int)esp_get_free_internal_heap_size());
    /* Internal stack only: no PSRAM caps. Created early in app_main(),
     * before LVGL/net_task exhaust internal heap, so the 16 KiB stack is
     * allocatable. */
    BaseType_t ret = xTaskCreatePinnedToCore(ota_finalize_task, "ota_finalize",
                                              FINALIZE_STACK_SIZE, NULL, 6,
                                              &s_finalizer, 0);
    if (ret != pdPASS) {
        ESP_LOGE(TAG, "finalize: task creation failed: %d (free_internal=%d)",
                  (int)ret, (int)esp_get_free_internal_heap_size());
        return;
    }
    s_ready = true;
    ESP_LOGI(TAG, "ota_finalize task created");
}

bool ota_finalize_ready(void)
{
    return s_ready;
}

esp_err_t ota_finalize_begin(esp_ota_handle_t handle,
                             const esp_partition_t *update_partition)
{
    if (!s_ready || !s_finalizer || !handle || !update_partition) {
        return ESP_ERR_INVALID_STATE;
    }
    s_pending_handle = handle;
    s_pending_partition = update_partition;
    s_result = ESP_ERR_INVALID_STATE;
    if (xSemaphoreGive(s_request_sem) != pdPASS) {
        /* Task was not woken: clear pending state and abort the handle so
         * no ambiguous pending state is left behind. */
        ESP_LOGE(TAG, "ota_finalize_begin: xSemaphoreGive(s_request_sem) failed");
        s_pending_handle = 0;
        s_pending_partition = NULL;
        if (handle) {
            esp_ota_abort(handle);
        }
        return ESP_ERR_INVALID_STATE;
    }
    if (xSemaphoreTake(s_done_sem, pdMS_TO_TICKS(FINALIZE_TIMEOUT_MS)) != pdPASS) {
        ESP_LOGE(TAG, "ota_finalize_begin timed out waiting for finalizer");
        /* Clear pending state and abort the handle so no ambiguous
         * pending state is left behind on timeout. */
        s_pending_handle = 0;
        s_pending_partition = NULL;
        if (handle) {
            esp_ota_abort(handle);
        }
        return ESP_ERR_TIMEOUT;
    }
    return s_result;
}
