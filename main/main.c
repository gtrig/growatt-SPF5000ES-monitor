#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_netif_types.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/uart.h"
#include "esp_system.h"
#include "esp_ota_ops.h"
#include "esp_task_wdt.h"
#include "esp_heap_caps.h"
#include "config.h"
#include "state.h"
#include "growatt_modbus.h"
#include "web_ui.h"
#include "tcp_debug.h"
#include "jk_bms_ble.h"
#include "mqtt_client_app.h"
#include "syslog_client.h"
#include "ota_finalize.h"
#include "boot_diag.h"
#include "wifi_scan.h"
#include "error_log.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "app";

/* P0-5 (v1.1.3) Task watchdog.
 * Timeout: 15000 ms (15 s). Heartbeat source: the dedicated
 * watchdog_heartbeat_task (priority 11, above polling/tcp_debug at 10,
 * wifi_monitor/jk_bms_ble at 8), which adds itself with esp_task_wdt_add()
 * and calls esp_task_wdt_reset() every 1000 ms. The watchdog is fed
 * ONLY from this task -- never from polling_task, the httpd task, or
 * other tasks that may block (Modbus / MQTT / Wi-Fi). Idle tasks on both
 * cores are also subscribed (idle_core_mask=0x3) so a stuck task that
 * starves the idle tasks still trips the watchdog; trigger_panic=true
 * aborts/panics on timeout instead of only logging. */
#define WATCHDOG_TIMEOUT_MS 15000
#define WATCHDOG_HEARTBEAT_MS 1000
#define WATCHDOG_HEARTBEAT_STACK 4096
/* v1.1.11: raise above the NimBLE host task (configMAX_PRIORITIES-4 = 12)
 * so the heartbeat can preempt a busy host task and feed the watchdog
 * even during BLE notification storms / scan churn. */
#define WATCHDOG_HEARTBEAT_PRIORITY 13

/* Deferred watchdog diagnostic queue (1.3.0-rc2): ISR sets a flag only
 * (no locks, no ESP_LOG, no re-entering esp_task_wdt_print_triggered_tasks).
 * The heartbeat task polls the flag and logs it, but trigger_panic=true
 * resets the device before the heartbeat can consume it, so this queue is
 * best-effort documentation of the intended deferred diagnostic; the
 * pre-panic heartbeat diag lines and the persisted last-panic record
 * (panic_capture.c) are the diagnosable signals. */
static volatile uint32_t s_wdt_trigger_count = 0;
static volatile uint64_t s_wdt_trigger_ms = 0;

void esp_task_wdt_isr_user_handler(void)
{
    /* Deferred flag only: diagnostics already printed by the IDF ISR itself.
     * Re-entering esp_task_wdt_print_triggered_tasks() here risks duplicate
     * reporting and lock/SLIST access in ISR context; ESP_LOG / locks are
     * prohibited in ISR context. */
    s_wdt_trigger_count++;
    s_wdt_trigger_ms = app_now_ms();
}

static void watchdog_heartbeat_task(void *arg)
{
    (void)arg;
    esp_err_t add_err = esp_task_wdt_add(NULL);
    if (add_err != ESP_OK) {
        ESP_LOGE(TAG, "watchdog_heartbeat: esp_task_wdt_add failed: %s",
                 esp_err_to_name(add_err));
        syslog_client_error("watchdog_heartbeat: esp_task_wdt_add failed: %s", esp_err_to_name(add_err));
        return;
    }
    ESP_LOGI(TAG, "watchdog_heartbeat subscribed (timeout %d ms)",
             (int)WATCHDOG_TIMEOUT_MS);
    syslog_client_info("watchdog_heartbeat subscribed (timeout %d ms)", (int)WATCHDOG_TIMEOUT_MS);
    uint64_t last_reset_ms = 0;
    uint64_t last_diag_ms = 0;
    uint32_t reset_count = 0;
    uint64_t last_delta_ms = 0;
    while (true) {
        /* Feed the watchdog for this task only. No I/O, no locks, no
         * blocking calls: this is the sole heartbeat source. */
        uint64_t now_ms = app_now_ms();
        if (last_reset_ms != 0) {
            last_delta_ms = now_ms - last_reset_ms;
        }
        last_reset_ms = now_ms;
        reset_count++;
        /* 1.3.2-rc5: RTC breadcrumb (uptime/heap); no NVS, no syslog. */
        boot_diag_breadcrumb_update(NULL);
        esp_err_t reset_err = esp_task_wdt_reset();
        if (reset_err != ESP_OK) {
            ESP_LOGE(TAG, "watchdog_heartbeat: esp_task_wdt_reset failed: %s (%d) uptime=%llu reset_count=%u last_delta=%llu",
                     esp_err_to_name(reset_err), (int)reset_err,
                     (unsigned long long)now_ms, reset_count, (unsigned long long)last_delta_ms);
            syslog_client_error("watchdog_heartbeat: esp_task_wdt_reset failed: %s (%d) uptime=%llu reset_count=%u last_delta=%llu",
                                esp_err_to_name(reset_err), (int)reset_err,
                                (unsigned long long)now_ms, reset_count, (unsigned long long)last_delta_ms);
        }
        if (s_wdt_trigger_count > 0) {
            ESP_LOGW(TAG, "watchdog ISR deferred diagnostic: trigger_count=%u last_trigger_ms=%llu (panic may reset before consumption)",
                     s_wdt_trigger_count, (unsigned long long)s_wdt_trigger_ms);
            syslog_client_warn("watchdog ISR deferred diagnostic: trigger_count=%u last_trigger_ms=%llu (panic may reset before consumption)",
                               s_wdt_trigger_count, (unsigned long long)s_wdt_trigger_ms);
            s_wdt_trigger_count = 0;
        }
        bool anomalous = last_delta_ms > 1100;
        if (anomalous || (last_diag_ms == 0 || now_ms - last_diag_ms >= 10000)) {
            last_diag_ms = now_ms;
            esp_err_t status = esp_task_wdt_status(NULL);
            ESP_LOGW(TAG, "watchdog heartbeat diag: uptime=%llu reset_count=%u last_delta=%llu ms free_heap=%u largest_free=%u status=%s (%d) anomalous=%d",
                     (unsigned long long)now_ms, reset_count, (unsigned long long)last_delta_ms,
                     esp_get_free_internal_heap_size(), heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                     esp_err_to_name(status), (int)status, (int)anomalous);
            syslog_client_warn("watchdog heartbeat diag: uptime=%llu reset_count=%u last_delta=%llu ms free_heap=%u largest_free=%u status=%s (%d) anomalous=%d",
                               (unsigned long long)now_ms, reset_count, (unsigned long long)last_delta_ms,
                               esp_get_free_internal_heap_size(), heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                               esp_err_to_name(status), (int)status, (int)anomalous);
        }
        vTaskDelay(WATCHDOG_HEARTBEAT_MS / portTICK_PERIOD_MS);
    }
}

