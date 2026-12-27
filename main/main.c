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
#include "config.h"
#include "state.h"
#include "growatt_modbus.h"
#include "web_ui.h"
#include "tcp_debug.h"
#include "jk_bms_ble.h"
#include "mqtt_client_app.h"
#include "syslog_client.h"
#include "ota_finalize.h"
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
    while (true) {
        /* Feed the watchdog for this task only. No I/O, no locks, no
         * blocking calls: this is the sole heartbeat source. */
        esp_task_wdt_reset();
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
        ESP_LOGE(TAG, "watchdog_heartbeat creation failed: %d", (int)ret);
        syslog_client_error("watchdog_heartbeat creation failed: %d", (int)ret);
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
    } else {
        ESP_LOGW(TAG, "Wi-Fi failsafe: failed to queue holding[0] = 0x0000 (write pending or disabled)");
        app_state_log("Wi-Fi failsafe: failed to queue holding[0] = 0x0000");
    }
}

static void wifi_monitor_task(void *arg)
{
    while (true) {
        if (s_wifi_sta_disconnected) {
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
                    esp_wifi_connect();
                } else {
                    ESP_LOGW(TAG, "STA join failed, switching to AP");
                    syslog_client_warn("STA join failed, switching to AP");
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
                    esp_wifi_connect();
                } else {
                    ESP_LOGW(TAG, "STA reconnect failed, switching to AP");
                    syslog_client_warn("STA reconnect failed, switching to AP");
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
                ESP_LOGW(TAG, "AP fallback retry: rebooting to join the configured Wi-Fi");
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
        ESP_LOGI(TAG, "STA disconnected (got_ip=%d attempted=%d)", s_wifi_sta_got_ip, s_wifi_sta_attempted);
        syslog_client_info("STA disconnected (got_ip=%d attempted=%d)", (int)s_wifi_sta_got_ip, (int)s_wifi_sta_attempted);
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
static void poll_chunk_failed(bool input_chunk, const char *label)
{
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
    app_state_log("%s failed: %s", label, error_text);
    /* Syslog (v1.1.15): forward poll failures (WARN-level, no payload). */
    syslog_client_warn("%s failed: %s", label, error_text);
}

void poll_once(void)
{
    /* Refuse to touch UART1 while polling is stopped (e.g. during OTA). */
    if (!s_polling_enabled) {
        return;
    }
    uint64_t start_ms = app_now_ms();

    /* Input registers 0..97 in 45-word chunks (0-44, 45-89, 90-97).
     * The first chunk is the live-verified set; the extra chunks provide
     * the energy counters (48-63, 64-67, 69-70, 77-78, 81-82, 85-88, 92-95)
     * used by the growatt/metrics MQTT payload. The global gap is tracked
     * in modbus_client_t.last_request_tick by the Modbus layer, so the first
     * read and every chunk wait via modbus_wait_for_gap() (not a local
     * last_request_ms). */
    uint16_t input_buf[45];
    modbus_wait_for_gap(&g_state->modbus);
    modbus_result_t r1 = modbus_read_input_registers(&g_state->modbus, 0, 45, input_buf);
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
        app_state_log("Input poll OK: status=%s (%u), battery raw=%u, SOC=%u%%",
                      growatt_system_status_text(input_buf[0]), input_buf[0], input_buf[17], input_buf[18]);
        syslog_client_info("Input poll OK: status=%s (%u), battery raw=%u, SOC=%u%%",
                           growatt_system_status_text(input_buf[0]), input_buf[0], input_buf[17], input_buf[18]);
    } else {
        poll_chunk_failed(true, "Input poll");
    }

    /* Second chunk: 45..89 (45 words) */
    uint16_t input_buf2[45];
    modbus_wait_for_gap(&g_state->modbus);
    if (modbus_read_input_registers(&g_state->modbus, 45, 45, input_buf2) == MB_OK) {
        app_state_take_lock();
        memcpy(&g_state->growatt.input[45], input_buf2, sizeof(input_buf2));
        app_state_give_lock();
    } else {
        poll_chunk_failed(true, "Input chunk 45-89");
    }
    /* Third chunk: 90..97 (8 words) */
    uint16_t input_buf3[8];
    modbus_wait_for_gap(&g_state->modbus);
    if (modbus_read_input_registers(&g_state->modbus, 90, 8, input_buf3) == MB_OK) {
        app_state_take_lock();
        memcpy(&g_state->growatt.input[90], input_buf3, sizeof(input_buf3));
        app_state_give_lock();
    } else {
        poll_chunk_failed(true, "Input chunk 90-97");
    }

    /* Holding registers 0..44 */
    modbus_wait_for_gap(&g_state->modbus);
    uint16_t holding_buf[45];
    modbus_result_t r2 = modbus_read_holding_registers(&g_state->modbus, 0, 45, holding_buf);
    if (r2 == MB_OK) {
        app_state_take_lock();
        memcpy(g_state->growatt.holding, holding_buf, sizeof(holding_buf));
        g_state->growatt.holding_valid = true;
        g_state->growatt.last_holding_ms = app_now_ms();
        app_state_give_lock();
        app_state_log("Holding poll OK: output_config=%u, battery_type=%u, DTC=%u, com_addr=%u",
                      holding_buf[1], holding_buf[39], holding_buf[43], holding_buf[30]);
        syslog_client_info("Holding poll OK: output_config=%u, battery_type=%u, DTC=%u, com_addr=%u",
                           holding_buf[1], holding_buf[39], holding_buf[43], holding_buf[30]);
    } else {
        poll_chunk_failed(false, "Holding poll");
    }

    modbus_wait_for_gap(&g_state->modbus);
    uint16_t holding_ext[45];
    bool ext_ok = false;
    if (modbus_read_holding_registers(&g_state->modbus, 45, 45, holding_ext) == MB_OK) {
        app_state_take_lock();
        memcpy(&g_state->growatt.holding[45], holding_ext, sizeof(holding_ext));
        app_state_give_lock();
        modbus_wait_for_gap(&g_state->modbus);
        uint16_t holding_tail[23];
        if (modbus_read_holding_registers(&g_state->modbus, 90, 23, holding_tail) == MB_OK) {
            app_state_take_lock();
            memcpy(&g_state->growatt.holding[90], holding_tail, sizeof(holding_tail));
            g_state->growatt.holding_ext_valid = true;
            app_state_give_lock();
            ext_ok = true;
        } else {
            poll_chunk_failed(false, "Holding poll 90-112");
        }
    } else {
        poll_chunk_failed(false, "Holding poll 45-89");
    }
    if (!ext_ok) {
        app_state_take_lock();
        g_state->growatt.holding_ext_valid = false;
        app_state_give_lock();
    }

    if (mqtt_client_is_connected()) {
        mqtt_client_publish_status(&g_state->mqtt_client);
        mqtt_client_publish_holding(&g_state->mqtt_client);
        mqtt_client_publish_jk_bms(&g_state->mqtt_client);
    }
}

static void polling_task(void *arg)
{
    app_state_log("Polling task started");
    syslog_client_info("Polling task started");
    while (true) {
        if (!s_polling_enabled) {
            mqtt_client_service();
            vTaskDelay(100 / portTICK_PERIOD_MS);
            continue;
        }
        polling_uart_begin();
        if (!s_polling_enabled) {
            polling_uart_end();
            continue;
        }
        mqtt_client_service();
        inverter_write_service();
        if (s_polling_enabled) {
            poll_once();
            inverter_write_service();
        }
        polling_uart_end();
        if (s_poll_requested) {
            s_poll_requested = false;
            continue;
        }
        {
            uint32_t interval = (g_state && g_state->poll_interval_ms > 0) ? g_state->poll_interval_ms : POLL_INTERVAL_MS;
            if (interval < 2000) interval = 2000;
            if (interval > 60000) interval = 60000;
            vTaskDelay(interval / portTICK_PERIOD_MS);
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
        esp_wifi_connect();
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
    syslog_client_info("Boot: ESPGrowatt starting (CRC self-test %s)", crc == 0x0A84 ? "OK" : "FAILED");
    wifi_scan_init();
    xTaskCreate(wifi_monitor_task, "wifi_monitor", 2048, NULL, 8, NULL);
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

    /* Confirm this firmware boots only after startup finished, so a crash
     * during init can still roll back to the previous OTA image. */
    esp_ota_mark_app_valid_cancel_rollback();

    while (true) {
        vTaskDelay(1000 / portTICK_PERIOD_MS);
    }
}
