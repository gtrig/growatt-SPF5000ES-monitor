/* HTTP OTA server: GET /version, POST /ota (mirrors main/web_ui.c).
 * Stops MQTT polling and sets the OTA popup flag before
 * ota_finalize_begin_ota() (ui.c renders it on the LVGL tick), and
 * restarts after a successful esp_ota_end() + esp_ota_set_boot_partition().
 * The flag is cleared only on OTA abort/failure; a successful OTA leaves
 * it set until reboot. v1.1.9: the upload loop also sets a flag-only
 * progress counter (received / Content-Length, 0..100) after each
 * esp_ota_write(), and sets the finalizing flag (bar at 100%,
 * "Verifying firmware...") while ota_finalize_begin() runs; no LVGL
 * access from this httpd task. esp_ota_begin() now runs from the
 * internal-DRAM ota_finalize task (see ota_finalize.h) because, with
 * rollback enabled, it freezes caches and asserts a DRAM stack pointer;
 * esp_ota_write() still runs here. */

#include "ota_http.h"

#include "mqtt_mon.h"
#include "settings.h"
#include "wifi_app.h"
#include "syslog_client.h"
#include "boot_diag.h"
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
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "ota_http";
static httpd_handle_t s_server = NULL;
/* 1.3.1-rc10: PSRAM receive buffer for OTA uploads, allocated in
 * ota_http_start() — not .bss (internal). The httpd task stack lives in
 * PSRAM, so the buffer is safe on PSRAM and frees 8 KiB internal heap. */
static char *s_ota_buf = NULL;
#define OTA_BUF_SIZE 8192
/* 1.3.1-rc5: true while an OTA upload is in progress in ota_handler().
 * ota_http_start_if_needed() must not stop/start the server during an
 * upload (it would drop the in-flight socket). */
static bool s_ota_uploading = false;

/* 1.3.1-rc2: lock-free, no NVS I/O, no blocking mutex, no LVGL access.
 * boot_diag_get_info() / boot_diag_get_last_panic() serve cached snapshots
 * populated in boot_diag_init(); esp_ota_get_running_partition() /
 * esp_app_get_description() are cheap volatile reads. */
static esp_err_t version_handler(httpd_req_t *req)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_app_desc_t *desc = esp_app_get_description();
    boot_diag_info_t diag;
    boot_diag_get_info(&diag);
    panic_record_t last_panic;
    boot_diag_get_last_panic(&last_panic);
    char buf[512];
    if (running && desc) {
        snprintf(buf, sizeof(buf),
                 "{\"version\":\"%s\",\"ui\":\"%s\",\"partition\":\"%s\",\"offset\":%lu,\"size\":%lu,"
                 "\"boot_count\":%lu,\"rollback_count\":%lu,\"ota_state\":%d,\"health_ok\":%s,"
                 "\"last_panic_count\":%lu,\"last_panic_reason\":\"%s\",\"last_panic_task\":\"%s\",\"last_panic_pc\":%lu}",
                 desc->version, DISPLAY_VERSION, running->label,
                 (uint32_t)running->address, (uint32_t)running->size,
                 diag.boot_count, diag.rollback_count, diag.ota_state,
                 diag.health_ok ? "true" : "false",
                 last_panic.panic_count,
                 last_panic.reason[0] ? last_panic.reason : "(none)",
                 last_panic.task[0] ? last_panic.task : "(none)", (uint32_t)last_panic.pc);
    } else {
        snprintf(buf, sizeof(buf), "{\"version\":\"unknown\",\"partition\":\"unknown\",\"boot_count\":%lu,\"rollback_count\":%lu}",
                  diag.boot_count, diag.rollback_count);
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
    s_ota_uploading = false;
    ui_set_ota_updating(false);
    ui_set_ota_progress(0);
    ui_set_ota_finalizing(false);
}

/* GET /syslog_status (no PIN — LAN only, like GET /version). Reports
 * effective runtime config and sent/dropped/queued counts. */