static void watchdog_init(void)
{
    esp_task_wdt_config_t config = {
        .timeout_ms = WATCHDOG_TIMEOUT_MS,
        .idle_core_mask = (1 << 0) | (1 << 1),
        .trigger_panic = true,
    };
    ESP_LOGI(TAG, "watchdog config: timeout=%d ms, idle_core_mask=0x%02x, trigger_panic=%d, heartbeat_priority=%d, heartbeat_stack=%d",
              (int)WATCHDOG_TIMEOUT_MS, (int)config.idle_core_mask, (int)config.trigger_panic,
              WATCHDOG_HEARTBEAT_PRIORITY, WATCHDOG_HEARTBEAT_STACK);
    syslog_client_info("watchdog config: timeout=%d ms, idle_core_mask=0x%02x, trigger_panic=%d, heartbeat_priority=%d, heartbeat_stack=%d",
                       (int)WATCHDOG_TIMEOUT_MS, (int)config.idle_core_mask, (int)config.trigger_panic,
                       WATCHDOG_HEARTBEAT_PRIORITY, WATCHDOG_HEARTBEAT_STACK);
    esp_err_t init_err = esp_task_wdt_init(&config);
    if (init_err == ESP_ERR_INVALID_STATE) {
        /* Already initialized (e.g. CONFIG_ESP_TASK_WDT_INIT was set);
         * reconfigure to the P0-5 timeout / panic behaviour. */
        ESP_LOGW(TAG, "watchdog already initialized, reconfiguring to %d ms",
                 (int)WATCHDOG_TIMEOUT_MS);
        init_err = esp_task_wdt_reconfigure(&config);
    }
    if (init_err != ESP_OK) {
        ESP_LOGE(TAG, "watchdog_init failed: %s", esp_err_to_name(init_err));
        syslog_client_error("watchdog_init failed: %s", esp_err_to_name(init_err));
        return;
    }
    ESP_LOGI(TAG, "task watchdog initialized: timeout %d ms, idle cores 0/1, panic on timeout",
              (int)WATCHDOG_TIMEOUT_MS);
    syslog_client_info("task watchdog initialized: timeout %d ms, idle cores 0/1, panic on timeout",
                       (int)WATCHDOG_TIMEOUT_MS);
    BaseType_t ret = xTaskCreate(watchdog_heartbeat_task, "watchdog_heartbeat",
                                 WATCHDOG_HEARTBEAT_STACK, NULL,
                                 WATCHDOG_HEARTBEAT_PRIORITY, NULL);
    if (ret != pdPASS) {
        ESP_LOGE(TAG, "watchdog_heartbeat creation failed: %d (stack=%d priority=%d)",
                 (int)ret, WATCHDOG_HEARTBEAT_STACK, WATCHDOG_HEARTBEAT_PRIORITY);
        syslog_client_error("watchdog_heartbeat creation failed: %d (stack=%d priority=%d)",
                            (int)ret, WATCHDOG_HEARTBEAT_STACK, WATCHDOG_HEARTBEAT_PRIORITY);
    } else {
        ESP_LOGI(TAG, "watchdog_heartbeat created: stack=%d priority=%d",
                 WATCHDOG_HEARTBEAT_STACK, WATCHDOG_HEARTBEAT_PRIORITY);
        syslog_client_info("watchdog_heartbeat created: stack=%d priority=%d",
                           WATCHDOG_HEARTBEAT_STACK, WATCHDOG_HEARTBEAT_PRIORITY);
    }
}

static bool s_wifi_sta_attempted = false;
static bool s_wifi_sta_got_ip = false;
static bool s_wifi_fallback_done = false;
static volatile bool s_wifi_sta_disconnected = false;
static uint64_t s_ap_retry_started_ms = 0;
static bool s_ap_retry_armed = false;
static int s_sta_reconnects = 0;
static uint64_t s_sta_reconnect_at_ms = 0;

/* Each disconnect/reconnect path formats several serial and syslog lines and
 * may run the whole AP fallback; 2048 bytes overflowed. Internal RAM. */
#define WIFI_MONITOR_STACK 4096

/* Set while esp_restart() runs its shutdown handlers. The Wi-Fi driver's own
 * handler stops Wi-Fi, which looks like a dropped connection. */
static volatile bool s_restarting = false;

static void wifi_monitor_shutdown(void)
{
    s_restarting = true;
}

static void wifi_fallback_to_ap(void);

/* Wi-Fi failsafe (v1.1.14, gated by FAILSAFE_OUTPUT). Triggered only on a
 * Wi-Fi STA failure transition — first disconnect consumed by
 * wifi_monitor_task() or retries exhausted in wifi_fallback_to_ap() —
 * never on every poll and never during OTA (polling_is_paused()). It
 * queues an async write of holding[0] = 0x0000 only when the last poll
 * saw holding_valid and holding[0] == 0x0100 (output disabled) and
 * polling is enabled. Throttled to at most one attempt per 30 s and
 * guards against a write already pending via write_is_pending(). */
#define WIFI_FAILSAFE_THROTTLE_MS 30000
static uint64_t s_last_failsafe_ms = 0;

static void wifi_failsafe_reenable_output(void)
{
    if (!FAILSAFE_OUTPUT) {
        return;
    }
    if (!g_state) {
        return;
    }
    if (polling_is_paused()) {
        return;
    }
    if (!polling_is_enabled()) {
        return;
    }
    if (write_is_pending()) {
        ESP_LOGW(TAG, "Wi-Fi failsafe: write already pending, skipping");
        app_state_log("Wi-Fi failsafe: write already pending, skipping");
        return;
    }
    uint64_t now_ms = app_now_ms();
    if ((now_ms - s_last_failsafe_ms) < WIFI_FAILSAFE_THROTTLE_MS) {
        return;
    }
    app_state_take_lock();
    bool holding_valid = g_state->growatt.holding_valid;
    uint16_t holding0 = g_state->growatt.holding[0];
    bool sta_connected = g_state->wifi_sta_connected;
    app_state_give_lock();
    if (!holding_valid || holding0 != 0x0100 || sta_connected) {
        return;
    }
    /* Mark the attempt before queuing so duplicate calls within 30 s are
     * suppressed even if the queue attempt fails. */
    s_last_failsafe_ms = now_ms;
    ESP_LOGW(TAG, "Wi-Fi failsafe: output disabled (holding[0]=0x0100), re-enabling output");
    app_state_log("Wi-Fi failsafe: output disabled (holding[0]=0x0100), re-enabling output");
    if (inverter_write_holding_async(0, 0x0000)) {
        ESP_LOGW(TAG, "Wi-Fi failsafe: queued holding[0] = 0x0000");
        app_state_log("Wi-Fi failsafe: queued holding[0] = 0x0000");
        syslog_client_device_warn("Wi-Fi failsafe re-enabling inverter output");
    } else {
        ESP_LOGW(TAG, "Wi-Fi failsafe: failed to queue holding[0] = 0x0000 (write pending or disabled)");
        app_state_log("Wi-Fi failsafe: failed to queue holding[0] = 0x0000");
    }
}

