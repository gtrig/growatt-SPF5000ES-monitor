#include "state.h"
#include "settings.h"
#include "syslog_client.h"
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
/* s_write_pending / s_write_done / s_write_async are guarded by
 * s_write_mutex (single lock) in every flag update in
 * inverter_write_holding(), inverter_write_holding_async() and
 * inverter_write_service(). Volatile flags are only read under the lock
 * or via a lock-protected snapshot; the Modbus write itself is done
 * outside the lock, after unlocking. */
static volatile bool s_write_pending = false;
static volatile bool s_write_done = false;
static volatile bool s_write_async = false;
static uint16_t s_write_addr = 0;
static uint16_t s_write_value = 0;
static modbus_result_t s_write_result = MB_ERR_TIMEOUT;

static bool write_lock(void)
{
    if (!s_write_mutex) return false;
    return xSemaphoreTake(s_write_mutex, portMAX_DELAY) == pdTRUE;
}

static void write_unlock(void)
{
    if (s_write_mutex) xSemaphoreGive(s_write_mutex);
}

bool write_is_pending(void)
{
    if (!s_write_mutex) return s_write_pending;
    if (xSemaphoreTake(s_write_mutex, pdMS_TO_TICKS(10)) != pdTRUE) return s_write_pending;
    bool pending = s_write_pending;
    xSemaphoreGive(s_write_mutex);
    return pending;
}

static bool write_is_done(void)
{
    if (!s_write_mutex) return s_write_done;
    if (xSemaphoreTake(s_write_mutex, pdMS_TO_TICKS(10)) != pdTRUE) return s_write_done;
    bool done = s_write_done;
    xSemaphoreGive(s_write_mutex);
    return done;
}

void polling_start(void)
{
    if (s_polling_paused) {
        app_state_log("Polling start ignored while UART is paused");
        return;
    }
    app_state_take_lock();
    s_polling_enabled = true;
    app_state_give_lock();
    settings_save_polling();
    app_state_log("Polling started");
    syslog_client_info("Polling started");
}

