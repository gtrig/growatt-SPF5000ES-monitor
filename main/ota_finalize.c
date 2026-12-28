/* Finalizer task for OTA begin, verification / boot-partition switch.
 *
 * See ota_finalize.h: esp_ota_begin(), esp_ota_end() /
 * esp_ota_set_boot_partition() freeze the external-memory cache and assert
 * a DRAM stack pointer, so they must not run on the httpd task. This task
 * uses a plain internal stack (xTaskCreatePinnedToCore, no
 * MALLOC_CAP_SPIRAM) and waits idle until an OTA upload hands it a
 * request (begin or finalize).
 */

#include "ota_finalize.h"

#include <stdio.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "syslog_client.h"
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
/* Request kind for the shared request/done semaphores: 0 = esp_ota_begin,
 * 1 = esp_ota_end / esp_ota_set_boot_partition. -1 = no request pending. */
static volatile int s_request_kind = -1;
static volatile esp_ota_handle_t s_begin_handle;
static volatile esp_err_t s_begin_result;
static const esp_partition_t *s_pending_begin_partition;

static void ota_finalize_task(void *arg)
{
    (void)arg;
    while (true) {
        if (xSemaphoreTake(s_request_sem, portMAX_DELAY) != pdPASS) {
            continue;
        }
        int kind = s_request_kind;
        s_request_kind = -1;
        if (kind == 0) {
            const esp_partition_t *begin_partition = s_pending_begin_partition;
            s_pending_begin_partition = NULL;
            s_begin_handle = 0;
            s_begin_result = ESP_OK;
            if (!begin_partition) {
                s_begin_result = ESP_ERR_INVALID_ARG;
                ESP_LOGE(TAG, "begin: no pending partition");
            } else {
                ESP_LOGI(TAG, "esp_ota_begin partition=%s addr=0x%x size=%u",
                         begin_partition->label, (uint32_t)begin_partition->address, (uint32_t)begin_partition->size);
                esp_err_t begin_err = esp_ota_begin(begin_partition,
                                                    OTA_WITH_SEQUENTIAL_WRITES,
                                                    &s_begin_handle);
                if (begin_err != ESP_OK) {
                    ESP_LOGE(TAG, "esp_ota_begin failed: %d (%s) partition=%s",
                             (int)begin_err, esp_err_to_name(begin_err), begin_partition->label);
                    s_begin_handle = 0;
                    s_begin_result = begin_err;
                } else {
                    ESP_LOGI(TAG, "esp_ota_begin OK, handle=%d", (int)s_begin_handle);
                }
            }
            if (xSemaphoreGive(s_done_sem) != pdPASS) {
                ESP_LOGE(TAG, "begin: xSemaphoreGive(s_done_sem) failed");
            }
            continue;
        }
        if (kind != 1) {
            ESP_LOGE(TAG, "finalize: unknown request kind %d", kind);
            s_result = ESP_ERR_INVALID_ARG;
            if (xSemaphoreGive(s_done_sem) != pdPASS) {
                ESP_LOGE(TAG, "finalize: xSemaphoreGive(s_done_sem) failed");
            }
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
            /* esp_ota_end() frees the handle via its cleanup path on both
             * success and failure, so a failed end must NOT call
             * esp_ota_abort() afterwards and a set_boot failure after a
             * successful end needs no abort. */
            esp_err_t end_err = esp_ota_end(handle);
            if (end_err != ESP_OK) {
                ESP_LOGE(TAG, "esp_ota_end failed: %d (%s) — handle freed by end() cleanup, do not abort",
                         (int)end_err, esp_err_to_name(end_err));
                syslog_client_error("esp_ota_end failed: %d (%s)", (int)end_err, esp_err_to_name(end_err));
                s_result = end_err;
            } else {
                /* esp_ota_end only validates the image; explicitly switch
                 * boot partition. This also freezes caches via esp_mmu_map. */
                esp_err_t boot_err = esp_ota_set_boot_partition(partition);
                if (boot_err != ESP_OK) {
                    ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %d (%s) — end() already freed handle, no abort",
                             (int)boot_err, esp_err_to_name(boot_err));
                    syslog_client_error("esp_ota_set_boot_partition failed: %d (%s)", (int)boot_err, esp_err_to_name(boot_err));
                    s_result = boot_err;
                } else {
                    ESP_LOGI(TAG, "OTA finalize OK, boot partition set");
                    /* Forward only if handle state is clean; finalize task does not call syslog pause here. */
                    syslog_client_info("OTA finalize OK, boot partition set");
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
    syslog_client_info("finalize: free_internal=%d before task creation",
                       (int)esp_get_free_internal_heap_size());
    /* Internal stack only: no PSRAM caps. Created early in app_main(),
     * before web_ui_init() exhausts internal heap, so the 16 KiB stack is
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
    syslog_client_info("ota_finalize task created");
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
    s_request_kind = 1;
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

esp_err_t ota_finalize_begin_ota(const esp_partition_t *update_partition,
                                 esp_ota_handle_t *out_handle)
{
    if (!s_ready || !s_finalizer || !update_partition || !out_handle) {
        return ESP_ERR_INVALID_STATE;
    }
    s_pending_begin_partition = update_partition;
    s_begin_handle = 0;
    s_begin_result = ESP_ERR_INVALID_STATE;
    s_request_kind = 0;
    if (xSemaphoreGive(s_request_sem) != pdPASS) {
        ESP_LOGE(TAG, "ota_finalize_begin_ota: xSemaphoreGive(s_request_sem) failed");
        s_pending_begin_partition = NULL;
        s_request_kind = -1;
        *out_handle = 0;
        return ESP_ERR_INVALID_STATE;
    }
    if (xSemaphoreTake(s_done_sem, pdMS_TO_TICKS(FINALIZE_TIMEOUT_MS)) != pdPASS) {
        ESP_LOGE(TAG, "ota_finalize_begin_ota timed out waiting for finalizer");
        s_pending_begin_partition = NULL;
        s_request_kind = -1;
        *out_handle = 0;
        return ESP_ERR_TIMEOUT;
    }
    *out_handle = s_begin_handle;
    return s_begin_result;
}