static void wifi_monitor_task(void *arg)
{
    while (true) {
        if (s_wifi_sta_disconnected && !s_restarting) {
            s_wifi_sta_disconnected = false;
            /* First STA disconnect is a Wi-Fi failure transition: try the
             * FAILSAFE_OUTPUT re-enable at most once per 30 s (throttled in
             * wifi_failsafe_reenable_output()). Do not call it here on
             * every poll — only when a disconnect is consumed, and again
             * from wifi_fallback_to_ap() when retries are exhausted. */
            if (s_wifi_sta_attempted && !s_wifi_fallback_done) {
                wifi_failsafe_reenable_output();
            }
            /* Retry the first join a few times before the recovery AP.
             * The AP then reboots on AP_STA_RETRY_REBOOT_MS so the next boot
             * can try the configured home Wi-Fi again. */
            if (s_wifi_sta_attempted && !s_wifi_sta_got_ip && !s_wifi_fallback_done) {
                uint64_t now_ms = app_now_ms();
                if (now_ms < s_sta_reconnect_at_ms) {
                    s_wifi_sta_disconnected = true;
                } else if (s_sta_reconnects < STA_RECONNECT_MAX) {
                    s_sta_reconnects++;
                    s_sta_reconnect_at_ms = now_ms + STA_RECONNECT_GAP_MS;
                    ESP_LOGW(TAG, "STA join failed, retry %d/%d", s_sta_reconnects, STA_RECONNECT_MAX);
                    syslog_client_warn("STA join failed, retry %d/%d", s_sta_reconnects, STA_RECONNECT_MAX);
                    app_state_log("Wi-Fi join failed, retrying (%d/%d)", s_sta_reconnects, STA_RECONNECT_MAX);
                    esp_err_t conn_err = esp_wifi_connect();
                    ESP_LOGW(TAG, "esp_wifi_connect() for join retry %d/%d returned: %s (%d)",
                             s_sta_reconnects, STA_RECONNECT_MAX, esp_err_to_name(conn_err), (int)conn_err);
                    syslog_client_warn("esp_wifi_connect() for join retry %d/%d returned: %s (%d)",
                                       s_sta_reconnects, STA_RECONNECT_MAX, esp_err_to_name(conn_err), (int)conn_err);
                } else {
                    ESP_LOGW(TAG, "STA join failed, switching to AP: retries=%d/%d (exhausted)", s_sta_reconnects, STA_RECONNECT_MAX);
                    syslog_client_warn("STA join failed, switching to AP: retries=%d/%d (exhausted)", s_sta_reconnects, STA_RECONNECT_MAX);
                    wifi_fallback_to_ap();
                }
            } else if (s_wifi_sta_attempted && s_wifi_sta_got_ip && !s_wifi_fallback_done) {
                uint64_t now_ms = app_now_ms();
                if (now_ms < s_sta_reconnect_at_ms) {
                    s_wifi_sta_disconnected = true;
                } else if (s_sta_reconnects < STA_RECONNECT_MAX) {
                    s_sta_reconnects++;
                    s_sta_reconnect_at_ms = now_ms + STA_RECONNECT_GAP_MS;
                    ESP_LOGW(TAG, "STA dropped, reconnect %d/%d", s_sta_reconnects, STA_RECONNECT_MAX);
                    syslog_client_warn("STA dropped, reconnect %d/%d", s_sta_reconnects, STA_RECONNECT_MAX);
                    app_state_log("Wi-Fi dropped, reconnecting (%d/%d)", s_sta_reconnects, STA_RECONNECT_MAX);
                    esp_err_t conn_err = esp_wifi_connect();
                    ESP_LOGW(TAG, "esp_wifi_connect() for reconnect %d/%d returned: %s (%d)",
                             s_sta_reconnects, STA_RECONNECT_MAX, esp_err_to_name(conn_err), (int)conn_err);
                    syslog_client_warn("esp_wifi_connect() for reconnect %d/%d returned: %s (%d)",
                                       s_sta_reconnects, STA_RECONNECT_MAX, esp_err_to_name(conn_err), (int)conn_err);
                } else {
                    ESP_LOGW(TAG, "STA reconnect failed, switching to AP: retries=%d/%d (exhausted) got_ip=%d", s_sta_reconnects, STA_RECONNECT_MAX, (int)s_wifi_sta_got_ip);
                    syslog_client_warn("STA reconnect failed, switching to AP: retries=%d/%d (exhausted) got_ip=%d", s_sta_reconnects, STA_RECONNECT_MAX, (int)s_wifi_sta_got_ip);
                    s_wifi_sta_got_ip = false;
                    wifi_fallback_to_ap();
                }
            } else {
                ESP_LOGI(TAG, "STA disconnect ignored (already in AP)");
            }
        }
        if (s_ap_retry_armed && s_wifi_sta_attempted && s_wifi_fallback_done && !s_wifi_sta_got_ip) {
            uint64_t now_ms = app_now_ms();
            if ((now_ms - s_ap_retry_started_ms) >= AP_STA_RETRY_REBOOT_MS) {
                ESP_LOGW(TAG, "AP fallback retry: rebooting to join the configured Wi-Fi (elapsed %llu ms, armed=%d)", (unsigned long long)(now_ms - s_ap_retry_started_ms), (int)s_ap_retry_armed);
                app_state_log("AP fallback: rebooting to retry configured Wi-Fi");
                vTaskDelay(200 / portTICK_PERIOD_MS);
                esp_restart();
            }
        }
        vTaskDelay(100 / portTICK_PERIOD_MS);
    }
}
static void wifi_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        esp_netif_ip_info_t *info = event ? &event->ip_info : NULL;
        if (info) {
            ESP_LOGI(TAG, "STA got IP: %d.%d.%d.%d",
                     esp_ip4_addr_get_byte(&info->ip, 0), esp_ip4_addr_get_byte(&info->ip, 1),
                     esp_ip4_addr_get_byte(&info->ip, 2), esp_ip4_addr_get_byte(&info->ip, 3));
            syslog_client_info("STA got IP: %d.%d.%d.%d",
                               esp_ip4_addr_get_byte(&info->ip, 0), esp_ip4_addr_get_byte(&info->ip, 1),
                               esp_ip4_addr_get_byte(&info->ip, 2), esp_ip4_addr_get_byte(&info->ip, 3));
            s_wifi_sta_got_ip = true;
            s_sta_reconnects = 0;
            s_sta_reconnect_at_ms = 0;
            error_clock_start();
            if (g_state) {
                app_state_take_lock();
                snprintf(g_state->wifi_mode, sizeof(g_state->wifi_mode), "STA");
                g_state->wifi_sta_connected = true;
                snprintf(g_state->wifi_sta_ip, sizeof(g_state->wifi_sta_ip), "%d.%d.%d.%d",
                          esp_ip4_addr_get_byte(&info->ip, 0), esp_ip4_addr_get_byte(&info->ip, 1),
                          esp_ip4_addr_get_byte(&info->ip, 2), esp_ip4_addr_get_byte(&info->ip, 3));
                app_state_give_lock();
            }
            /* Do not start MQTT here: the event handler runs in the
             * Wi-Fi task. Notify only; mqtt_client_service() (polling
             * task) starts it once Wi-Fi is ready. This defers the
             * initial start until an IP is available (v1.1.8). */
            mqtt_client_notify_wifi_ready();
        }
    }
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_event_sta_disconnected_t *disc = (wifi_event_sta_disconnected_t *)event_data;
        uint8_t reason = disc ? disc->reason : 0xff;
        int8_t rssi = disc ? disc->rssi : 0;
        char ssid[32] = {0};
        if (disc && disc->ssid_len > 0 && disc->ssid_len < sizeof(ssid)) {
            memcpy(ssid, disc->ssid, disc->ssid_len);
            ssid[disc->ssid_len] = '\0';
        }
        char bssid[18] = {0};
        if (disc) {
            snprintf(bssid, sizeof(bssid), "%02x:%02x:%02x:%02x:%02x:%02x",
                     disc->bssid[0], disc->bssid[1], disc->bssid[2], disc->bssid[3], disc->bssid[4], disc->bssid[5]);
        }
        uint64_t now_ms = app_now_ms();
        static uint32_t s_disconnect_count = 0;
        static uint64_t s_last_disconnect_log_ms = 0;
        s_disconnect_count++;
        bool should_log = s_disconnect_count <= 3 || now_ms - s_last_disconnect_log_ms >= 10000;
        if (should_log) {
            s_last_disconnect_log_ms = now_ms;
            ESP_LOGW(TAG, "STA disconnected: reason=%d rssi=%d ssid=%s bssid=%s got_ip=%d attempted=%d fallback=%d disconnects=%u",
                     (int)reason, (int)rssi, ssid, bssid,
                     (int)s_wifi_sta_got_ip, (int)s_wifi_sta_attempted, (int)s_wifi_fallback_done, s_disconnect_count);
            syslog_client_warn("STA disconnected: reason=%d rssi=%d ssid=%s bssid=%s got_ip=%d attempted=%d fallback=%d disconnects=%u",
                               (int)reason, (int)rssi, ssid, bssid,
                               (int)s_wifi_sta_got_ip, (int)s_wifi_sta_attempted, (int)s_wifi_fallback_done, s_disconnect_count);
            app_state_log("STA disconnected: reason=%d rssi=%d disconnects=%u",
                          (int)reason, (int)rssi, s_disconnect_count);
        }
        if (g_state) {
            app_state_take_lock();
            g_state->wifi_sta_connected = false;
            app_state_give_lock();
        }
        /* Do not call esp_wifi_connect() or delay here: the event handler runs
         * in the Wi-Fi task and blocking it causes profile thrash
         * (wifi:new:<1,0> / <1,1> flapping). Defer to the monitor task. */
        if (s_wifi_sta_attempted && !s_wifi_fallback_done) {
            s_wifi_sta_disconnected = true;
        }
    }
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_AP_STACONNECTED) {
        ESP_LOGI(TAG, "Station joined");
        syslog_client_info("Station joined");
    }
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_AP_STADISCONNECTED) {
        ESP_LOGI(TAG, "Station left");
        syslog_client_info("Station left");
    }
}

