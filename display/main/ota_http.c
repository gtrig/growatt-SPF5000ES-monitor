/* HTTP OTA server: GET /version, POST /ota (mirrors main/web_ui.c).
 * Stops MQTT polling and sets the OTA popup flag before esp_ota_begin()
 * (ui.c renders it on the LVGL tick), and restarts after a successful
 * esp_ota_end() + esp_ota_set_boot_partition(). The flag is cleared only
 * on OTA abort/failure; a successful OTA leaves it set until reboot.
 * v1.1.9: the upload loop also sets a flag-only progress counter
 * (received / Content-Length, 0..100) after each esp_ota_write(), and
 * sets the finalizing flag (bar at 100%, "Verifying firmware...") while
 * ota_finalize_begin() runs; no LVGL access from this httpd task. */

#include "ota_http.h"

#include "mqtt_mon.h"
#include "ota_finalize.h"
#include "ui_common.h"
#include "ui.h"

#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_http_server.h"
#include "esp_heap_caps.h"

static const char *TAG = "ota_http";
static httpd_handle_t s_server = NULL;

static esp_err_t version_handler(httpd_req_t *req)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_app_desc_t *desc = esp_app_get_description();
    char buf[256];
    if (running && desc) {
        snprintf(buf, sizeof(buf),
                 "{\"version\":\"%s\",\"ui\":\"%s\",\"partition\":\"%s\",\"offset\":%lu,\"size\":%lu}",
                 desc->version, DISPLAY_VERSION, running->label,
                 (uint32_t)running->address, (uint32_t)running->size);
    } else {
        snprintf(buf, sizeof(buf), "{\"version\":\"unknown\",\"partition\":\"unknown\"}");
    }
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, strlen(buf));
}

/* Clear the OTA popup state on an abort/failure: flag-only setters, no
 * LVGL access from the httpd task (the LVGL tick / show_screen() remove
 * the popup). Also resets progress and finalizing so a stale value can
 * never linger after a failed upload. */
static void ota_popup_abort(void)
{
    ui_set_ota_updating(false);
    ui_set_ota_progress(0);
    ui_set_ota_finalizing(false);
}

static esp_err_t ota_handler(httpd_req_t *req)
{
    esp_ota_handle_t handle = 0;
    const esp_partition_t *update_partition = esp_ota_get_next_update_partition(NULL);
    if (!update_partition) {
        ESP_LOGE(TAG, "No next OTA partition available");
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "No OTA partition", 15);
    }
    ESP_LOGI(TAG, "OTA upload to partition %s at 0x%x size %u",
             update_partition->label, update_partition->address, (uint32_t)update_partition->size);
    /* Stop MQTT polling / the MQTT client while flash is being written.
     * mqtt_mon_pause_polling() destroys the client and makes mqtt_mon_poll()
     * a no-op, so no MQTT activity can occur during esp_ota_begin(),
     * esp_ota_write(), or the finalizer's esp_ota_end() /
     * esp_ota_set_boot_partition() below. */
    mqtt_mon_pause_polling();
    /* Show the non-dismissible OTA popup before esp_ota_begin(): the flag
     * is set only (no LVGL work from the httpd task); ui.c renders it on
     * the next LVGL tick during the upload. It stays up until reboot.
     * Reset the progress/finalizing counters so a stale value never shows. */
    ui_set_ota_progress(0);
    ui_set_ota_finalizing(false);
    ui_set_ota_updating(true);
    esp_err_t begin_err = esp_ota_begin(update_partition, OTA_WITH_SEQUENTIAL_WRITES, &handle);
    if (begin_err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin failed: %d (%s)", (int)begin_err, esp_err_to_name(begin_err));
        ota_popup_abort();
        mqtt_mon_resume_polling();
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OTA begin failed", 15);
    }
    ESP_LOGI(TAG, "esp_ota_begin OK, handle=%d", (int)handle);
    static char buf[4096];
    size_t received = 0;
    size_t expected = req->content_len;
    int timeouts = 0;
    if (expected == 0) {
        esp_ota_abort(handle);
        ota_popup_abort();
        mqtt_mon_resume_polling();
        httpd_resp_set_type(req, "text/plain");
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_send(req, "OTA needs Content-Length", 24);
    }
    while (received < expected) {
        int ret = httpd_req_recv(req, buf, sizeof(buf));
        if (ret == HTTPD_SOCK_ERR_TIMEOUT) {
            if (++timeouts > 8) {
                ESP_LOGE(TAG, "OTA receive timed out after %u/%u bytes", (uint32_t)received, (uint32_t)expected);
                esp_ota_abort(handle);
                ota_popup_abort();
                mqtt_mon_resume_polling();
                httpd_resp_set_type(req, "text/plain");
                return httpd_resp_send(req, "OTA receive timed out", 21);
            }
            continue;
        }
        if (ret <= 0) {
            ESP_LOGE(TAG, "OTA receive ended early at %u/%u bytes", (uint32_t)received, (uint32_t)expected);
            esp_ota_abort(handle);
            ota_popup_abort();
            mqtt_mon_resume_polling();
            httpd_resp_set_type(req, "text/plain");
            return httpd_resp_send(req, "OTA incomplete", 14);
        }
        timeouts = 0;
        if (received + (size_t)ret > expected) {
            ESP_LOGE(TAG, "OTA body longer than Content-Length");
            esp_ota_abort(handle);
            ota_popup_abort();
            mqtt_mon_resume_polling();
            httpd_resp_set_type(req, "text/plain");
            return httpd_resp_send(req, "OTA length mismatch", 19);
        }
        received += (size_t)ret;
        ESP_LOGI(TAG, "OTA received %u/%u bytes", (uint32_t)received, (uint32_t)expected);
        if (esp_ota_write(handle, buf, ret) != ESP_OK) {
            ESP_LOGE(TAG, "esp_ota_write failed");
            esp_ota_abort(handle);
            ota_popup_abort();
            mqtt_mon_resume_polling();
            httpd_resp_set_type(req, "text/plain");
            return httpd_resp_send(req, "OTA write failed", 15);
        }
        /* Progress: flag-only percentage (received / expected), clamped
         * to 0..100 by ui_set_ota_progress(); the LVGL tick renders it. */
        ui_set_ota_progress((int)((received * 100u) / expected));
    }
    if (received != expected) {
        ESP_LOGE(TAG, "OTA received %u of %u bytes", (uint32_t)received, (uint32_t)expected);
        esp_ota_abort(handle);
        ota_popup_abort();
        mqtt_mon_resume_polling();
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OTA incomplete", 14);
    }
    /* Run esp_ota_end() / esp_ota_set_boot_partition() from the
     * internal-DRAM finalizer task (ota_finalize.c), not from this PSRAM
     * httpd task: esp_image_verify() -> esp_mmu_map() ->
     * esp_cache_freeze_caches_disable_interrupts() asserts a DRAM stack
     * pointer and crashes the PSRAM task (see ota_finalize.h). MQTT stays
     * paused for the whole finalize; the handle is freed by esp_ota_end()
     * on success or failure. Enter the verifying state first: the bar
     * stays at 100% and the popup shows "Verifying firmware..." while
     * the finalizer runs; a failure clears it via ota_popup_abort(). */
    ui_set_ota_progress(100);
    ui_set_ota_finalizing(true);
    esp_err_t finalize_err = ota_finalize_begin(handle, update_partition);
    if (finalize_err != ESP_OK) {
        ESP_LOGE(TAG, "OTA finalize failed: %d (%s), received %u", (int)finalize_err, esp_err_to_name(finalize_err), (uint32_t)received);
        ota_popup_abort();
        mqtt_mon_resume_polling();
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OTA end failed", 13);
    }
    ESP_LOGI(TAG, "OTA end OK, total %u bytes, restarting", (uint32_t)received);
    /* Leave the OTA flag set: the popup stays up through the reboot
     * (fresh boot resets the flag and shows the normal home screen). */
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, "OTA OK, rebooting", 13);
    esp_restart();
    return ESP_OK;
}

