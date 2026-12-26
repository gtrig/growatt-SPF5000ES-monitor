/* Boot: settings, model, LCD/LVGL, Wi-Fi, and the net task. */

#include "model.h"
#include "mqtt_mon.h"
#include "ota_finalize.h"
#include "ota_http.h"
#include "settings.h"
#include "ui.h"
#include "waveshare_rgb_lcd_port.h"
#include "wifi_app.h"
#include "ui_common.h"

#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_lv_adapter.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

static const char *TAG = "display";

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
    esp_err_t nvs = nvs_flash_init();
    if (nvs == ESP_ERR_NVS_NO_FREE_PAGES || nvs == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    settings_init();
    model_init();
    mqtt_mon_init();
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

    if (esp_lv_adapter_lock(-1) == ESP_OK) {
        ui_start();
        esp_lv_adapter_unlock();
    }

    const esp_partition_t *running = esp_ota_get_running_partition();
    if (running) {
        ESP_LOGI(TAG, "Running partition: %s at 0x%x size %u", running->label,
                 (uint32_t)running->address, (uint32_t)running->size);
    }

    wifi_app_start();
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
    }
    /* Confirm this firmware boots only after startup finished, so a crash
     * during init can still roll back to the previous OTA image. */
    esp_ota_mark_app_valid_cancel_rollback();
    ESP_LOGI(TAG, "LCD monitor v%s ready", DISPLAY_VERSION);
}