/* Mark a poll chunk failure as stale: clear the relevant validity flag,
 * record the Modbus error, and bump failure_count. Applied to every chunk
 * (input 45-89, input 90-97, holding 0-44, holding 45-89, holding 90-112),
 * not just the first chunk. The error text is copied under the lock, then
 * logged after unlocking so a later request does not overwrite it. */
static void poll_chunk_failed(bool input_chunk, const char *label, uint64_t start_ms)
{
    uint64_t elapsed_ms = start_ms ? app_now_ms() - start_ms : 0;
    char error_text[128];
    app_state_take_lock();
    if (input_chunk) {
        g_state->growatt.input_valid = false;
    } else {
        g_state->growatt.holding_valid = false;
    }
    g_state->growatt.modbus_online = false;
    g_state->growatt.failure_count++;
    snprintf(g_state->growatt.last_error, sizeof(g_state->growatt.last_error), "%s", g_state->modbus.last_error);
    strncpy(error_text, g_state->modbus.last_error, sizeof(error_text) - 1);
    error_text[sizeof(error_text) - 1] = '\0';
    app_state_give_lock();
    app_state_log("%s failed after %llu ms: %s", label, (unsigned long long)elapsed_ms, error_text);
    ESP_LOGW(TAG, "%s failed after %llu ms: %s", label, (unsigned long long)elapsed_ms, error_text);
    /* Syslog (v1.1.15): forward poll failures (WARN-level, no payload). */
    syslog_client_warn("%s failed after %llu ms: %s", label, (unsigned long long)elapsed_ms, error_text);
}

/* 1.3.0-rc6: per-chunk diagnostic after each Modbus transaction completes,
 * outside any blocking UART I/O. Logs result, duration, raw_count and
 * last_error so a no-inverter timeout (MB_ERR_TIMEOUT, raw=0) is
 * diagnosable from GET /status.json / syslog without a panic. */
static void poll_chunk_diag(const char *label, modbus_result_t result, uint64_t duration_ms)
{
    char error_text[128];
    if (g_state) {
        strncpy(error_text, g_state->modbus.last_error, sizeof(error_text) - 1);
        error_text[sizeof(error_text) - 1] = '\0';
    } else {
        error_text[0] = '\0';
    }
    if (result == MB_OK) {
        ESP_LOGI(TAG, "Chunk diag: %s result=%d duration=%llu ms raw=%d error=%s",
                 label, (int)result, (unsigned long long)duration_ms,
                 g_state ? g_state->modbus.last_raw_count : 0, error_text);
        syslog_client_info("Chunk diag: %s result=%d duration=%llu ms raw=%d error=%s",
                           label, (int)result, (unsigned long long)duration_ms,
                           g_state ? g_state->modbus.last_raw_count : 0, error_text);
    } else {
        ESP_LOGW(TAG, "Chunk diag: %s result=%d duration=%llu ms raw=%d error=%s",
                 label, (int)result, (unsigned long long)duration_ms,
                 g_state ? g_state->modbus.last_raw_count : 0, error_text);
        syslog_client_warn("Chunk diag: %s result=%d duration=%llu ms raw=%d error=%s",
                           label, (int)result, (unsigned long long)duration_ms,
                           g_state ? g_state->modbus.last_raw_count : 0, error_text);
    }
    /* 1.3.0-rc6: feed the TWDT after each chunk so a long Modbus wait
     * (900 ms gap + 1000 ms timeout) never starves the idle task. */
    esp_task_wdt_reset();
}