/* 1.3.1-rc2: lock-free, no NVS I/O, no blocking mutex, no LVGL access.
 * syslog_client_get_config() copies s_cfg under a brief portENTER_CRITICAL
 * (non-blocking), syslog_client_get_stats_ex() uses a volatile snapshot
 * without taking s_queue_mux, and boot_diag_get_last_panic() serves the
 * boot cache. No gethostbyname / DNS / esp_read_mac on this hot path. */
static esp_err_t syslog_status_handler(httpd_req_t *req)
{
    syslog_config_t cfg;
    syslog_client_get_config(&cfg);
    syslog_stats_t stats;
    memset(&stats, 0, sizeof(stats));
    syslog_client_get_stats_ex(&stats);
    char buf[1024];
    panic_record_t last_panic;
    boot_diag_get_last_panic(&last_panic);
    snprintf(buf, sizeof(buf),
        "{\"enabled\":%s,\"compile_enabled\":%s,\"host\":\"%s\",\"port\":%d,\"tag\":\"%s\",\"level\":%d,"
        "\"hostname\":\"%s\","
        "\"sent\":%lu,\"dropped\":%lu,\"queued\":%lu,"
        "\"resolve_failed\":%lu,\"send_failed\":%lu,\"queue_drops\":%lu,"
        "\"dropped_not_started\":%lu,\"dropped_disabled\":%lu,\"dropped_queue_full\":%lu,"
        "\"dropped_no_work_buffers\":%lu,\"gated\":%lu,"
        "\"last_panic_count\":%lu,\"last_panic_reason\":\"%s\",\"last_panic_task\":\"%s\",\"last_panic_pc\":%lu,\"last_panic_uptime_ms\":%llu}",
        cfg.enabled ? "true" : "false",
        SYSLOG_ENABLED ? "true" : "false",
        cfg.host, cfg.port, cfg.tag, cfg.level,
        stats.hostname,
        (uint32_t)stats.sent, (uint32_t)stats.dropped, (uint32_t)stats.queued,
        (uint32_t)stats.resolve_failed, (uint32_t)stats.send_failed, (uint32_t)stats.queue_drops,
        (uint32_t)stats.dropped_not_started, (uint32_t)stats.dropped_disabled, (uint32_t)stats.dropped_queue_full,
        (uint32_t)stats.dropped_no_work_buffers, (uint32_t)stats.gated,
        last_panic.panic_count,
        last_panic.reason[0] ? last_panic.reason : "(none)",
        last_panic.task[0] ? last_panic.task : "(none)", (uint32_t)last_panic.pc,
        (unsigned long long)last_panic.uptime_ms);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, strlen(buf));
}

static bool httpd_get_query_int(httpd_req_t *req, const char *key, int *out)
{
    char qstr[512];
    if (httpd_req_get_url_query_str(req, qstr, sizeof(qstr)) != ESP_OK) return false;
    char val[32] = {0};
    if (httpd_query_key_value(qstr, key, val, sizeof(val)) != ESP_OK) return false;
    *out = strtol(val, NULL, 10);
    return true;
}

