/* HTTP OTA server: GET /version, POST /ota (mirrors main/web_ui.c).
 * Stops MQTT polling before esp_ota_begin() and restarts after a
 * successful esp_ota_end() + esp_ota_set_boot_partition(). */

#include "ota_http.h"

#include "mqtt_mon.h"
#include "ui_common.h"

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
    /* Stop MQTT polling / the MQTT client while flash is being written. */
    mqtt_mon_pause_polling();
    esp_err_t begin_err = esp_ota_begin(update_partition, OTA_WITH_SEQUENTIAL_WRITES, &handle);
    if (begin_err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin failed: %d (%s)", (int)begin_err, esp_err_to_name(begin_err));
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
                mqtt_mon_resume_polling();
                httpd_resp_set_type(req, "text/plain");
                return httpd_resp_send(req, "OTA receive timed out", 21);
            }
            continue;
        }
        if (ret <= 0) {
            ESP_LOGE(TAG, "OTA receive ended early at %u/%u bytes", (uint32_t)received, (uint32_t)expected);
            esp_ota_abort(handle);
            mqtt_mon_resume_polling();
            httpd_resp_set_type(req, "text/plain");
            return httpd_resp_send(req, "OTA incomplete", 14);
        }
        timeouts = 0;
        if (received + (size_t)ret > expected) {
            ESP_LOGE(TAG, "OTA body longer than Content-Length");
            esp_ota_abort(handle);
            mqtt_mon_resume_polling();
            httpd_resp_set_type(req, "text/plain");
            return httpd_resp_send(req, "OTA length mismatch", 19);
        }
        received += (size_t)ret;
        ESP_LOGI(TAG, "OTA received %u/%u bytes", (uint32_t)received, (uint32_t)expected);
        if (esp_ota_write(handle, buf, ret) != ESP_OK) {
            ESP_LOGE(TAG, "esp_ota_write failed");
            esp_ota_abort(handle);
            mqtt_mon_resume_polling();
            httpd_resp_set_type(req, "text/plain");
            return httpd_resp_send(req, "OTA write failed", 15);
        }
    }
    if (received != expected) {
        ESP_LOGE(TAG, "OTA received %u of %u bytes", (uint32_t)received, (uint32_t)expected);
        esp_ota_abort(handle);
        mqtt_mon_resume_polling();
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OTA incomplete", 14);
    }
    esp_err_t end_err = esp_ota_end(handle); /* handle freed on success or failure */
    if (end_err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_end failed: %d (%s), received %u", (int)end_err, esp_err_to_name(end_err), (uint32_t)received);
        mqtt_mon_resume_polling();
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OTA end failed", 13);
    }
    /* esp_ota_end only validates the image; explicitly switch boot partition. */
    esp_err_t boot_err = esp_ota_set_boot_partition(update_partition);
    if (boot_err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %d (%s)", (int)boot_err, esp_err_to_name(boot_err));
        mqtt_mon_resume_polling();
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OTA set boot failed", 16);
    }
    ESP_LOGI(TAG, "OTA end OK, total %u bytes, restarting", (uint32_t)received);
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