void poll_once(void)
{
    /* Refuse to touch UART1 while polling is stopped (e.g. during OTA). */
    if (!s_polling_enabled) {
        return;
    }
    uint64_t start_ms = app_now_ms();
    int failed_chunks = 0;

    /* Input registers 0..97 in 45-word chunks (0-44, 45-89, 90-97).
     * The first chunk is the live-verified set; the extra chunks provide
     * the energy counters (48-63, 64-67, 69-70, 77-78, 81-82, 85-88, 92-95)
     * used by the growatt/metrics MQTT payload. The global gap is tracked
     * in modbus_client_t.last_request_tick by the Modbus layer, so the first
     * read and every chunk wait via modbus_wait_for_gap() (not a local
     * last_request_ms). */
    uint16_t input_buf[45];
    uint64_t chunk_start_ms = app_now_ms();
    modbus_wait_for_gap(&g_state->modbus);
    modbus_result_t r1 = modbus_read_input_registers(&g_state->modbus, 0, 45, input_buf);
    uint64_t chunk_ms = app_now_ms() - chunk_start_ms;
    poll_chunk_diag("Input poll 0-44", r1, chunk_ms);
    if (r1 == MB_OK) {
        app_state_take_lock();
        memcpy(g_state->growatt.input, input_buf, sizeof(input_buf));
        g_state->growatt.input_valid = true;
        g_state->growatt.modbus_online = true;
        g_state->growatt.last_input_ms = start_ms;
        g_state->growatt.last_poll_ms = start_ms;
        g_state->growatt.poll_count++;
        g_state->growatt.last_error[0] = '\0';
        app_state_give_lock();
        error_log_note_growatt(input_buf[40], input_buf[41], input_buf[42]);
        app_state_log("Input poll OK (%llu ms): status=%s (%u), battery raw=%u, SOC=%u%%",
                      (unsigned long long)chunk_ms,
                      growatt_system_status_text(input_buf[0]), input_buf[0], input_buf[17], input_buf[18]);
        syslog_client_info("Input poll OK (%llu ms): status=%s (%u), battery raw=%u, SOC=%u%%",
                           (unsigned long long)chunk_ms,
                           growatt_system_status_text(input_buf[0]), input_buf[0], input_buf[17], input_buf[18]);
    } else {
        failed_chunks++;
        poll_chunk_failed(true, "Input poll", chunk_start_ms);
    }

    /* Second chunk: 45..89 (45 words) */
    uint16_t input_buf2[45];
    chunk_start_ms = app_now_ms();
    modbus_wait_for_gap(&g_state->modbus);
    modbus_result_t r2nd = modbus_read_input_registers(&g_state->modbus, 45, 45, input_buf2);
    bool ok2 = (r2nd == MB_OK);
    chunk_ms = app_now_ms() - chunk_start_ms;
    poll_chunk_diag("Input chunk 45-89", r2nd, chunk_ms);
    if (ok2) {
        app_state_take_lock();
        memcpy(&g_state->growatt.input[45], input_buf2, sizeof(input_buf2));
        app_state_give_lock();
        ESP_LOGI(TAG, "Input chunk 45-89 OK (%llu ms)", (unsigned long long)chunk_ms);
        syslog_client_info("Input chunk 45-89 OK (%llu ms)", (unsigned long long)chunk_ms);
    } else {
        failed_chunks++;
        poll_chunk_failed(true, "Input chunk 45-89", chunk_start_ms);
    }
    /* Third chunk: 90..97 (8 words) */
    uint16_t input_buf3[8];
    chunk_start_ms = app_now_ms();
    modbus_wait_for_gap(&g_state->modbus);
    modbus_result_t r3rd = modbus_read_input_registers(&g_state->modbus, 90, 8, input_buf3);
    bool ok3 = (r3rd == MB_OK);
    chunk_ms = app_now_ms() - chunk_start_ms;
    poll_chunk_diag("Input chunk 90-97", r3rd, chunk_ms);
    if (ok3) {
        app_state_take_lock();
        memcpy(&g_state->growatt.input[90], input_buf3, sizeof(input_buf3));
        app_state_give_lock();
        ESP_LOGI(TAG, "Input chunk 90-97 OK (%llu ms)", (unsigned long long)chunk_ms);
        syslog_client_info("Input chunk 90-97 OK (%llu ms)", (unsigned long long)chunk_ms);
    } else {
        failed_chunks++;
        poll_chunk_failed(true, "Input chunk 90-97", chunk_start_ms);
    }

    /* Holding registers 0..44 */
    chunk_start_ms = app_now_ms();
    modbus_wait_for_gap(&g_state->modbus);
    uint16_t holding_buf[45];
    modbus_result_t r2 = modbus_read_holding_registers(&g_state->modbus, 0, 45, holding_buf);
    chunk_ms = app_now_ms() - chunk_start_ms;
    poll_chunk_diag("Holding poll 0-44", r2, chunk_ms);
    if (r2 == MB_OK) {
        app_state_take_lock();
        memcpy(g_state->growatt.holding, holding_buf, sizeof(holding_buf));
        g_state->growatt.holding_valid = true;
        g_state->growatt.last_holding_ms = app_now_ms();
        app_state_give_lock();
        app_state_log("Holding poll OK (%llu ms): output_config=%u, battery_type=%u, DTC=%u, com_addr=%u",
                      (unsigned long long)chunk_ms,
                      holding_buf[1], holding_buf[39], holding_buf[43], holding_buf[30]);
        syslog_client_info("Holding poll OK (%llu ms): output_config=%u, battery_type=%u, DTC=%u, com_addr=%u",
                           (unsigned long long)chunk_ms,
                           holding_buf[1], holding_buf[39], holding_buf[43], holding_buf[30]);
    } else {
        failed_chunks++;
        poll_chunk_failed(false, "Holding poll", chunk_start_ms);
    }

    chunk_start_ms = app_now_ms();
    modbus_wait_for_gap(&g_state->modbus);
    uint16_t holding_ext[45];
    bool ext_ok = false;
    modbus_result_t r_ext = modbus_read_holding_registers(&g_state->modbus, 45, 45, holding_ext);
    poll_chunk_diag("Holding poll 45-89", r_ext, app_now_ms() - chunk_start_ms);
    if (r_ext == MB_OK) {
        app_state_take_lock();
        memcpy(&g_state->growatt.holding[45], holding_ext, sizeof(holding_ext));
        app_state_give_lock();
        modbus_wait_for_gap(&g_state->modbus);
        uint16_t holding_tail[23];
        chunk_start_ms = app_now_ms();
        modbus_result_t r_tail = modbus_read_holding_registers(&g_state->modbus, 90, 23, holding_tail);
        poll_chunk_diag("Holding poll 90-112", r_tail, app_now_ms() - chunk_start_ms);
        if (r_tail == MB_OK) {
            app_state_take_lock();
            memcpy(&g_state->growatt.holding[90], holding_tail, sizeof(holding_tail));
            g_state->growatt.holding_ext_valid = true;
            app_state_give_lock();
            ext_ok = true;
            ESP_LOGI(TAG, "Holding poll 90-112 OK (%llu ms)", (unsigned long long)(app_now_ms() - chunk_start_ms));
            syslog_client_info("Holding poll 90-112 OK (%llu ms)", (unsigned long long)(app_now_ms() - chunk_start_ms));
        } else {
            failed_chunks++;
            poll_chunk_failed(false, "Holding poll 90-112", chunk_start_ms);
        }
    } else {
        failed_chunks++;
        poll_chunk_failed(false, "Holding poll 45-89", chunk_start_ms);
    }
    if (!ext_ok) {
        app_state_take_lock();
        g_state->growatt.holding_ext_valid = false;
        app_state_give_lock();
    }

    uint64_t duration_ms = app_now_ms() - start_ms;
    uint32_t poll_count = 0, failure_count = 0, poll_successes = 0;
    app_state_take_lock();
    g_state->growatt.last_poll_duration_ms = duration_ms;
    if (failed_chunks == 0) {
        g_state->growatt.poll_successes++;
    } else {
        g_state->growatt.poll_failures++;
    }
    poll_count = g_state->growatt.poll_count;
    failure_count = g_state->growatt.failure_count;
    poll_successes = g_state->growatt.poll_successes;
    app_state_give_lock();
    if (failed_chunks != 0) {
        ESP_LOGW(TAG, "Poll completed with %d failed chunks in %llu ms (poll_count=%u failures=%u successes=%u)",
                 failed_chunks, (unsigned long long)duration_ms,
                 poll_count, failure_count, poll_successes);
        syslog_client_warn("Poll completed with %d failed chunks in %llu ms (poll_count=%u failures=%u successes=%u)",
                           failed_chunks, (unsigned long long)duration_ms,
                           poll_count, failure_count, poll_successes);
    }

    /* Publish unconditionally: mqtt_client_publish_*() check
     * connected/handle themselves and count dropped-disconnected
     * attempts, so a disconnected poll cycle is visible in
     * GET /mqtt_status and the log instead of being silently skipped. */
    mqtt_client_publish_begin();
    boot_diag_breadcrumb_update("mqtt_status");
    mqtt_client_publish_status(&g_state->mqtt_client);
    boot_diag_breadcrumb_update("mqtt_holding");
    mqtt_client_publish_holding(&g_state->mqtt_client);
    boot_diag_breadcrumb_update("mqtt_jk");
    mqtt_client_publish_jk_bms(&g_state->mqtt_client);
}

/* Device-channel syslog events, sent only when a value changes. Called by
 * polling_task after each poll. Any failed chunk marks Modbus offline for
 * that poll; the first poll after boot reports online but not offline. */