static bool httpd_get_query_str(httpd_req_t *req, const char *key, char *out, size_t out_size)
{
    char qstr[512];
    if (httpd_req_get_url_query_str(req, qstr, sizeof(qstr)) != ESP_OK) return false;
    return httpd_query_key_value(qstr, key, out, out_size) == ESP_OK;
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void url_decode_inplace(char *s)
{
    char *r = s;
    char *w = s;
    if (!s) return;
    while (*r) {
        /* Only read r[1]/r[2] when both exist; a trailing '%' (or one
         * followed by a single char) must be left untouched, not decoded
         * from out-of-bounds bytes. */
        int hi = -1;
        int lo = -1;
        if (*r != '\0' && *(r + 1) != '\0' && *(r + 2) != '\0') {
            hi = hex_digit(r[1]);
            lo = hex_digit(r[2]);
        }
        if (*r == '+') {
            *w++ = ' ';
            r++;
        } else if (*r == '%' && hi >= 0 && lo >= 0) {
            *w++ = (char)((hi << 4) | lo);
            r += 3;
        } else {
            *w++ = *r++;
        }
    }
    *w = '\0';
}

/* POST /syslog_config?host=&port=&tag=&enabled=&level= (no PIN — LAN only,
 * matching GET /syslog_status, unlike the inverter's PIN-protected handler).
 * Updates settings_get(), persists via settings_save(), and refreshes the
 * syslog worker. No reboot. */
static esp_err_t syslog_config_handler(httpd_req_t *req)
{
    char host[128] = {0}, tag[32] = {0}, port_str[16] = {0}, level_str[16] = {0};
    bool have_host = httpd_get_query_str(req, "host", host, sizeof(host));
    if (have_host) url_decode_inplace(host);
    bool have_port = httpd_get_query_str(req, "port", port_str, sizeof(port_str));
    bool have_tag = httpd_get_query_str(req, "tag", tag, sizeof(tag));
    if (have_tag) url_decode_inplace(tag);
    int enabled = -1;
    if (httpd_get_query_int(req, "enabled", &enabled)) { }
    int level = -1;
    if (httpd_get_query_str(req, "level", level_str, sizeof(level_str))) level = (int)strtol(level_str, NULL, 10);
    int port = -1;
    if (have_port) port = (int)strtol(port_str, NULL, 10);
    if (have_port && (port < 1 || port > 65535)) {
        httpd_resp_set_type(req, "text/plain");
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_send(req, "Invalid syslog port", strlen("Invalid syslog port"));
    }
    settings_take_lock();
    display_settings_t *cfg = settings_get();
    if (cfg) {
        if (have_host && host[0]) {
            strncpy(cfg->syslog_host, host, sizeof(cfg->syslog_host) - 1);
            cfg->syslog_host[sizeof(cfg->syslog_host) - 1] = '\0';
        }
        if (have_port && port >= 0) cfg->syslog_port = port;
        if (have_tag && tag[0]) {
            strncpy(cfg->syslog_tag, tag, sizeof(cfg->syslog_tag) - 1);
            cfg->syslog_tag[sizeof(cfg->syslog_tag) - 1] = '\0';
        }
        if (enabled >= 0) cfg->syslog_enabled = (enabled != 0);
        if (level >= 0 && level <= 3) cfg->syslog_level = level;
    }
    settings_give_lock();
    settings_save();
    syslog_client_update_config();
    ESP_LOGI(TAG, "Syslog config updated");
    syslog_client_info("Syslog config updated");
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "Syslog configured", strlen("Syslog configured"));
}

/* 1.3.1-rc2: handler does no LVGL access — ui_set_ota_*() are flag-only
 * volatile setters; the LVGL tick renders the popup. No NVS I/O or
 * blocking mutex in the handler path except the bounded syslog work-mutex
 * (100 ms, see syslog_client.c) and the 30 s finalizer timeout. */
