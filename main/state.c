#include "state.h"
#include "settings.h"
#include "config.h"
#include "tcp_debug.h"
#include "growatt_modbus.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

static const char *TAG = "state";
static app_state_t s_state;

volatile bool s_polling_enabled = true;
volatile bool s_poll_requested = false;
static volatile bool s_polling_paused = false;
static volatile bool s_polling_before_pause = true;
static volatile bool s_uart_busy = false;

uint64_t app_now_ms(void)
{
    return (uint64_t)(esp_timer_get_time() / 1000);
}

app_state_t *g_state = &s_state;

static SemaphoreHandle_t s_write_mutex;
static volatile bool s_write_pending = false;
static volatile bool s_write_done = false;
static volatile bool s_write_async = false;
static uint16_t s_write_addr = 0;
static uint16_t s_write_value = 0;
static modbus_result_t s_write_result = MB_ERR_TIMEOUT;

void polling_start(void)
{
    if (s_polling_paused) {
        app_state_log("Polling start ignored while UART is paused");
        return;
    }
    s_polling_enabled = true;
    settings_save_polling();
    app_state_log("Polling started");
}

void polling_stop(void)
{
    if (s_polling_paused) {
        app_state_log("Polling stop ignored while UART is paused");
        return;
    }
    s_polling_enabled = false;
    settings_save_polling();
    app_state_log("Polling stopped");
}

void polling_uart_begin(void)
{
    s_uart_busy = true;
}

void polling_uart_end(void)
{
    s_uart_busy = false;
}

void polling_pause(void)
{
    if (s_polling_paused) {
        return;
    }
    s_polling_before_pause = s_polling_enabled;
    s_polling_enabled = false;
    s_polling_paused = true;
    uint32_t waited = 0;
    while (s_uart_busy && waited < 30000) {
        vTaskDelay(pdMS_TO_TICKS(20));
        waited += 20;
    }
}

void polling_resume(void)
{
    if (!s_polling_paused) {
        return;
    }
    s_polling_enabled = s_polling_before_pause;
    s_polling_paused = false;
}

void polling_request_once(void)
{
    if (s_polling_enabled) {
        s_poll_requested = true;
    }
}

bool polling_is_enabled(void)
{
    /* Report the user's setting. A temporary pause still halts UART via s_polling_enabled. */
    return s_polling_paused ? s_polling_before_pause : s_polling_enabled;
}

void inverter_write_service(void)
{
    if (s_polling_paused) {
        return;
    }
    if (!ENABLE_WRITE_TEST) {
        if (s_write_pending) {
            app_state_log("Write blocked: ENABLE_WRITE_TEST=0, holding %u = %u", s_write_addr, s_write_value);
            s_write_result = MB_ERR_INVALID_PARAMS;
            s_write_done = true;
            if (s_write_async) {
                s_write_pending = false;
                s_write_done = false;
                s_write_async = false;
            }
        }
        return;
    }
    if (s_write_pending && s_write_done && s_write_async) {
        s_write_pending = false;
        s_write_done = false;
        s_write_async = false;
        return;
    }
    if (!s_write_pending || s_write_done) {
        return;
    }
    /* Wait for the global 900 ms gap since the last Modbus request
     * (polls or a previous write) instead of an unconditional fixed delay.
     * modbus_write_holding_register() itself also waits and records the
     * request, so the next poll waits for this write. */
    modbus_wait_for_gap(&g_state->modbus);
    modbus_result_t result = modbus_write_holding_register(&g_state->modbus, s_write_addr, s_write_value);
    if (result == MB_OK) {
        app_state_take_lock();
        if (s_write_addr < GROWATT_HOLDING_COUNT) {
            g_state->growatt.holding[s_write_addr] = s_write_value;
        }
        app_state_give_lock();
        app_state_log("Write holding %u = %u OK", s_write_addr, s_write_value);
    } else {
        app_state_log("Write holding %u = %u failed: %s", s_write_addr, s_write_value, g_state->modbus.last_error);
    }
    s_write_result = result;
    s_write_done = true;
    if (s_write_async) {
        s_write_pending = false;
        s_write_done = false;
        s_write_async = false;
    }
}

