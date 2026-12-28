/* Boot: settings, model, LCD/LVGL, Wi-Fi, and the net task. */

#include "device_ping.h"
#include "model.h"
#include "mqtt_mon.h"
#include "boot_diag.h"
#include "ota_finalize.h"
#include "ota_http.h"
#include "settings.h"
#include "syslog_client.h"
#include "ui.h"
#include "waveshare_rgb_lcd_port.h"
#include "wifi_app.h"
#include "ui_common.h"

#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_lv_adapter.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

static const char *TAG = "display";

/* P0-5 (v1.1.13) Task watchdog.
 * Timeout: 15000 ms (15 s). Heartbeat source: the dedicated
 * watchdog_heartbeat_task (priority 11, above ota_finalize at 6,
 * net_task at 5, and the httpd task at 8), which adds itself with
 * esp_task_wdt_add() and calls esp_task_wdt_reset() every 1000 ms.
 * The watchdog is fed ONLY from this task -- never from net_task,
 * the httpd task, LVGL, or other tasks that may block (MQTT / Wi-Fi /
 * LCD). Idle tasks on both cores are also subscribed
 * (idle_core_mask=0x3) so a stuck task that starves the idle tasks still
 * trips the watchdog; trigger_panic=true aborts/panics on timeout
 * instead of only logging.
 * 1.3.1-rc10: heartbeat stack moved to PSRAM via xTaskCreateWithCaps()
 * (no cache-freeze / esp_ota_* calls in the heartbeat loop). */
#define WATCHDOG_TIMEOUT_MS 15000
#define WATCHDOG_HEARTBEAT_MS 1000
#define WATCHDOG_HEARTBEAT_STACK 2048
#define WATCHDOG_HEARTBEAT_PRIORITY 11

/* 1.3.0-rc2 parity: ISR sets a flag only (no locks, no ESP_LOG, no
 * re-entering esp_task_wdt_print_triggered_tasks — unsafe in ISR context).
 * Heartbeat consumes the flag best-effort; trigger_panic=true resets
 * before consumption, so the persisted last-panic record is the diagnosable
 * signal. */
static volatile uint32_t s_wdt_trigger_count = 0;
static volatile uint64_t s_wdt_trigger_ms = 0;