static esp_err_t ota_handler(httpd_req_t *req)
{
    s_ota_uploading = true;
    esp_ota_handle_t handle = 0;
    const esp_partition_t *update_partition = esp_ota_get_next_update_partition(NULL);
    if (!update_partition) {
        s_ota_uploading = false;
        ESP_LOGE(TAG, "No next OTA partition available");
        syslog_client_error("No next OTA partition available");
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "No OTA partition", strlen("No OTA partition"));
    }
    ESP_LOGI(TAG, "OTA upload to partition %s at 0x%x size %u",
             update_partition->label, update_partition->address, (uint32_t)update_partition->size);
    syslog_client_info("OTA upload to partition %s at 0x%x size %u",
                       update_partition->label, update_partition->address, (uint32_t)update_partition->size);
    /* 1.3.0-rc10: snapshot Wi-Fi quality at upload start (RSSI from
     * wifi_app_rssi(); 0 = unknown) so a slow OTA can be correlated with
     * the link, not just flash writes. */
    ESP_LOGI(TAG, "OTA start: wifi_connected=%d rssi=%d dBm ip=%s",
             (int)wifi_app_connected(), wifi_app_rssi(), wifi_app_ip());
    syslog_client_info("OTA start: wifi_connected=%d rssi=%d dBm ip=%s",
                       (int)wifi_app_connected(), wifi_app_rssi(), wifi_app_ip());
    /* Stop MQTT polling / the MQTT client while flash is being written.
     * mqtt_mon_pause_polling() destroys the client and makes mqtt_mon_poll()
     * a no-op, so no MQTT activity can occur during
     * ota_finalize_begin_ota(), esp_ota_write(), or the finalizer's
     * esp_ota_end() / esp_ota_set_boot_partition() below. */
    mqtt_mon_pause_polling();
    syslog_client_pause(true);
    /* Show the non-dismissible OTA popup before ota_finalize_begin_ota():
     * the flag is set only (no LVGL work from the httpd task); ui.c
     * renders it on the next LVGL tick during the upload. It stays up
     * until reboot. Reset the progress/finalizing counters so a stale
     * value never shows. */
    ui_set_ota_progress(0);
    ui_set_ota_finalizing(false);
    ui_set_ota_updating(true);
    /* Run esp_ota_begin() from the internal-DRAM ota_finalize task, not
     * from this PSRAM httpd task: with rollback enabled, esp_ota_begin()
     * -> esp_mmu_map() -> esp_cache_freeze_caches_disable_interrupts()
     * asserts a DRAM stack pointer and crashes before any esp_ota_write
     * (see ota_finalize.h). Keep mqtt_mon_pause_polling() /
     * syslog_client_pause(true) before the begin call. */
    esp_err_t begin_err = ota_finalize_begin_ota(update_partition, &handle);
    if (begin_err != ESP_OK) {
        ESP_LOGE(TAG, "ota_finalize_begin_ota failed: %d (%s)", (int)begin_err, esp_err_to_name(begin_err));
        syslog_client_error("ota_finalize_begin_ota failed: %d (%s)", (int)begin_err, esp_err_to_name(begin_err));
        ota_popup_abort();
        mqtt_mon_resume_polling();
        syslog_client_pause(false);
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OTA begin failed", strlen("OTA begin failed"));
    }
    ESP_LOGI(TAG, "ota_finalize_begin_ota OK, handle=%d", (int)handle);
    syslog_client_info("ota_finalize_begin_ota OK, handle=%d", (int)handle);
    /* 1.3.0-rc10: 8 KiB receive buffer (was 4 KiB) so a slow link
     * delivers more per httpd_req_recv() and esp_ota_write().
     * 1.3.1-rc10: PSRAM allocation (see ota_http_start()). */
    if (!s_ota_buf) {
        ESP_LOGE(TAG, "OTA receive buffer not allocated");
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OTA buffer unavailable", strlen("OTA buffer unavailable"));
    }
    char *buf = s_ota_buf;
    size_t received = 0;
    size_t expected = req->content_len;
    int timeouts = 0;
    uint64_t ota_start_us = esp_timer_get_time(); /* 1.3.0-rc10 throughput timing */
    if (expected == 0) {
        esp_ota_abort(handle);
        ota_popup_abort();
        mqtt_mon_resume_polling();
        syslog_client_pause(false);
        httpd_resp_set_type(req, "text/plain");
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_send(req, "OTA needs Content-Length", strlen("OTA needs Content-Length"));
    }
    while (received < expected) {
        int ret = httpd_req_recv(req, buf, OTA_BUF_SIZE);
        if (ret == HTTPD_SOCK_ERR_TIMEOUT) {
            if (++timeouts > 8) {
                ESP_LOGE(TAG, "OTA receive timed out after %u/%u bytes", (uint32_t)received, (uint32_t)expected);
                esp_ota_abort(handle);
                ota_popup_abort();
                mqtt_mon_resume_polling();
                syslog_client_pause(false);
                httpd_resp_set_type(req, "text/plain");
                return httpd_resp_send(req, "OTA receive timed out", strlen("OTA receive timed out"));
            }
            continue;
        }
        if (ret <= 0) {
            ESP_LOGE(TAG, "OTA receive ended early at %u/%u bytes", (uint32_t)received, (uint32_t)expected);
            esp_ota_abort(handle);
            ota_popup_abort();
            mqtt_mon_resume_polling();
            syslog_client_pause(false);
            httpd_resp_set_type(req, "text/plain");
            return httpd_resp_send(req, "OTA incomplete", strlen("OTA incomplete"));
        }
        timeouts = 0;
        if (received + (size_t)ret > expected) {
            ESP_LOGE(TAG, "OTA body longer than Content-Length");
            esp_ota_abort(handle);
            ota_popup_abort();
            mqtt_mon_resume_polling();
            syslog_client_pause(false);
            httpd_resp_set_type(req, "text/plain");
            return httpd_resp_send(req, "OTA length mismatch", strlen("OTA length mismatch"));
        }
        received += (size_t)ret;
        /* 1.3.0-rc10: throughput logging after each write so a slow OTA
         * can be told apart from flash-write latency: bps over elapsed
         * time since the first recv. */
        uint64_t elapsed_ms = (esp_timer_get_time() - ota_start_us) / 1000;
        uint32_t bps = elapsed_ms ? (uint32_t)((received * 1000u) / elapsed_ms) : 0;
        ESP_LOGI(TAG, "OTA received %u/%u bytes elapsed=%llu ms bps=%u", (uint32_t)received, (uint32_t)expected, (unsigned long long)elapsed_ms, bps);
        if (esp_ota_write(handle, buf, ret) != ESP_OK) {
            ESP_LOGE(TAG, "esp_ota_write failed");
            esp_ota_abort(handle);
            ota_popup_abort();
            mqtt_mon_resume_polling();
            syslog_client_pause(false);
            httpd_resp_set_type(req, "text/plain");
            return httpd_resp_send(req, "OTA write failed", strlen("OTA write failed"));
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
        syslog_client_pause(false);
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OTA incomplete", strlen("OTA incomplete"));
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
        syslog_client_pause(false);
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OTA end failed", strlen("OTA end failed"));
    }
    uint64_t total_ms = (esp_timer_get_time() - ota_start_us) / 1000;
    uint32_t avg_bps = total_ms ? (uint32_t)((received * 1000u) / total_ms) : 0;
    ESP_LOGI(TAG, "OTA end OK, total %u bytes, duration %llu ms avg_bps=%u, restarting",
             (uint32_t)received, (unsigned long long)total_ms, avg_bps);
    syslog_client_info("OTA end OK, total %u bytes, duration %llu ms avg_bps=%u, restarting",
                       (uint32_t)received, (unsigned long long)total_ms, avg_bps);
    /* Leave the OTA flag set: the popup stays up through the reboot
     * (fresh boot resets the flag and shows the normal home screen). */
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, "OTA OK, rebooting", strlen("OTA OK, rebooting"));
    vTaskDelay(pdMS_TO_TICKS(100)); /* Flush the response before esp_restart() closes the socket. */
    esp_restart();
    return ESP_OK;
}