bool inverter_write_holding(uint16_t addr, uint16_t value, uint32_t timeout_ms, modbus_result_t *result)
{
    if (!ENABLE_WRITE_TEST) {
        app_state_log("Write blocked: ENABLE_WRITE_TEST=0, holding %u = %u", addr, value);
        ESP_LOGW(TAG, "Write blocked: ENABLE_WRITE_TEST=0, holding %u = %u", addr, value);
        if (result) {
            *result = MB_ERR_INVALID_PARAMS;
        }
        return false;
    }
    if (!s_write_mutex) {
        return false;
    }
    if (xSemaphoreTake(s_write_mutex, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) {
        return false;
    }
    uint32_t waited = 0;
    while (s_write_pending && waited < timeout_ms) {
        xSemaphoreGive(s_write_mutex);
        vTaskDelay(pdMS_TO_TICKS(50));
        waited += 50;
        uint32_t remain = timeout_ms > waited ? timeout_ms - waited : 0;
        if (remain == 0 || xSemaphoreTake(s_write_mutex, pdMS_TO_TICKS(remain)) != pdTRUE) {
            return false;
        }
    }
    if (s_write_pending) {
        xSemaphoreGive(s_write_mutex);
        return false;
    }
    s_write_addr = addr;
    s_write_value = value;
    s_write_result = MB_ERR_TIMEOUT;
    s_write_done = false;
    s_write_async = false;
    s_write_pending = true;

    waited = 0;
    while (!s_write_done && waited < timeout_ms) {
        vTaskDelay(pdMS_TO_TICKS(50));
        waited += 50;
    }
    /* Keep the bus reserved until the polling task finishes a late write. */
    while (!s_write_done && waited < timeout_ms + 5000) {
        vTaskDelay(pdMS_TO_TICKS(50));
        waited += 50;
    }
    bool finished = s_write_done;
    if (finished && result) {
        *result = s_write_result;
    }
    if (finished) {
        s_write_pending = false;
        s_write_done = false;
    } else {
        /* The polling task may still run this write. Leave it queued. */
        s_write_async = true;
    }
    xSemaphoreGive(s_write_mutex);
    return finished;
}

bool inverter_write_holding_async(uint16_t addr, uint16_t value)
{
    if (!ENABLE_WRITE_TEST) {
        app_state_log("Write blocked: ENABLE_WRITE_TEST=0, holding %u = %u", addr, value);
        ESP_LOGW(TAG, "Write blocked: ENABLE_WRITE_TEST=0, holding %u = %u", addr, value);
        return false;
    }
    if (!s_write_mutex) {
        return false;
    }
    if (xSemaphoreTake(s_write_mutex, 0) != pdTRUE) {
        return false;
    }
    if (s_write_pending) {
        xSemaphoreGive(s_write_mutex);
        return false;
    }
    s_write_addr = addr;
    s_write_value = value;
    s_write_result = MB_ERR_TIMEOUT;
    s_write_done = false;
    s_write_async = true;
    s_write_pending = true;
    xSemaphoreGive(s_write_mutex);
    return true;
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
    memset(s_state.device_pin, 0, sizeof(s_state.device_pin));
    settings_load();
    s_state.mutex = xSemaphoreCreateMutex();
    s_write_mutex = xSemaphoreCreateMutex();
    s_state.log_head = 0;
    s_state.log_count = 0;
}

bool device_pin_is_set(void)
{
    return g_state && g_state->device_pin[0] != '\0';
}

bool device_pin_matches(const char *pin)
{
    if (!device_pin_is_set() || !pin) {
        return false;
    }
    return strcmp(g_state->device_pin, pin) == 0;
}

bool device_pin_store(const char *pin)
{
    if (!g_state || !pin) {
        return false;
    }
    size_t len = strlen(pin);
    if (len < 4 || len >= sizeof(g_state->device_pin)) {
        return false;
    }
    memset(g_state->device_pin, 0, sizeof(g_state->device_pin));
    memcpy(g_state->device_pin, pin, len);
    settings_save_pin();
    return true;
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