void esp_task_wdt_isr_user_handler(void)
{
    s_wdt_trigger_count++;
    s_wdt_trigger_ms = esp_timer_get_time() / 1000;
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
    /* 1.3.1-rc8: heartbeat must never block on syslog (work mutex, 100 ms
     * bounded, but still a delay in the sole watchdog feeder). Diagnostic
     * goes to ESP_LOG only. No locks, no syslog, no blocking calls. */
    while (true) {
        /* Feed the watchdog for this task only. No I/O, no locks, no
         * blocking calls: this is the sole heartbeat source. */
        if (s_wdt_trigger_count > 0) {
            ESP_LOGW(TAG, "watchdog ISR deferred diagnostic: trigger_count=%u last_trigger_ms=%llu",
                     s_wdt_trigger_count, (unsigned long long)s_wdt_trigger_ms);
            s_wdt_trigger_count = 0;
        }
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
    /* 1.3.1-rc10: PSRAM stack (no cache-freeze / esp_ota_* calls in
     * the heartbeat loop — it only feeds esp_task_wdt_reset()). Moving
     * the 2 KiB stack out of internal DRAM frees one contiguous internal
     * block for the MQTT worker / Wi-Fi allocations. */
    BaseType_t ret = xTaskCreateWithCaps(watchdog_heartbeat_task, "watchdog_heartbeat",
                                          WATCHDOG_HEARTBEAT_STACK, NULL,
                                          WATCHDOG_HEARTBEAT_PRIORITY, NULL,
                                          MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (ret != pdPASS) {
        ESP_LOGE(TAG, "watchdog_heartbeat creation failed: %d", (int)ret);
        syslog_client_error("watchdog_heartbeat creation failed: %d", (int)ret);
    } else {
        ESP_LOGI(TAG, "watchdog_heartbeat task created (priority %d stack %d PSRAM)", WATCHDOG_HEARTBEAT_PRIORITY, WATCHDOG_HEARTBEAT_STACK);
    }
}

/* Polls MQTT and drains the model queue every 500 ms in a separate task. */
static void net_task(void *arg)
{
    while (true) {
        mqtt_mon_poll();
        /* Drain queued MQTT messages here — parsing/calculations happen
         * in this worker task, not in the MQTT callback, so they never
         * contend with LVGL's model_lock() copies. */
        model_process_queue();
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

/* Bootstraps settings, model, LCD/LVGL, Wi-Fi, and the net task. */
void app_main(void)
{
    ESP_LOGI(TAG, "app_main: version=%s", DISPLAY_VERSION);

    esp_err_t nvs = nvs_flash_init();
    if (nvs == ESP_ERR_NVS_NO_FREE_PAGES || nvs == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    settings_init();
    model_init();
    mqtt_mon_init();
    /* 1.3.0-rc2: boot diagnostics (running partition, boot/rollback
     * counts, last-panic record) before watchdog_init(). */
    boot_diag_init();
    watchdog_init();
    /* Create the OTA finalizer task early, before LVGL / net_task exhaust
     * internal heap, so its 16 KiB internal stack is allocatable. It must
     * not be a PSRAM stack: esp_ota_end() asserts a DRAM stack pointer
     * when freezing the cache (see ota_finalize.h). */
    ota_finalize_start();

    const esp_lv_adapter_rotation_t rotation = ESP_LV_ADAPTER_ROTATE_0;
    const esp_lv_adapter_tear_avoid_mode_t tear_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_TRIPLE_PARTIAL;

    esp_lcd_panel_handle_t panel_handle = NULL;
    esp_lcd_touch_handle_t touch_handle = NULL;
    ESP_ERROR_CHECK(waveshare_esp32_s3_rgb_lcd_init(tear_mode, rotation, &panel_handle, &touch_handle));
    ESP_ERROR_CHECK(waveshare_rgb_lcd_backlight_on());

    esp_lv_adapter_config_t adapter_config = ESP_LV_ADAPTER_DEFAULT_CONFIG();
    adapter_config.task_stack_size = 16 * 1024;
    /* v1.1.10: move the LVGL adapter task to PSRAM. Its 16 KiB internal
     * stack was one of the last large internal allocations; freeing it
     * leaves enough internal heap for the upstream MQTT worker task
     * (6,144-byte internal stack, esp_mqtt_client_start()) to allocate
     * on a fresh boot, where free_internal was ~499 bytes at httpd_start.
     * See display/patches/mqtt_client_psram.patch for the upstream
     * WithCaps variant, which is not applied here (no clean component
     * override exists for the IDF mqtt component). */
    adapter_config.stack_in_psram = true;
    ESP_ERROR_CHECK(esp_lv_adapter_init(&adapter_config));

    esp_lv_adapter_display_config_t disp_config = ESP_LV_ADAPTER_DISPLAY_RGB_DEFAULT_CONFIG(
        panel_handle, NULL, EXAMPLE_LCD_H_RES, EXAMPLE_LCD_V_RES, rotation);
    disp_config.profile.use_psram = true;
    disp_config.tear_avoid_mode = tear_mode;
    lv_display_t *disp = esp_lv_adapter_register_display(&disp_config);
    if (!disp) {
        ESP_LOGE(TAG, "display register failed");
        return;
    }
    if (touch_handle) {
        esp_lv_adapter_touch_config_t touch_config = ESP_LV_ADAPTER_TOUCH_DEFAULT_CONFIG(disp, touch_handle);
        lv_indev_t *touch = esp_lv_adapter_register_touch(&touch_config);
        if (!touch) ESP_LOGW(TAG, "touch register failed");
    }
    ESP_ERROR_CHECK(esp_lv_adapter_start());

    /* 1.3.1-rc2: priority audit — httpd 8 preempts net_task 5 and the LVGL
     * adapter (default 6), and ota_finalize / device_ping (both 6) are
     * also below httpd. Only watchdog_heartbeat (11) and the one-shot
     * health_check (8) are at/above httpd; health_check delays 15 s and
     * marks valid once, so it does not starve HTTP. No long-running task
     * (mqtt_mon_poll / model_process_queue / ui_flow) can preempt httpd. */
    if (esp_lv_adapter_lock(-1) == ESP_OK) {
        ui_start();
        esp_lv_adapter_unlock();
    }

    const esp_partition_t *running = esp_ota_get_running_partition();
    if (running) {
        ESP_LOGI(TAG, "Running partition: %s at 0x%x size %u", running->label,
                 (uint32_t)running->address, (uint32_t)running->size);
        syslog_client_info("Running partition: %s at 0x%x size %u", running->label,
                           (uint32_t)running->address, (uint32_t)running->size);
    }

    wifi_app_start();
    /* device_ping: start after wifi_app_start() so the worker can gate on
     * wifi_app_connected() and mqtt_mon_is_paused() (OTA). */
    device_ping_init();
    /* Syslog (v1.1.22): start after settings_init() and wifi_app_start()
     * so the worker can gate on wifi_app_connected() and defer while
     * mqtt_mon_is_paused() (OTA). SYSLOG_ENABLED=0 makes this a no-op. */
    syslog_client_init();
    ota_http_start();
    /* net_task stack must also live in PSRAM: free internal heap at boot
     * is only ~15 KiB, below a 16 KiB internal task stack. */
    BaseType_t net_ret = xTaskCreateWithCaps(net_task, "net", 16384, NULL, 5, NULL,
                                              MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (net_ret != pdPASS) {
        ESP_LOGE(TAG, "net_task creation failed: %d (free_internal=%d)",
                 (int)net_ret, (int)esp_get_free_internal_heap_size());
    } else {
        ESP_LOGI(TAG, "net_task created");
        syslog_client_info("net_task created");
    }
    /* 1.3.0-rc2: deferred health check (15 s after startup) marks valid
     * only after startup completes; a panic before that rolls back. */
    boot_diag_start_health_check();
    ESP_LOGI(TAG, "LCD monitor v%s ready", DISPLAY_VERSION);
    syslog_client_info("LCD monitor v%s ready", DISPLAY_VERSION);
}