/* 1.3.1-rc3: register all four handlers, or fail the whole start.
 * A single register failure (e.g. /version or /syslog_status) must not
 * leave a listening server with missing handlers, and must not set
 * s_server such that the next ota_http_start() returns early. Callers
 * stop the server and clear s_server on failure and retry. */
static esp_err_t register_all_handlers(httpd_handle_t server)
{
    httpd_uri_t version = { .uri = "/version", .method = HTTP_GET, .handler = version_handler };
    esp_err_t version_err = httpd_register_uri_handler(server, &version);
    if (version_err == ESP_OK) ESP_LOGI(TAG, "register /version OK");
    if (version_err != ESP_OK) {
        ESP_LOGE(TAG, "register /version failed: %d (%s)", (int)version_err, esp_err_to_name(version_err));
        return version_err;
    }
    httpd_uri_t ota = { .uri = "/ota", .method = HTTP_POST, .handler = ota_handler };
    esp_err_t ota_err = httpd_register_uri_handler(server, &ota);
    if (ota_err == ESP_OK) ESP_LOGI(TAG, "register /ota OK");
    if (ota_err != ESP_OK) {
        ESP_LOGE(TAG, "register /ota failed: %d (%s)", (int)ota_err, esp_err_to_name(ota_err));
        return ota_err;
    }
    httpd_uri_t syslog_status = { .uri = "/syslog_status", .method = HTTP_GET, .handler = syslog_status_handler };
    esp_err_t syslog_err = httpd_register_uri_handler(server, &syslog_status);
    if (syslog_err == ESP_OK) ESP_LOGI(TAG, "register /syslog_status OK");
    if (syslog_err != ESP_OK) {
        ESP_LOGE(TAG, "register /syslog_status failed: %d (%s)", (int)syslog_err, esp_err_to_name(syslog_err));
        return syslog_err;
    }
    httpd_uri_t syslog_config = { .uri = "/syslog_config", .method = HTTP_POST, .handler = syslog_config_handler };
    esp_err_t syslog_config_err = httpd_register_uri_handler(server, &syslog_config);
    if (syslog_config_err == ESP_OK) ESP_LOGI(TAG, "register /syslog_config OK");
    if (syslog_config_err != ESP_OK) {
        ESP_LOGE(TAG, "register /syslog_config failed: %d (%s)", (int)syslog_config_err, esp_err_to_name(syslog_config_err));
        return syslog_config_err;
    }
    return ESP_OK;
}