static void report_inverter_transitions(void)
{
    static int s_prev_modbus_online = -1;
    static int s_prev_status = -1;
    static int s_prev_output = -1;   /* -1 until holding[0] has been read */

    app_state_take_lock();
    int online = g_state->growatt.modbus_online ? 1 : 0;
    int status = g_state->growatt.input_valid ? g_state->growatt.input[0] : s_prev_status;
    int output = s_prev_output;
    if (g_state->growatt.holding_valid) output = (g_state->growatt.holding[0] != 0x0100) ? 1 : 0;
    app_state_give_lock();

    if (online != s_prev_modbus_online) {
        if (online) syslog_client_device_info("Growatt Modbus online");
        else if (s_prev_modbus_online != -1) syslog_client_device_warn("Growatt Modbus offline");
        s_prev_modbus_online = online;
    }
    if (status != -1 && (status != s_prev_status || output != s_prev_output)) {
        syslog_client_device_info("Growatt status=%u output=%s", (unsigned)status,
                                  output < 0 ? "unknown" : (output ? "on" : "off"));
        s_prev_status = status;
        s_prev_output = output;
    }
}

/* 1.3.0-rc6 polling watchdog audit: worst-case poll_once() is ~9.5 s
 * (5 chunks x (900 ms gap + 1000 ms response timeout)) plus
 * mqtt_client_service(). No portENTER_CRITICAL / app_state_lock /
 * mqtt_lock is held during blocking UART I/O in modbus_wait_for_gap(),
 * read_header_scan() or read_exact(); locks are held only around
 * short memcpy() after a read returns. polling_uart_begin()/end()
 * are flag-only. The rc5 panic loop was the IWDT (800 ms default with
 * SPIRAM) firing before a legit Modbus poll completed, plus
 * uart_flush_input() blocking on rx_mux/portMAX_DELAY; 1.3.0-rc6
 * raises CONFIG_ESP_INT_WDT_TIMEOUT_MS to 3000, removes the blocking
 * flush, and polls buffered data with vTaskDelay(1). */
static void polling_task(void *arg)
{
    /* 1.3.0-rc6: subscribe polling_task to the TWDT and feed it on every
     * loop iteration, so a long Modbus wait (900 ms gap + 1000 ms timeout
     * per chunk, ~9.5 s worst case) does not starve the idle task /
     * heartbeat. The heartbeat (priority 13) still preempts polling
     * (priority 10) during vTaskDelay in the non-blocking UART reads.
     * idle_core_mask remains 0x3 (both cores monitored); trigger_panic
     * remains true — do not disable it without a replacement. */
    esp_task_wdt_add(NULL);
    ESP_LOGI(TAG, "polling_task subscribed to TWDT");
    /* 1.3.0-rc6: delay the first poll_once() by 2 s so Wi-Fi/MQTT/HTTP
     * are up before the first Modbus read; avoids a first-poll IWDT
     * panic before readiness. */
    static bool s_first_poll_delay_done = false;
    if (!s_first_poll_delay_done) {
        ESP_LOGI(TAG, "polling_task: delaying first poll_once() by 2000 ms for Wi-Fi/MQTT/HTTP readiness");
        syslog_client_info("polling_task: delaying first poll_once() by 2000 ms for Wi-Fi/MQTT/HTTP readiness");
        vTaskDelay(pdMS_TO_TICKS(2000));
        esp_task_wdt_reset();
        s_first_poll_delay_done = true;
    }
    app_state_log("Polling task started");
    syslog_client_info("Polling task started");
    uint64_t last_loop_start_ms = 0;
    uint64_t last_service_ms = 0;
    static uint64_t s_last_loop_diag_ms = 0;
    while (true) {
        uint64_t loop_start_ms = app_now_ms();
        if (last_loop_start_ms != 0) {
            uint64_t loop_ms = loop_start_ms - last_loop_start_ms;
            if (loop_ms > 1100 && (s_last_loop_diag_ms == 0 || loop_start_ms - s_last_loop_diag_ms >= 10000)) {
                s_last_loop_diag_ms = loop_start_ms;
                ESP_LOGW(TAG, "polling_task loop duration: %llu ms (previous loop, service took %llu ms)",
                         (unsigned long long)loop_ms, (unsigned long long)(last_loop_start_ms - last_service_ms));
                syslog_client_warn("polling_task loop duration: %llu ms (previous loop, service took %llu ms)",
                                   (unsigned long long)loop_ms, (unsigned long long)(last_loop_start_ms - last_service_ms));
            }
        }
        last_loop_start_ms = loop_start_ms;
        esp_task_wdt_reset();
        boot_diag_sample_stack(BOOT_STACK_POLLING);
        boot_diag_breadcrumb_update(s_polling_enabled ? "polling" : "poll_off");
        if (!s_polling_enabled) {
            uint64_t service_start_ms = app_now_ms();
            mqtt_client_service();
            uint64_t service_ms = app_now_ms() - service_start_ms;
            if (service_ms > 2000) {
                ESP_LOGW(TAG, "polling_task: mqtt_client_service took %llu ms while polling disabled",
                         (unsigned long long)service_ms);
                syslog_client_warn("polling_task: mqtt_client_service took %llu ms while polling disabled",
                                   (unsigned long long)service_ms);
            }
            last_service_ms = app_now_ms();
            vTaskDelay(100 / portTICK_PERIOD_MS);
            continue;
        }
        ESP_LOGI(TAG, "polling_uart_begin at %llu ms", (unsigned long long)loop_start_ms);
        syslog_client_info("polling_uart_begin at %llu ms", (unsigned long long)loop_start_ms);
        polling_uart_begin();
        if (!s_polling_enabled) {
            polling_uart_end();
            ESP_LOGI(TAG, "polling_uart_end at %llu ms (polling disabled mid-loop)", (unsigned long long)app_now_ms());
            syslog_client_info("polling_uart_end at %llu ms (polling disabled mid-loop)", (unsigned long long)app_now_ms());
            continue;
        }
        uint64_t service_start_ms = app_now_ms();
        boot_diag_breadcrumb_update("mqtt_service");
        mqtt_client_service();
        uint64_t service_ms = app_now_ms() - service_start_ms;
        if (service_ms > 2000) {
            ESP_LOGW(TAG, "polling_task: mqtt_client_service took %llu ms", (unsigned long long)service_ms);
            syslog_client_warn("polling_task: mqtt_client_service took %llu ms", (unsigned long long)service_ms);
        }
        last_service_ms = app_now_ms();
        boot_diag_breadcrumb_update("inverter_write");
        inverter_write_service();
        if (s_polling_enabled) {
            boot_diag_breadcrumb_update("modbus");
            poll_once();
            esp_task_wdt_reset();
            boot_diag_breadcrumb_update("inverter_write");
            inverter_write_service();
            report_inverter_transitions();
        }
        polling_uart_end();
        esp_task_wdt_reset();
        ESP_LOGI(TAG, "polling_uart_end at %llu ms (loop %llu ms)", (unsigned long long)app_now_ms(),
                 (unsigned long long)(app_now_ms() - loop_start_ms));
        syslog_client_info("polling_uart_end at %llu ms (loop %llu ms)", (unsigned long long)app_now_ms(),
                           (unsigned long long)(app_now_ms() - loop_start_ms));
        if (s_poll_requested) {
            s_poll_requested = false;
            continue;
        }
        {
            uint32_t interval = (g_state && g_state->poll_interval_ms > 0) ? g_state->poll_interval_ms : POLL_INTERVAL_MS;
            if (interval < 2000) interval = 2000;
            if (interval > 60000) interval = 60000;
            /* The interval can exceed WATCHDOG_TIMEOUT_MS: idle in steps. */
            boot_diag_breadcrumb_update("poll_idle");
            while (interval > 0) {
                uint32_t step = interval > 1000 ? 1000 : interval;
                vTaskDelay(pdMS_TO_TICKS(step));
                esp_task_wdt_reset();
                interval -= step;
            }
        }
    }
}

