#include "state.h"
#include "settings.h"
#include "config.h"
#include "tcp_debug.h"
#include "esp_log.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

static const char *TAG = "state";
static app_state_t s_state;

volatile bool s_polling_enabled = true;
volatile bool s_poll_requested = false;

app_state_t *g_state = &s_state;

void polling_start(void)
{
    s_polling_enabled = true;
    settings_save_polling();
    app_state_log("Polling started");
}

void polling_stop(void)
{
    s_polling_enabled = false;
    settings_save_polling();
    app_state_log("Polling stopped");
}

void polling_request_once(void)
{
    if (s_polling_enabled) {
        s_poll_requested = true;
    }
}

bool polling_is_enabled(void)
{
    return s_polling_enabled;
}

void app_state_init(void)
{
    memset(&s_state, 0, sizeof(s_state));
    growatt_state_init(&s_state.growatt);
    modbus_client_init(&s_state.modbus, MODBUS_SLAVE_ID, MODBUS_UART_NUM);
    jk_bms_ble_init(&s_state.jk_bms);
    strncpy(s_state.mqtt_host, "192.168.4.2", sizeof(s_state.mqtt_host) - 1);
    strncpy(s_state.mqtt_user, "growatt", sizeof(s_state.mqtt_user) - 1);
    strncpy(s_state.mqtt_password, "test1234", sizeof(s_state.mqtt_password) - 1);
    strncpy(s_state.mqtt_topic, "growatt", sizeof(s_state.mqtt_topic) - 1);
    strncpy(s_state.jk_bms_topic, "jk-bms", sizeof(s_state.jk_bms_topic) - 1);
    /* STA credentials default to empty (no stored Wi-Fi). AP fallback
     * uses AP_SSID/AP_PASSWORD from config.h in init_wifi(). */
    memset(s_state.wifi_ssid, 0, sizeof(s_state.wifi_ssid));
    memset(s_state.wifi_password, 0, sizeof(s_state.wifi_password));
    s_state.wifi_channel = AP_CHANNEL;
    s_state.wifi_max_sta = AP_MAX_STA;
    s_state.wifi_enabled = false;
    strncpy(s_state.wifi_mode, "AP", sizeof(s_state.wifi_mode) - 1);
    s_state.poll_interval_ms = POLL_INTERVAL_MS;
    s_state.mqtt_enabled = false;
    s_state.mqtt_connected = false;
    mqtt_client_init(&s_state.mqtt_client);
    /* Load persisted settings (NVS) over defaults; this restores Wi-Fi,
     * MQTT, JK-BMS MAC and polling state after reboot / power loss. */
    settings_load();
    s_state.mutex = xSemaphoreCreateMutex();
    s_state.log_head = 0;
    s_state.log_count = 0;
}

void app_state_take_lock(void)
{
    if (s_state.mutex) {
        xSemaphoreTake(s_state.mutex, portMAX_DELAY);
    }
}

void app_state_give_lock(void)
{
    if (s_state.mutex) {
        xSemaphoreGive(s_state.mutex);
    }
}

void app_state_log(const char *fmt, ...)
{
    if (!s_state.mutex) {
        return;
    }
    va_list args;
    va_start(args, fmt);
    char buf[128];
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    xSemaphoreTake(s_state.mutex, portMAX_DELAY);
    int idx = s_state.log_head % MAX_LOG_LINES;
    snprintf(s_state.log_lines[idx], sizeof(s_state.log_lines[idx]), "%s", buf);
    s_state.log_head++;
    if (s_state.log_count < MAX_LOG_LINES) {
        s_state.log_count++;
    }
    xSemaphoreGive(s_state.mutex);
    ESP_LOGI(TAG, "%s", buf);
    /* Forward live logs to any TCP debug client (bypasses HTTP crash) */
    tcp_debug_send_log("%s", buf);
}