void ota_http_start(void)
{
    /* 1.3.1-rc10: allocate the OTA receive buffer in PSRAM (once). */
    if (!s_ota_buf) {
        s_ota_buf = heap_caps_malloc(OTA_BUF_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_ota_buf) {
            ESP_LOGE(TAG, "OTA receive buffer PSRAM allocation failed");
            syslog_client_error("OTA receive buffer PSRAM allocation failed");
        }
    }
    /* Clean up any partial / stale start before retrying: a previous
     * httpd_start that left a listening server without handlers must be
     * stopped and s_server cleared, otherwise the guard below would make
     * a retry a no-op. */
    if (s_server) {
        ESP_LOGW(TAG, "Cleaning up partial httpd server before (re)start");
        httpd_stop(s_server);
        s_server = NULL;
    }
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
    /* 1.3.1-rc3 (fix of rc2): keep max_open_sockets at 10, but only
     * after raising CONFIG_LWIP_MAX_SOCKETS to 16 in display/sdkconfig.defaults.
     * httpd_start() rejects max_open_sockets + 3 > CONFIG_LWIP_MAX_SOCKETS
     * (httpd_main.c: HTTPD_MAX_SOCKETS check) with ESP_ERR_INVALID_ARG, so
     * rc2 with max_open_sockets=10 and the default LWIP_MAX_SOCKETS=10
     * (10 + 3 = 13 > 10) failed on every attempt and left no listener.
     * 10 + 3 = 13 <= 16. recv/send timeouts stay at 120 s (do not lower
     * them). Priority 8 remains above net_task (5) and LVGL adapter (6),
     * below watchdog_heartbeat (11); ota_finalize (6) and device_ping (6)
     * are also below httpd, so httpd is not preempted by long-running tasks. */
    config.max_open_sockets = 10;
    config.task_priority = 8;
    ESP_LOGI(TAG, "httpd_start: free_heap=%d free_internal=%d largest_free_internal=%d stack=%d prio=%d max_open_sockets=%d recv_timeout=%d send_timeout=%d",
             (int)esp_get_free_heap_size(), (int)esp_get_free_internal_heap_size(),
             (int)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (int)config.stack_size, (int)config.task_priority,
             (int)config.max_open_sockets, (int)config.recv_wait_timeout, (int)config.send_wait_timeout);
    /* 1.3.1-rc3: retry the whole start (httpd_start + all handler
     * registrations) up to 3 times with a 1 s delay. A single failure
     * previously left /version and /syslog_status unreachable until the
     * next reboot, even though ping worked and the device was otherwise
     * healthy, and a register failure previously returned without
     * stopping the server. The delay is bounded and does not block the
     * rest of boot beyond ~3 s in the worst case. */
    esp_err_t start_err = ESP_FAIL;
    for (int attempt = 1; attempt <= 3; attempt++) {
        ESP_LOGI(TAG, "httpd_start attempt %d/3: free_internal=%d largest_free_internal=%d", attempt, (int)esp_get_free_internal_heap_size(), (int)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
        s_server = NULL;
        start_err = httpd_start(&s_server, &config);
        if (start_err != ESP_OK) {
            ESP_LOGE(TAG, "httpd_start failed attempt %d/3: %d (%s)",
                     attempt, (int)start_err, esp_err_to_name(start_err));
            syslog_client_error("httpd_start failed attempt %d/3: %d (%s)", attempt, (int)start_err, esp_err_to_name(start_err));
            if (attempt < 3) vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        if (!s_server) {
            ESP_LOGE(TAG, "httpd_start returned ESP_OK but server handle is NULL");
            start_err = ESP_FAIL;
            if (attempt < 3) vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        start_err = register_all_handlers(s_server);
        ESP_LOGI(TAG, "httpd_start attempt %d/3 OK (server handle=%p)", attempt, (void *)s_server);
        if (start_err != ESP_OK) {
            ESP_LOGE(TAG, "register_all_handlers failed attempt %d/3: %d (%s) — stopping server and retrying",
                     attempt, (int)start_err, esp_err_to_name(start_err));
            syslog_client_error("register_all_handlers failed attempt %d/3: %d (%s)",
                                 attempt, (int)start_err, esp_err_to_name(start_err));
            httpd_stop(s_server);
            s_server = NULL;
            if (attempt < 3) vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        break;
    }
    if (start_err != ESP_OK || !s_server) {
        ESP_LOGE(TAG, "httpd_start: all attempts exhausted (last err=%d (%s))",
                 (int)start_err, esp_err_to_name(start_err));
        syslog_client_error("httpd_start: all attempts exhausted (last err=%d (%s))",
                             (int)start_err, esp_err_to_name(start_err));
        return;
    }
    ESP_LOGI(TAG, "OTA HTTP server started on port 80");
    syslog_client_info("OTA HTTP server started on port 80");
}

void ota_http_stop(void)
{
    if (s_server) {
        httpd_stop(s_server);
        s_server = NULL;
    }
}

/* 1.3.1-rc5: if the server never started (3 retries exhausted at
 * boot) or was stopped, restart it from the GOT_IP handler. No-op
 * when a listener is already running or an OTA upload is in
 * flight, so it never disrupts an upload. */
void ota_http_start_if_needed(void)
{
    if (s_server || s_ota_uploading) { ESP_LOGI(TAG, "ota_http_start_if_needed: already running (server=%p uploading=%d), no-op", (void *)s_server, (int)s_ota_uploading); return; }
    ESP_LOGI(TAG, "ota_http_start_if_needed: no listener, (re)starting httpd");
    syslog_client_info("ota_http_start_if_needed: no listener, (re)starting httpd");
    ota_http_start();
}