static void init_uart(void)
{
    uart_config_t config = {
        .baud_rate = MODBUS_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(MODBUS_UART_NUM, 1024, 1024, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(MODBUS_UART_NUM, &config));
#if MODBUS_SWAP_TX_RX
    ESP_LOGI(TAG, "UART1 TX/RX swapped in software: TX=%d RX=%d", MODBUS_RX_GPIO, MODBUS_TX_GPIO);
    ESP_ERROR_CHECK(uart_set_pin(MODBUS_UART_NUM, MODBUS_RX_GPIO, MODBUS_TX_GPIO, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
#else
    ESP_ERROR_CHECK(uart_set_pin(MODBUS_UART_NUM, MODBUS_TX_GPIO, MODBUS_RX_GPIO, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
#endif
    ESP_LOGI(TAG, "UART1 ready: TX=%d RX=%d baud=%d", MODBUS_TX_GPIO, MODBUS_RX_GPIO, MODBUS_BAUD_RATE);
}

static void configure_softap_radio(void)
{
    /* HT20 avoids the HT40<->HT20 switch that drops association responses.
     * WIFI_PS_NONE keeps the SoftAP awake while BLE is also active. */
    esp_err_t bw = esp_wifi_set_bandwidth(WIFI_IF_AP, WIFI_BW_HT20);
    if (bw != ESP_OK) {
        ESP_LOGW(TAG, "AP HT20 set failed: %s", esp_err_to_name(bw));
    }
    esp_wifi_set_ps(WIFI_PS_NONE);
}

static void wifi_fallback_to_ap(void)
{
    if (s_wifi_fallback_done) return;
    s_wifi_fallback_done = true;
        if (g_state) {
            app_state_take_lock();
            snprintf(g_state->wifi_mode, sizeof(g_state->wifi_mode), "AP");
            g_state->wifi_sta_connected = false;
            app_state_give_lock();
        }
    /* Retries exhausted -> AP fallback is the second Wi-Fi failure
     * transition. The failsafe is throttled to 30 s, so a first-disconnect
     * attempt already made in wifi_monitor_task() is not repeated. */
    wifi_failsafe_reenable_output();
    esp_wifi_disconnect();
    ESP_ERROR_CHECK(esp_wifi_stop());
    esp_wifi_set_mode(WIFI_MODE_AP);
    esp_netif_create_default_wifi_ap();
    wifi_config_t wifi_ap_config = {
        .ap = {
            .beacon_interval = 100,
            .csa_count = 3,
            .dtim_period = 1,
            .pmf_cfg = {
                .required = false,
            },
            .bss_max_idle_cfg = {
                .period = 0, /* disable idle disassociation */
                .protected_keep_alive = false,
            },
        },
    };
    memcpy(wifi_ap_config.ap.ssid, AP_SSID, sizeof(wifi_ap_config.ap.ssid) - 1);
    wifi_ap_config.ap.ssid[sizeof(wifi_ap_config.ap.ssid) - 1] = '\0';
    wifi_ap_config.ap.ssid_len = strlen(AP_SSID);
    wifi_ap_config.ap.channel = (g_state && g_state->wifi_channel > 0) ? g_state->wifi_channel : AP_CHANNEL;
    memcpy(wifi_ap_config.ap.password, AP_PASSWORD, sizeof(wifi_ap_config.ap.password) - 1);
    wifi_ap_config.ap.password[sizeof(wifi_ap_config.ap.password) - 1] = '\0';
    wifi_ap_config.ap.authmode = WIFI_AUTH_WPA2_PSK;
    wifi_ap_config.ap.pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
    wifi_ap_config.ap.max_connection = (g_state && g_state->wifi_max_sta > 0) ? g_state->wifi_max_sta : AP_MAX_STA;
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wifi_ap_config));
    ESP_ERROR_CHECK(esp_wifi_start());
    configure_softap_radio();
    ESP_LOGI(TAG, "SoftAP fallback '%s' ready at 192.168.4.1 (password: %s)", AP_SSID, AP_PASSWORD);
    /* No password in syslog: AP password is the public default (see scrub). */
    syslog_client_info("SoftAP fallback '%s' ready at 192.168.4.1", AP_SSID);
    /* AP mode is Wi-Fi ready for MQTT (broker may be reachable via AP);
     * notify only, let mqtt_client_service() start it. */
    mqtt_client_notify_wifi_ready();
    if (s_wifi_sta_attempted) {
        s_ap_retry_started_ms = app_now_ms();
        s_ap_retry_armed = true;
        ESP_LOGW(TAG, "Configured Wi-Fi unavailable; rebooting in 5 minutes to retry");
        app_state_log("Configured Wi-Fi unavailable; recovery AP will reboot in 5 minutes to retry");
    }
}

static void init_wifi(void)
{
    esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, NULL, NULL);
    esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, wifi_event_handler, NULL, NULL);
    esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_AP_STACONNECTED, wifi_event_handler, NULL, NULL);
    esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_AP_STADISCONNECTED, wifi_event_handler, NULL, NULL);
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    if (g_state && g_state->wifi_enabled && g_state->wifi_ssid[0]) {
        /* Client mode: join the configured network. */
        ESP_LOGI(TAG, "Wi-Fi STA mode: trying to join '%s'", g_state->wifi_ssid);
        syslog_client_info("Wi-Fi STA mode: trying to join '%s'", g_state->wifi_ssid);
        if (g_state) {
            app_state_take_lock();
            snprintf(g_state->wifi_mode, sizeof(g_state->wifi_mode), "STA");
            app_state_give_lock();
        }
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        esp_netif_create_default_wifi_sta();
        wifi_config_t sta_config = {
            .sta = {
                .scan_method = WIFI_ALL_CHANNEL_SCAN,
                .threshold.authmode = g_state->wifi_password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN,
                .sae_pwe_h2e = WPA3_SAE_PWE_BOTH,
                .pmf_cfg = {
                    .capable = true,
                    .required = false,
                },
            },
        };
        size_t ssid_len = strnlen(g_state->wifi_ssid, sizeof(sta_config.sta.ssid));
        memset(sta_config.sta.ssid, 0, sizeof(sta_config.sta.ssid));
        memcpy(sta_config.sta.ssid, g_state->wifi_ssid, ssid_len);
        memset(sta_config.sta.password, 0, sizeof(sta_config.sta.password));
        memcpy(sta_config.sta.password, g_state->wifi_password,
               strnlen(g_state->wifi_password, sizeof(sta_config.sta.password)));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta_config));
        ESP_ERROR_CHECK(esp_wifi_start());
        esp_wifi_set_ps(WIFI_PS_NONE);
        /* First join is retried by wifi_monitor_task before the recovery AP. */
        s_wifi_sta_attempted = true;
        s_wifi_sta_got_ip = false;
        s_wifi_fallback_done = false;
        esp_err_t first_err = esp_wifi_connect();
        ESP_LOGI(TAG, "Initial esp_wifi_connect() returned: %s (%d)", esp_err_to_name(first_err), (int)first_err);
        syslog_client_info("Initial esp_wifi_connect() returned: %s (%d)", esp_err_to_name(first_err), (int)first_err);
    } else {
        /* No STA setup (disabled or empty SSID): start as AP. */
        s_wifi_sta_attempted = false;
        s_wifi_sta_got_ip = false;
        s_wifi_fallback_done = true;
        if (g_state) {
            app_state_take_lock();
            snprintf(g_state->wifi_mode, sizeof(g_state->wifi_mode), "AP");
            app_state_give_lock();
        }
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
        esp_netif_create_default_wifi_ap();
        wifi_config_t wifi_ap_config = {
            .ap = {
                .beacon_interval = 100,
                .csa_count = 3,
                .dtim_period = 1,
                .pmf_cfg = {
                    .required = false,
                },
                .bss_max_idle_cfg = {
                    .period = 0, /* disable idle disassociation */
                    .protected_keep_alive = false,
                },
            },
        };
        memcpy(wifi_ap_config.ap.ssid, AP_SSID, sizeof(wifi_ap_config.ap.ssid) - 1);
        wifi_ap_config.ap.ssid[sizeof(wifi_ap_config.ap.ssid) - 1] = '\0';
        wifi_ap_config.ap.ssid_len = strlen(AP_SSID);
        wifi_ap_config.ap.channel = (g_state && g_state->wifi_channel > 0) ? g_state->wifi_channel : AP_CHANNEL;
        memcpy(wifi_ap_config.ap.password, AP_PASSWORD, sizeof(wifi_ap_config.ap.password) - 1);
        wifi_ap_config.ap.password[sizeof(wifi_ap_config.ap.password) - 1] = '\0';
        wifi_ap_config.ap.authmode = WIFI_AUTH_WPA2_PSK;
        wifi_ap_config.ap.pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
        wifi_ap_config.ap.max_connection = (g_state && g_state->wifi_max_sta > 0) ? g_state->wifi_max_sta : AP_MAX_STA;
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wifi_ap_config));
        ESP_ERROR_CHECK(esp_wifi_start());
        configure_softap_radio();
        ESP_LOGI(TAG, "SoftAP '%s' ready at 192.168.4.1 (password: %s)", AP_SSID, AP_PASSWORD);
        syslog_client_info("SoftAP '%s' ready at 192.168.4.1", AP_SSID);
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "ESPGrowatt test starting");
#if CONFIG_SPIRAM_USE_MALLOC && CONFIG_SPIRAM_XIP_FROM_PSRAM
    /* Prefer PSRAM for packet-sized malloc/calloc requests before lwIP
     * and Wi-Fi start. Explicit internal/DMA allocations are unaffected. */
    const size_t internal_limit = 512;
    if (CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL > internal_limit &&
        heap_caps_get_total_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) > 0) {
        heap_caps_malloc_extmem_enable(internal_limit);
    }
