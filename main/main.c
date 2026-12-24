#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/uart.h"
#include "esp_system.h"
#include "esp_ota_ops.h"
#include "config.h"
#include "state.h"
#include "growatt_modbus.h"
#include "web_ui.h"
#include "tcp_debug.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "app";

static void wifi_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_AP_STACONNECTED) {
        ESP_LOGI(TAG, "Station joined");
    }
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_AP_STADISCONNECTED) {
        ESP_LOGI(TAG, "Station left");
    }
}

static void wait_for_gap(uint32_t last_ms)
{
    uint32_t elapsed = xTaskGetTickCount() * portTICK_PERIOD_MS - last_ms;
    if (elapsed < MIN_COMMAND_GAP_MS) {
        vTaskDelay((MIN_COMMAND_GAP_MS - elapsed) / portTICK_PERIOD_MS);
    }
}

void poll_once(void)
{
    /* Refuse to touch UART1 while polling is stopped (e.g. during OTA). */
    if (!s_polling_enabled) {
        return;
    }
    uint32_t start_ms = xTaskGetTickCount() * portTICK_PERIOD_MS;
    uint32_t last_request_ms = 0;

    /* Input registers 0..44 (45 words, max allowed) */
    uint16_t input_buf[45];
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
        app_state_log("Input poll OK: status=%s (%u), battery %u.0xV? raw=%u, SOC=%u%%",
                      growatt_system_status_text(input_buf[0]), input_buf[0], input_buf[17], input_buf[17], input_buf[18]);
    } else {
        app_state_take_lock();
        g_state->growatt.modbus_online = false;
        g_state->growatt.failure_count++;
        snprintf(g_state->growatt.last_error, sizeof(g_state->growatt.last_error), "%s", g_state->modbus.last_error);
        app_state_give_lock();
        app_state_log("Input poll failed: %s", g_state->modbus.last_error);
    }

    last_request_ms = start_ms + 1000;

    /* Holding registers 0..44 */
    wait_for_gap(last_request_ms);
    uint16_t holding_buf[45];
    modbus_result_t r2 = modbus_read_holding_registers(&g_state->modbus, 0, 45, holding_buf);
    if (r2 == MB_OK) {
        app_state_take_lock();
        memcpy(g_state->growatt.holding, holding_buf, sizeof(holding_buf));
        g_state->growatt.holding_valid = true;
        g_state->growatt.last_holding_ms = xTaskGetTickCount() * portTICK_PERIOD_MS;
        app_state_give_lock();
        app_state_log("Holding poll OK: output_config=%u, battery_type=%u, DTC=%u, com_addr=%u",
                      holding_buf[1], holding_buf[39], holding_buf[43], holding_buf[30]);
    } else {
        app_state_log("Holding poll failed: %s", g_state->modbus.last_error);
    }
}

static void polling_task(void *arg)
{
    app_state_log("Polling task started");
    while (true) {
        if (!s_polling_enabled) {
            vTaskDelay(100 / portTICK_PERIOD_MS);
            continue;
        }
        poll_once();
        if (s_poll_requested) {
            s_poll_requested = false;
            continue;
        }
        vTaskDelay(POLL_INTERVAL_MS / portTICK_PERIOD_MS);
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

static void init_wifi_ap(void)
{
    esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_AP_STACONNECTED, wifi_event_handler, NULL, NULL);
    esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_AP_STADISCONNECTED, wifi_event_handler, NULL, NULL);
    esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_AP_START, wifi_event_handler, NULL, NULL);
    esp_event_handler_instance_register(WIFI_EVENT, WIFI_EVENT_AP_STOP, wifi_event_handler, NULL, NULL);
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    esp_netif_create_default_wifi_ap();

    wifi_config_t wifi_ap_config = {
        .ap = {
            .ssid = AP_SSID,
            .ssid_len = strlen(AP_SSID),
            .channel = AP_CHANNEL,
            .password = AP_PASSWORD,
            .authmode = WIFI_AUTH_WPA2_PSK,
            .max_connection = AP_MAX_STA,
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
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wifi_ap_config));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_LOGI(TAG, "SoftAP '%s' ready at 192.168.4.1 (password: %s)", AP_SSID, AP_PASSWORD);
}

void app_main(void)
{
    /* Confirm this firmware boots, so a bad OTA image rolls back on next boot */
    esp_ota_mark_app_valid_cancel_rollback();
    ESP_LOGI(TAG, "ESPGrowatt test starting");
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    nvs_flash_init();
    app_state_init();

    /* CRC self-test */
    uint8_t test_req[] = {0x01, 0x03, 0x00, 0x00, 0x00, 0x01};
    uint16_t crc = modbus_crc16(test_req, sizeof(test_req));
    if (crc != 0x0A84) {
        ESP_LOGE(TAG, "CRC self-test FAILED: got 0x%04x, expected 0x0A84", crc);
        app_state_log("CRC self-test failed: 0x%04x", crc);
    } else {
        ESP_LOGI(TAG, "CRC self-test OK: 0x%04x", crc);
    }

    init_uart();
    init_wifi_ap();
    web_ui_init();
    tcp_debug_start();

    xTaskCreate(polling_task, "polling", 4096, NULL, 10, NULL);

    while (true) {
        vTaskDelay(1000 / portTICK_PERIOD_MS);
    }
}