void ota_http_start(void)
{
    if (s_server) return;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;
    /* 32768 matches main/web_ui.c, but the httpd task stack must live in
     * PSRAM: at boot free_internal heap is only ~15 KiB (below even a
     * 16 KiB internal stack), so xTaskCreatePinnedToCoreWithCaps with
     * MALLOC_CAP_INTERNAL fails with ESP_ERR_HTTPD_TASK and httpd_start
     * failed every boot, leaving /version and /ota unreachable. */
    config.stack_size = 32768;
    config.task_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    config.recv_wait_timeout = 120; /* OTA uploads are slow on the LAN */
    config.send_wait_timeout = 120;
    config.task_priority = 3;
    ESP_LOGI(TAG, "httpd_start: free_heap=%d free_internal=%d stack=%d prio=%d",
             (int)esp_get_free_heap_size(), (int)esp_get_free_internal_heap_size(),
             (int)config.stack_size, (int)config.task_priority);
    esp_err_t start_err = httpd_start(&s_server, &config);
    if (start_err != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start failed: %d (%s)", (int)start_err, esp_err_to_name(start_err));
        return;
    }
    if (!s_server) {
        ESP_LOGE(TAG, "httpd_start returned ESP_OK but server handle is NULL");
        return;
    }
    httpd_uri_t version = { .uri = "/version", .method = HTTP_GET, .handler = version_handler };
    esp_err_t version_err = httpd_register_uri_handler(s_server, &version);
    if (version_err != ESP_OK) {
        ESP_LOGE(TAG, "register /version failed: %d (%s)", (int)version_err, esp_err_to_name(version_err));
        return;
    }
    httpd_uri_t ota = { .uri = "/ota", .method = HTTP_POST, .handler = ota_handler };
    esp_err_t ota_err = httpd_register_uri_handler(s_server, &ota);
    if (ota_err != ESP_OK) {
        ESP_LOGE(TAG, "register /ota failed: %d (%s)", (int)ota_err, esp_err_to_name(ota_err));
        return;
    }
    ESP_LOGI(TAG, "OTA HTTP server started on port 80");
}

void ota_http_stop(void)
{
    if (s_server) {
        httpd_stop(s_server);
        s_server = NULL;
    }
}
