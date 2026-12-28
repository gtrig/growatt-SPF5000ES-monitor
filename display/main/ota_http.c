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

static const char *TAG = "ota_http";
static httpd_handle_t s_server = NULL;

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
    ui_set_ota_updating(false);
    ui_set_ota_progress(0);
    ui_set_ota_finalizing(false);
}

/* GET /syslog_status (no PIN — LAN only, like GET /version). Reports
 * effective runtime config and sent/dropped/queued counts. */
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
        return httpd_resp_send(req, "Invalid syslog port", 19);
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
    return httpd_resp_send(req, "Syslog configured", 15);
}

static esp_err_t ota_handler(httpd_req_t *req)
{
    esp_ota_handle_t handle = 0;
    const esp_partition_t *update_partition = esp_ota_get_next_update_partition(NULL);
    if (!update_partition) {
        ESP_LOGE(TAG, "No next OTA partition available");
        syslog_client_error("No next OTA partition available");
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "No OTA partition", 15);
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
        return httpd_resp_send(req, "OTA begin failed", 15);
    }
    ESP_LOGI(TAG, "ota_finalize_begin_ota OK, handle=%d", (int)handle);
    syslog_client_info("ota_finalize_begin_ota OK, handle=%d", (int)handle);
    /* 1.3.0-rc10: 8 KiB receive buffer (was 4 KiB) so a slow link
     * delivers more per httpd_req_recv() and esp_ota_write(). */
    static char buf[8192];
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
                syslog_client_pause(false);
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
            syslog_client_pause(false);
            httpd_resp_set_type(req, "text/plain");
            return httpd_resp_send(req, "OTA incomplete", 14);
        }
        timeouts = 0;
        if (received + (size_t)ret > expected) {
            ESP_LOGE(TAG, "OTA body longer than Content-Length");
            esp_ota_abort(handle);
            ota_popup_abort();
            mqtt_mon_resume_polling();
            syslog_client_pause(false);
            httpd_resp_set_type(req, "text/plain");
            return httpd_resp_send(req, "OTA length mismatch", 19);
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
        syslog_client_pause(false);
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
        syslog_client_pause(false);
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OTA end failed", 13);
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
    /* 1.3.0-rc10: raise the httpd task above net_task (priority 5) so
     * httpd_req_recv() is not starved when LVGL/net/MQTT tasks preempt it.
     * Still below the watchdog heartbeat (11) and ota_finalize (6);
     * recv/send timeouts stay at 120 s (do not lower them). */
    config.task_priority = 8;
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
    httpd_uri_t syslog_status = { .uri = "/syslog_status", .method = HTTP_GET, .handler = syslog_status_handler };
    httpd_uri_t syslog_config = { .uri = "/syslog_config", .method = HTTP_POST, .handler = syslog_config_handler };
    esp_err_t syslog_config_err = httpd_register_uri_handler(s_server, &syslog_config);
    if (syslog_config_err != ESP_OK) {
        ESP_LOGE(TAG, "register /syslog_config failed: %d (%s)", (int)syslog_config_err, esp_err_to_name(syslog_config_err));
        return;
    }
    esp_err_t syslog_err = httpd_register_uri_handler(s_server, &syslog_status);
    if (syslog_err != ESP_OK) {
        ESP_LOGE(TAG, "register /syslog_status failed: %d (%s)", (int)syslog_err, esp_err_to_name(syslog_err));
        return;
    }
    esp_err_t ota_err = httpd_register_uri_handler(s_server, &ota);
    if (ota_err != ESP_OK) {
        ESP_LOGE(TAG, "register /ota failed: %d (%s)", (int)ota_err, esp_err_to_name(ota_err));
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