void polling_stop(void)
{
    if (s_polling_paused) {
        app_state_log("Polling stop ignored while UART is paused");
        return;
    }
    app_state_take_lock();
    s_polling_enabled = false;
    app_state_give_lock();
    settings_save_polling();
    app_state_log("Polling stopped");
    syslog_client_info("Polling stopped");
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

bool polling_is_paused(void)
{
    return s_polling_paused;
}

void inverter_write_service(void)
{
    if (s_polling_paused) {
        return;
    }
    if (!s_write_mutex) {
        return;
    }
    if (!ENABLE_WRITE_TEST) {
        if (!write_lock()) return;
        if (s_write_pending) {
            uint16_t addr = s_write_addr;
            uint16_t value = s_write_value;
            bool async = s_write_async;
            s_write_result = MB_ERR_INVALID_PARAMS;
            s_write_done = true;
            if (async) {
                s_write_pending = false;
                s_write_done = false;
                s_write_async = false;
            }
            write_unlock();
            app_state_log("Write blocked: ENABLE_WRITE_TEST=0, holding %u = %u", addr, value);
        } else {
            write_unlock();
        }
        return;
    }
    /* Capture pending state under the lock, then do the Modbus write
     * outside the lock so the waiting writer can re-acquire it. */
    uint16_t addr = 0;
    uint16_t value = 0;
    if (!write_lock()) return;
    if (s_write_pending && s_write_done && s_write_async) {
        s_write_pending = false;
        s_write_done = false;
        s_write_async = false;
        write_unlock();
        return;
    }
    if (!s_write_pending || s_write_done) {
        write_unlock();
        return;
    }
    addr = s_write_addr;
    value = s_write_value;
    write_unlock();
    /* Wait for the global 900 ms gap since the last Modbus request
     * (polls or a previous write) instead of an unconditional fixed delay.
     * modbus_write_holding_register() itself also waits and records the
     * request, so the next poll waits for this write. */
    modbus_wait_for_gap(&g_state->modbus);
    modbus_result_t result = modbus_write_holding_register(&g_state->modbus, addr, value);
    if (result == MB_OK) {
        app_state_take_lock();
        if (addr < GROWATT_HOLDING_COUNT) {
            g_state->growatt.holding[addr] = value;
        }
        app_state_give_lock();
        app_state_log("Write holding %u = %u OK", addr, value);
        syslog_client_info("Write holding %u = %u OK", addr, value);
    } else {
        app_state_log("Write holding %u = %u failed: %s", addr, value, g_state->modbus.last_error);
        /* Syslog (v1.1.15): write failures only (no Modbus payload values). */
        syslog_client_warn("Write holding %u failed", addr);
    }
    write_lock();
    s_write_result = result;
    s_write_done = true;
    if (s_write_async) {
        s_write_pending = false;
        s_write_done = false;
        s_write_async = false;
    }
    write_unlock();
}

bool inverter_write_holding(uint16_t addr, uint16_t value, uint32_t timeout_ms, modbus_result_t *result)
{
    if (!ENABLE_WRITE_TEST) {
        app_state_log("Write blocked: ENABLE_WRITE_TEST=0, holding %u = %u", addr, value);
        ESP_LOGW(TAG, "Write blocked: ENABLE_WRITE_TEST=0, holding %u = %u", addr, value);
        syslog_client_warn("Write blocked: ENABLE_WRITE_TEST=0, holding %u", addr);
        if (result) {
            *result = MB_ERR_INVALID_PARAMS;
        }
        return false;
    }
    if (!s_write_mutex) {
        return false;
    }
    uint32_t waited = 0;
    /* Wait for any in-flight async write to clear, releasing the lock
     * between checks so inverter_write_service() can take it. */
    while (write_is_pending() && waited < timeout_ms) {
        vTaskDelay(pdMS_TO_TICKS(50));
        waited += 50;
    }
    if (write_is_pending()) {
        return false;
    }
    if (!write_lock()) {
        return false;
    }
    s_write_addr = addr;
    s_write_value = value;
    s_write_result = MB_ERR_TIMEOUT;
    s_write_done = false;
    s_write_async = false;
    s_write_pending = true;
    write_unlock();

    waited = 0;
    while (!write_is_done() && waited < timeout_ms) {
        vTaskDelay(pdMS_TO_TICKS(50));
        waited += 50;
    }
    /* Keep the bus reserved until the polling task finishes a late write. */
    while (!write_is_done() && waited < timeout_ms + 5000) {
        vTaskDelay(pdMS_TO_TICKS(50));
        waited += 50;
    }
    bool finished = false;
    modbus_result_t result_copy = MB_ERR_TIMEOUT;
    if (write_lock()) {
        finished = s_write_done;
        result_copy = s_write_result;
        if (finished) {
            s_write_pending = false;
            s_write_done = false;
            if (result) {
                *result = result_copy;
            }
        } else {
            /* The polling task may still run this write. Leave it queued. */
            s_write_async = true;
        }
        write_unlock();
    }
    return finished;
}

bool inverter_write_holding_async(uint16_t addr, uint16_t value)
{
    if (!ENABLE_WRITE_TEST) {
        app_state_log("Write blocked: ENABLE_WRITE_TEST=0, holding %u = %u", addr, value);
        ESP_LOGW(TAG, "Write blocked: ENABLE_WRITE_TEST=0, holding %u = %u", addr, value);
        syslog_client_warn("Write blocked: ENABLE_WRITE_TEST=0, holding %u", addr);
        return false;
    }
    if (!s_write_mutex) {
        return false;
    }
    if (!write_lock()) {
        return false;
    }
    if (s_write_pending) {
        write_unlock();
        return false;
    }
    s_write_addr = addr;
    s_write_value = value;
    s_write_result = MB_ERR_TIMEOUT;
    s_write_done = false;
    s_write_async = true;
    s_write_pending = true;
    write_unlock();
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
    /* Syslog defaults (v1.1.15): enabled when SYSLOG_ENABLED, host/port/tag/
     * level from config.h; settings_load() overwrites from NVS. */
    s_state.syslog_enabled = SYSLOG_ENABLED ? true : false;
    strncpy(s_state.syslog_host, SYSLOG_DEFAULT_HOST, sizeof(s_state.syslog_host) - 1);
    s_state.syslog_host[sizeof(s_state.syslog_host) - 1] = '\0';
    s_state.syslog_port = SYSLOG_DEFAULT_PORT;
    strncpy(s_state.syslog_tag, SYSLOG_DEFAULT_TAG, sizeof(s_state.syslog_tag) - 1);
    s_state.syslog_tag[sizeof(s_state.syslog_tag) - 1] = '\0';
    s_state.syslog_level = SYSLOG_DEFAULT_LEVEL;
    s_state.syslog_debug_enabled = (SYSLOG_DEFAULT_DEBUG_ENABLED != 0);
    s_state.syslog_device_enabled = (SYSLOG_DEFAULT_DEVICE_ENABLED != 0);
    s_state.syslog_device_level = SYSLOG_DEFAULT_DEVICE_LEVEL;
    /* Create the app_state mutex before settings_load(): the v1.2.2
     * syslog-host migration in settings_load() calls
     * settings_save_syslog(), which snapshots g_state under this lock.
     * Mirrors the display, where settings_init() creates its mutex first.
     * Previously the mutex was created after settings_load(), so the
     * migration save ran with app_state_take_lock()/give_lock() as no-ops. */
    s_state.mutex = xSemaphoreCreateMutex();
    if (!s_state.mutex) {
        ESP_LOGE(TAG, "Failed to create app_state mutex");
        syslog_client_error("Failed to create app_state mutex");
    }
    /* Load persisted settings (NVS) over defaults BEFORE mqtt_client_init,
     * so the client is populated from the loaded settings (host/user/password/
     * topics) instead of the hard-coded defaults. Init before load used to
     * leave the client on 192.168.4.2/growatt/test1234 while g_state got
     * the real NVS values, so MQTT start always used stale credentials. */
    memset(s_state.device_pin, 0, sizeof(s_state.device_pin));
    settings_load();
    mqtt_client_init(&s_state.mqtt_client);
    s_write_mutex = xSemaphoreCreateMutex();
    if (!s_write_mutex) {
        ESP_LOGE(TAG, "Failed to create write mutex");
        syslog_client_error("Failed to create write mutex");
    }
    s_state.log_head = 0;
    s_state.log_count = 0;
}

bool device_pin_is_set(void)
{
    if (!g_state) return false;
    app_state_take_lock();
    bool set = g_state->device_pin[0] != '\0';
    app_state_give_lock();
    return set;
}

bool device_pin_matches(const char *pin)
{
    if (!g_state || !pin) {
        return false;
    }
    char stored[sizeof(g_state->device_pin)] = {0};
    app_state_take_lock();
    strncpy(stored, g_state->device_pin, sizeof(stored) - 1);
    stored[sizeof(stored) - 1] = '\0';
    app_state_give_lock();
    return stored[0] != '\0' && strcmp(stored, pin) == 0;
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
    app_state_take_lock();
    memset(g_state->device_pin, 0, sizeof(g_state->device_pin));
    memcpy(g_state->device_pin, pin, len);
    app_state_give_lock();
    settings_save_pin();
    return true;
}

bool app_state_mutex_created(void)
{
    return s_state.mutex != NULL;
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