#endif
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_err_t nvs_err = nvs_flash_init();
    if (nvs_err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_flash_init failed (%d), trying erase", (int)nvs_err);
        nvs_flash_erase();
        nvs_err = nvs_flash_init();
        if (nvs_err != ESP_OK) {
            ESP_LOGE(TAG, "nvs_flash_init still failed (%d), settings will use defaults", (int)nvs_err);
        }
    }
    app_state_init();
    /* Boot diagnostics before watchdog_init()/ota_finalize_start():
     * logs running/next partition, ota state, boot_count, rollback detection
     * and the persisted last-panic record to serial. Syslog replay is
     * deferred until the syslog worker is allowed to send. Must run after
     * nvs_flash_init() and app_state_init(), before the deferred health
     * check. */
    boot_diag_init();
    error_log_init();
    watchdog_init();
    /* Create the OTA finalizer task early, before web_ui_init() exhausts
     * internal heap, so its 16 KiB internal stack is allocatable. It must
     * not be a PSRAM stack: esp_ota_end() asserts a DRAM stack pointer
     * when freezing the cache (see ota_finalize.h). */
    ota_finalize_start();

    /* CRC self-test */
    uint8_t test_req[] = {0x01, 0x03, 0x00, 0x00, 0x00, 0x01};
    uint16_t crc = modbus_crc16(test_req, sizeof(test_req));
    if (crc != 0x0A84) {
        ESP_LOGE(TAG, "CRC self-test FAILED: got 0x%04x, expected 0x0A84", crc);
        syslog_client_error("CRC self-test failed: 0x%04x", crc);
        app_state_log("CRC self-test failed: 0x%04x", crc);
    } else {
        ESP_LOGI(TAG, "CRC self-test OK: 0x%04x", crc);
        syslog_client_info("CRC self-test OK: 0x%04x", crc);
    }

    init_uart();
    init_wifi();
    /* Syslog (v1.1.15): start after app_state_init()/settings_load() and
     * init_wifi() so the worker can gate on mqtt_client_wifi_ready() and
     * polling_is_paused(). SYSLOG_ENABLED=0 makes this a no-op. */
    syslog_client_init();
    /* Boot/panic syslog report is emitted by the syslog worker on the
     * first ungated loop (STA IP or AP fallback), before draining later
     * queued messages. Do not enqueue it here: init_wifi() does not wait
     * for STA IP, and the 32-entry drop-oldest queue can lose those
     * lines during the Wi-Fi wait. Syslog still starts only after
     * settings_load and init_wifi. */
    syslog_client_info("Boot: ESPGrowatt starting (CRC self-test %s)", crc == 0x0A84 ? "OK" : "FAILED");
    wifi_scan_init();
    /* Handlers run newest first, so registering after init_wifi() sets the
     * flag before the driver stops Wi-Fi. */
    esp_err_t shutdown_err = esp_register_shutdown_handler(wifi_monitor_shutdown);
    if (shutdown_err != ESP_OK) {
        ESP_LOGW(TAG, "wifi_monitor shutdown handler not registered: %s", esp_err_to_name(shutdown_err));
    }
    xTaskCreate(wifi_monitor_task, "wifi_monitor", WIFI_MONITOR_STACK, NULL, 8, NULL);
    web_ui_init();
    tcp_debug_start();

    xTaskCreate(polling_task, "polling", 16384, NULL, 10, NULL);

    // JK-BMS BLE (Bluetooth only, syssi/esphome-jk-bms protocol)
    // NimBLE host task runs nimble_port_run(); jk_bms_ble_task does scan / re-request.
    nimble_port_init();
    nimble_port_freertos_init(jk_bms_host_task);
    xTaskCreate(jk_bms_ble_task, "jk_bms_ble", 8192, &g_state->jk_bms, 8, NULL);

    // MQTT client: do NOT init/start here (double-init + start before
    // Wi-Fi IP caused the v1.1.7 crash-loop). mqtt_client_init is done
    // in app_state_init. Mark start pending if persisted enabled; the
    // polling task's mqtt_client_service() starts it once Wi-Fi STA
    // is connected (IP event / AP fallback) and retries on backoff.
    if (g_state && g_state->mqtt_enabled && g_state->mqtt_host[0]) {
        mqtt_client_mark_start_pending();
        app_state_log("MQTT auto-start deferred until Wi-Fi ready (pending)");
    }

    /* 1.3.0-rc2: do NOT mark valid here. Deferred health check
     * (boot_diag_start_health_check) marks valid only after the first
     * successful poll + MQTT connect, or after a 60 s fallback. Marking
     * immediately here was what allowed a booting-but-failing firmware
     * to be kept and roll back on the next boot. Fallback marking in
     * boot_diag.c keeps prior behaviour if the health task cannot start. */
    boot_diag_start_health_check();

    while (true) {
        vTaskDelay(1000 / portTICK_PERIOD_MS);
    }
}
