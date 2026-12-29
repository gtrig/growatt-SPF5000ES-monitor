#include "mqtt_client_app.h"
#include "config.h"
#include "syslog_client.h"
#include "state.h"
#include "jk_bms_ble.h"
#include "error_log.h"
#include "esp_log.h"
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_wifi.h"
#include "esp_mac.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static const char *TAG = "mqtt";
static mqtt_client_t *s_mqtt = NULL;
static char s_client_id[32];
static portMUX_TYPE s_jk_mux = portMUX_INITIALIZER_UNLOCKED;
static uint8_t s_jk_reg;
static uint32_t s_jk_value;
static bool s_jk_pending;
/* Explicit MQTT reconnect backoff (mirrors display mqtt_mon.c):
 * 5 s -> 10 s -> 30 s (capped), scheduled on DISCONNECTED / start failure
 * and consumed by mqtt_client_service(). The event handler only sets
 * flags, never destroys the client while the upstream MQTT task is
 * running. Flags are protected by s_mqtt_state_mux (spinlock) so the
 * event handler can update them without blocking on the mqtt mutex
 * that serializes start/stop/init. */
static uint64_t s_next_retry_ms;
static int s_reconnect_attempts;
static bool s_reconnect_pending;
static bool s_mqtt_start_pending;
static bool s_mqtt_started;
/* OTA pause (1.3.0-rc3): set by mqtt_client_pause_polling(), cleared by
 * mqtt_client_resume_polling(). While set, mqtt_client_service() is a
 * no-op and publish helpers refuse. Preserves g_state->mqtt_enabled. */
static bool s_mqtt_ota_paused = false; /* these four: s_mqtt_state_mux */
static uint64_t s_last_ota_pause_ms = 0;
static uint64_t s_last_ota_resume_ms = 0;
static uint32_t s_publish_attempts_during_ota = 0;
static portMUX_TYPE s_mqtt_state_mux = portMUX_INITIALIZER_UNLOCKED;
/* Lock order: mqtt_lock -> esp-mqtt API lock. The esp-mqtt worker holds
 * its API lock while it runs mqtt_event_handler(), so nothing reachable
 * from the handler may take mqtt_lock or dereference s_mqtt.
 * mqtt_lock owns s_mqtt and the handle; s_mqtt_state_mux owns the flags,
 * including this one, which is true only for a live, subscribed session. */
static bool s_session_connected;
/* Topic prefixes of the current session. Written under s_mqtt_state_mux
 * and only while no worker exists, so the worker may read them directly;
 * other tasks copy them under the mux. */
static char s_session_growatt[64];
static char s_session_jk[64];
/* Nonzero while the worker is connecting; it holds the API lock for that
 * whole time, so service must not stop/destroy the client meanwhile. */
static uint64_t s_connect_started_ms;
/* Bounds one socket operation, hence one API-lock wait in polling_task. */
#define MQTT_NETWORK_TIMEOUT_MS 5000
/* TCP connect + CONNACK, plus margin. */
#define MQTT_CONNECT_GRACE_MS 15000
/* esp-mqtt sends one queued message per loop, about one per PUBACK round
 * trip. Its queued copies prefer internal RAM, so keep the limit small
 * and let the publisher wait for room within a per-cycle time budget.
 * Budget + one network timeout must stay below the 15 s task watchdog. */
#define MQTT_OUTBOX_LIMIT_BYTES 4096
#define MQTT_PUBLISH_BUDGET_MS 6000
#define MQTT_OUTBOX_RETRY_MS 20
static uint64_t s_publish_deadline_ms; /* polling_task only */
/* Mutex serializing start/stop/init and handle access in publish.
 * Prevents concurrent esp_mqtt_client_init/start/destroy from
 * app_main, polling_task (mqtt_client_service) and httpd handlers
 * corrupting the client handle / s_client_id (StoreProhibited
 * crash on .231 when the upstream worker was started before Wi-Fi
 * had an IP, then destroyed/re-created while it was connecting).
 * The mutex is created exactly once, atomically, under a critical
 * section, so two tasks racing on a NULL check cannot both create
 * it and overwrite the first handle without freeing it. */
static SemaphoreHandle_t s_mqtt_mutex;
static portMUX_TYPE s_mqtt_init_mux = portMUX_INITIALIZER_UNLOCKED;

static void mqtt_state_lock(void)
{
    portENTER_CRITICAL(&s_mqtt_state_mux);
}

static void mqtt_state_unlock(void)
{
    portEXIT_CRITICAL(&s_mqtt_state_mux);
}

static void mqtt_lock(void)
{
    if (s_mqtt_mutex) {
        xSemaphoreTake(s_mqtt_mutex, portMAX_DELAY);
    }
}

static void mqtt_unlock(void)
{
    if (s_mqtt_mutex) {
        xSemaphoreGive(s_mqtt_mutex);
    }
}

/* Caller holds mqtt_lock and has released the client (no worker). */
static void mqtt_set_session_prefixes(const mqtt_client_t *client)
{
    char growatt[64], jk[64];
    snprintf(growatt, sizeof(growatt), "%s", client->topic_base[0] ? client->topic_base : "growatt");
    snprintf(jk, sizeof(jk), "%s", client->jk_topic_base[0] ? client->jk_topic_base : "jk-bms");
    mqtt_state_lock();
    memcpy(s_session_growatt, growatt, sizeof(s_session_growatt));
    memcpy(s_session_jk, jk, sizeof(s_session_jk));
    mqtt_state_unlock();
}

static void mqtt_init_mutex(void)
{
    /* Atomic, idempotent: the first caller creates the semaphore and
     * every later caller sees it already created. Callers that race
     * here cannot both create and leak the first handle. */
    portENTER_CRITICAL(&s_mqtt_init_mux);
    if (!s_mqtt_mutex) {
        s_mqtt_mutex = xSemaphoreCreateMutex();
        if (!s_mqtt_mutex) {
            /* 1.3.0-rc8: no ESP_LOG (log mutex) inside portENTER_CRITICAL;
             * ESP_EARLY_LOGE is lock-free. */
            ESP_EARLY_LOGE(TAG, "Failed to create MQTT mutex");
        }
    }
    portEXIT_CRITICAL(&s_mqtt_init_mux);
}

static bool mqtt_gstate_enabled(void);
static portMUX_TYPE s_mqtt_stats_mux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t s_publish_attempts = 0;
static uint32_t s_publish_success = 0;
static uint32_t s_publish_failed = 0;
static uint32_t s_publish_dropped_disconnected = 0;
static uint32_t s_disconnects = 0;
static uint32_t s_mqtt_errors = 0;
static uint64_t s_last_connect_ms = 0;
static uint64_t s_last_disconnect_ms = 0;
static uint64_t s_last_publish_fail_log_ms = 0;
static uint64_t s_last_publish_ms = 0;
#define MQTT_PUBLISH_FAIL_LOG_GAP_MS 5000

static void mqtt_stats_lock(void) { portENTER_CRITICAL(&s_mqtt_stats_mux); }
static void mqtt_stats_unlock(void) { portEXIT_CRITICAL(&s_mqtt_stats_mux); }

static void mqtt_record_publish_success(void)
{
    mqtt_stats_lock();
    s_publish_attempts++;
    s_publish_success++;
    s_last_publish_ms = app_now_ms();
    mqtt_stats_unlock();
}

static void mqtt_record_publish_failed(const char *topic)
{
    uint64_t now = app_now_ms();
    bool should_log;
    mqtt_stats_lock();
    s_publish_attempts++;
    s_publish_failed++;
    should_log = (now - s_last_publish_fail_log_ms) >= MQTT_PUBLISH_FAIL_LOG_GAP_MS;
    if (should_log) s_last_publish_fail_log_ms = now;
    mqtt_stats_unlock();
    if (should_log) {
        ESP_LOGW(TAG, "MQTT publish failed topic=%s attempts=%lu success=%lu failed=%lu dropped=%lu",
                 topic ? topic : "(null)", (unsigned long)s_publish_attempts,
                 (unsigned long)s_publish_success, (unsigned long)s_publish_failed,
                 (unsigned long)s_publish_dropped_disconnected);
        syslog_client_warn("MQTT publish failed topic=%s attempts=%lu success=%lu failed=%lu dropped=%lu",
                           topic ? topic : "(null)", (unsigned long)s_publish_attempts,
                           (unsigned long)s_publish_success, (unsigned long)s_publish_failed,
                           (unsigned long)s_publish_dropped_disconnected);
    }
}

static void mqtt_record_publish_dropped(const char *topic)
{
    uint64_t now = app_now_ms();
    bool should_log;
    mqtt_stats_lock();
    s_publish_attempts++;
    s_publish_dropped_disconnected++;
    should_log = (now - s_last_publish_fail_log_ms) >= MQTT_PUBLISH_FAIL_LOG_GAP_MS;
    if (should_log) s_last_publish_fail_log_ms = now;
    mqtt_stats_unlock();
    if (should_log) {
        ESP_LOGW(TAG, "MQTT publish dropped (disconnected) topic=%s attempts=%lu success=%lu failed=%lu dropped=%lu",
                 topic ? topic : "(null)", (unsigned long)s_publish_attempts,
                 (unsigned long)s_publish_success, (unsigned long)s_publish_failed,
                 (unsigned long)s_publish_dropped_disconnected);
        syslog_client_warn("MQTT publish dropped (disconnected) topic=%s attempts=%lu success=%lu failed=%lu dropped=%lu",
                           topic ? topic : "(null)", (unsigned long)s_publish_attempts,
                           (unsigned long)s_publish_success, (unsigned long)s_publish_failed,
                           (unsigned long)s_publish_dropped_disconnected);
    }
}

static void mqtt_record_disconnect(void)
{
    mqtt_stats_lock();
    s_disconnects++;
    s_last_disconnect_ms = app_now_ms();
    mqtt_stats_unlock();
}

static void mqtt_record_error(void)
{
    mqtt_stats_lock();
    s_mqtt_errors++;
    mqtt_stats_unlock();
}

static void mqtt_record_connect(void)
{
    mqtt_stats_lock();
    s_last_connect_ms = app_now_ms();
    mqtt_stats_unlock();
}

void mqtt_client_get_stats(mqtt_stats_t *out)
{
    if (!out) return;
    mqtt_stats_lock();
    out->publish_attempts = s_publish_attempts;
    out->publish_success = s_publish_success;
    out->publish_failed = s_publish_failed;
    out->publish_dropped_disconnected = s_publish_dropped_disconnected;
    out->disconnects = s_disconnects;
    out->errors = s_mqtt_errors;
    out->last_connect_ms = s_last_connect_ms;
    out->last_disconnect_ms = s_last_disconnect_ms;
    out->last_publish_ms = s_last_publish_ms;
    mqtt_stats_unlock();
    mqtt_state_lock();
    out->reconnect_attempts = (uint32_t)s_reconnect_attempts;
    out->next_retry_ms = s_next_retry_ms;
    out->started = s_mqtt_started;
    out->pending = s_mqtt_start_pending || s_reconnect_pending;
    out->connected = s_session_connected;
    out->ota_paused = s_mqtt_ota_paused;
    out->last_ota_pause_ms = s_last_ota_pause_ms;
    out->last_ota_resume_ms = s_last_ota_resume_ms;
    out->publish_attempts_during_ota = s_publish_attempts_during_ota;
    mqtt_state_unlock();
    out->enabled = mqtt_gstate_enabled();
}

bool mqtt_client_is_ota_paused(void)
{
    mqtt_state_lock();
    bool paused = s_mqtt_ota_paused;
    mqtt_state_unlock();
    return paused;
}
static void mqtt_client_release(mqtt_client_t *client);

void mqtt_client_pause_polling(void)
{
    if (mqtt_client_is_ota_paused()) return;
    mqtt_init_mutex();
    mqtt_lock();
    char host[64] = {0};
    char topic[64] = {0}, jk[64] = {0};
    if (s_mqtt) {
        strncpy(host, s_mqtt->host, sizeof(host) - 1);
        strncpy(topic, s_mqtt->topic_base, sizeof(topic) - 1);
        strncpy(jk, s_mqtt->jk_topic_base, sizeof(jk) - 1);
        /* Release under mqtt_lock: stop/disconnect/destroy the handle so no
         * MQTT activity can occur during esp_ota_begin/write/end/set_boot. */
        mqtt_client_release(s_mqtt);
    }
    mqtt_state_lock();
    s_mqtt_ota_paused = true;
    s_last_ota_pause_ms = app_now_ms();
    s_mqtt_start_pending = false;
    s_mqtt_started = false;
    s_reconnect_pending = false;
    s_next_retry_ms = 0;
    s_reconnect_attempts = 0;
    mqtt_state_unlock();
    mqtt_unlock();
    ESP_LOGI(TAG, "MQTT OTA paused: host=%s topic=%s jk=%s (handle released, pending/started/reconnect cleared)",
             host[0] ? host : "(none)", topic[0] ? topic : "(none)", jk[0] ? jk : "(none)");
    syslog_client_info("MQTT OTA paused: host=%s topic=%s jk=%s", host[0] ? host : "(none)", topic[0] ? topic : "(none)", jk[0] ? jk : "(none)");
}

void mqtt_client_resume_polling(void)
{
    mqtt_state_lock();
    if (!s_mqtt_ota_paused) {
        mqtt_state_unlock();
        return;
    }
    s_mqtt_ota_paused = false;
    s_last_ota_resume_ms = app_now_ms();
    uint64_t paused_ms = s_last_ota_resume_ms - s_last_ota_pause_ms;
    uint32_t refused = s_publish_attempts_during_ota;
    mqtt_state_unlock();
    ESP_LOGI(TAG, "MQTT OTA resumed (was paused for %llu ms, publish_attempts_during_ota=%u)",
             (unsigned long long)paused_ms,
             refused);
    syslog_client_info("MQTT OTA resumed (was paused for %llu ms, publish_attempts_during_ota=%u)",
                       (unsigned long long)paused_ms,
                       refused);
    if (mqtt_gstate_enabled()) {
        mqtt_client_mark_start_pending();
    }
}

static void mqtt_client_clear_reconnect(void)
{
    mqtt_state_lock();
    s_reconnect_attempts = 0;
    s_next_retry_ms = 0;
    s_reconnect_pending = false;
    mqtt_state_unlock();
}

static void mqtt_client_schedule_reconnect(const char *reason)
{
    mqtt_state_lock();
    if (s_mqtt_ota_paused) { /* No reconnect scheduling during OTA. */
        mqtt_state_unlock();
        return;
    }
    /* Reached from the event handler: flags only. Service checks
     * s_mqtt/enabled/host under mqtt_lock before starting. */
    if (s_reconnect_pending && s_next_retry_ms && app_now_ms() < s_next_retry_ms) {
        mqtt_state_unlock();
        return;
    }
    int attempt = ++s_reconnect_attempts;
    uint64_t delay_ms = attempt == 1 ? 5000 : (attempt == 2 ? 10000 : 30000);
    s_next_retry_ms = app_now_ms() + delay_ms;
    s_reconnect_pending = true;
    mqtt_state_unlock();
    ESP_LOGW(TAG, "MQTT reconnect scheduled attempt=%d in %llu ms (reason=%s)",
             attempt, (unsigned long long)delay_ms, reason ? reason : "unknown");
    syslog_client_warn("MQTT reconnect scheduled attempt=%d in %llu ms (reason=%s)",
                        attempt, (unsigned long long)delay_ms, reason ? reason : "unknown");
}

bool mqtt_client_is_connected(void)
{
    /* No mqtt_lock: HTTP status and health checks must not wait behind a
     * start/stop/publish. */
    mqtt_state_lock();
    bool connected = s_session_connected;
    mqtt_state_unlock();
    return connected;
}

static bool s_wifi_ready_prev = false;
static bool s_wifi_ready_prev_set = false;
bool mqtt_client_wifi_ready(void)
{
    if (!g_state) return true;
    app_state_take_lock();
    bool ready = !g_state->wifi_enabled || !g_state->wifi_ssid[0] ||
                 g_state->wifi_sta_connected || strcmp(g_state->wifi_mode, "AP") == 0;
    app_state_give_lock();
    if (!s_wifi_ready_prev_set || ready != s_wifi_ready_prev) {
        bool previous = s_wifi_ready_prev_set ? s_wifi_ready_prev : !ready;
        s_wifi_ready_prev_set = true;
        s_wifi_ready_prev = ready;
        ESP_LOGI(TAG, "Wi-Fi readiness transition: ready=%d (previous=%d)", (int)ready, (int)previous);
        syslog_client_info("Wi-Fi readiness transition: ready=%d (previous=%d)", (int)ready, (int)previous);
    }
    return ready;
}

/* v1.1.9: mark/notify must set client->enabled under mqtt_lock, not only
 * the pending flag. mqtt_client_init() used to reset enabled=false and
 * clear the pending flag, so deferred mqtt_client_start() after init
 * never satisfied mqtt_client_service()'s enabled gate and MQTT stayed
 * permanently disconnected after v1.1.8's Wi-Fi deferral. */
static void mqtt_set_client_enabled(bool enabled)
{
    mqtt_init_mutex();
    mqtt_lock();
    if (s_mqtt) s_mqtt->enabled = enabled;
    mqtt_unlock();
}

static bool mqtt_gstate_enabled(void)
{
    if (!g_state) return false;
    app_state_take_lock();
    bool enabled = g_state->mqtt_enabled;
    app_state_give_lock();
    return enabled;
}

bool mqtt_client_health_enabled(void) { return mqtt_gstate_enabled(); }

static volatile bool s_panic_mqtt_connected = false;
bool mqtt_panic_connected(void) { return s_panic_mqtt_connected; }

void mqtt_client_mark_start_pending(void)
{
    if (mqtt_gstate_enabled()) {
        mqtt_set_client_enabled(true);
    }
    mqtt_state_lock();
    s_mqtt_start_pending = true;
    if (!s_next_retry_ms) s_next_retry_ms = app_now_ms();
    mqtt_state_unlock();
    ESP_LOGI(TAG, "MQTT start marked pending (waiting for Wi-Fi)");
    syslog_client_info("MQTT start marked pending (waiting for Wi-Fi)");
}

void mqtt_client_notify_wifi_ready(void)
{
    if (mqtt_gstate_enabled()) {
        mqtt_set_client_enabled(true);
    }
    mqtt_state_lock();
    s_mqtt_start_pending = true;
    s_next_retry_ms = app_now_ms();
    mqtt_state_unlock();
    ESP_LOGI(TAG, "MQTT notified Wi-Fi ready, start pending");
    syslog_client_info("MQTT notified Wi-Fi ready, start pending");
}
/* Legacy growatt/metrics scaling, matched to the old dongle payload.
 * Power H is the 32-bit pair * 0.1. Power L is that same value * 256.
 * Energy H uses the old (high << 8) | low combine, then * 0.1.
 * Energy L is the low word * 25.6. */
static uint32_t pair_u32(uint16_t hi, uint16_t lo)
{
    return ((uint32_t)hi << 16) | lo;
}

static double power_h(uint16_t hi, uint16_t lo)
{
    return (double)pair_u32(hi, lo) * 0.1;
}

static double power_l(uint16_t hi, uint16_t lo)
{
    return power_h(hi, lo) * 256.0;
}

static double energy_h(uint16_t hi, uint16_t lo)
{
    return (double)(((uint32_t)hi << 8) | lo) * 0.1;
}

static double energy_l(uint16_t lo)
{
    return (double)lo * 25.6;
}

static double signed_power_h(uint16_t hi, uint16_t lo)
{
    return (double)(int32_t)pair_u32(hi, lo) * 0.1;
}

static void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t event = event_data;
    if (!event) return;
    esp_mqtt_client_handle_t client = event->client;
    if ((esp_mqtt_event_id_t)event_id != MQTT_EVENT_DATA) {
        ESP_LOGI(TAG, "MQTT event %d (event_id=%d)", (int)event_id, (int)event_id);
    }
    switch ((esp_mqtt_event_id_t)event_id) {
        case MQTT_EVENT_BEFORE_CONNECT:
            mqtt_state_lock();
            s_connect_started_ms = app_now_ms();
            mqtt_state_unlock();
            break;
        case MQTT_EVENT_CONNECTED:
            ESP_LOGI(TAG, "MQTT connected (session_present=%d client_id=%s)",
                     (int)event->session_present, s_client_id[0] ? s_client_id : "(none)");
            syslog_client_info("MQTT connected (session_present=%d client_id=%s)",
                               (int)event->session_present, s_client_id[0] ? s_client_id : "(none)");
            mqtt_record_connect();
            {
                static const struct { bool jk; const char *name; } commands[] = {
                    {false, "polling"}, {false, "poll"}, {false, "toggle"},
                    {false, "reset"}, {false, "output"}, {false, "charger"},
                    {true, "charging"}, {true, "discharging"}, {true, "emergency"},
                };
                bool subscribed = true;
                for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++) {
                    char topic[128];
                    snprintf(topic, sizeof(topic), "%s/command/%s",
                             commands[i].jk ? s_session_jk : s_session_growatt, commands[i].name);
                    if (esp_mqtt_client_subscribe_single(client, topic, 1) < 0) {
                        subscribed = false;
                        break;
                    }
                }
                if (!subscribed) {
                    /* Each failed write can hold the API lock for the full
                     * network timeout; reconnect instead of trying the rest.
                     * The DISCONNECTED event then schedules the retry. */
                    ESP_LOGW(TAG, "MQTT command subscribe failed, reconnecting");
                    syslog_client_warn("MQTT command subscribe failed, reconnecting");
                    esp_mqtt_client_disconnect(client);
                    break;
                }
                /* After subscribing: publishers would otherwise wait on the
                 * API lock for all nine writes. One critical section, so
                 * service never sees "started, not connecting, not
                 * connected" and restarts a healthy client. */
                mqtt_state_lock();
                s_session_connected = true;
                s_mqtt_started = true;
                s_mqtt_start_pending = false;
                s_connect_started_ms = 0;
                s_reconnect_attempts = 0;
                s_next_retry_ms = 0;
                s_reconnect_pending = false;
                mqtt_state_unlock();
                s_panic_mqtt_connected = true;
            }
            break;
        case MQTT_EVENT_DISCONNECTED:
            s_panic_mqtt_connected = false;
            if (event->error_handle) {
                ESP_LOGW(TAG, "MQTT disconnected event=%d error_type=%d connect_return_code=%d esp_tls_last_esp_err=%d (%s) esp_tls_stack_err=%d sock_errno=%d",
                         (int)event_id, (int)event->error_handle->error_type,
                         (int)event->error_handle->connect_return_code,
                         (int)event->error_handle->esp_tls_last_esp_err,
                         esp_err_to_name(event->error_handle->esp_tls_last_esp_err),
                         event->error_handle->esp_tls_stack_err,
                         event->error_handle->esp_transport_sock_errno);
                syslog_client_warn("MQTT disconnected event=%d error_type=%d connect_return_code=%d esp_tls_last_esp_err=%d (%s) esp_tls_stack_err=%d sock_errno=%d",
                                   (int)event_id, (int)event->error_handle->error_type,
                                   (int)event->error_handle->connect_return_code,
                                   (int)event->error_handle->esp_tls_last_esp_err,
                                   esp_err_to_name(event->error_handle->esp_tls_last_esp_err),
                                   event->error_handle->esp_tls_stack_err,
                                   event->error_handle->esp_transport_sock_errno);
            } else {
                ESP_LOGW(TAG, "MQTT disconnected event=%d (no error_handle, handle=%p)",
                         (int)event_id, (void *)client);
                syslog_client_warn("MQTT disconnected event=%d (no error_handle)", (int)event_id);
            }
            mqtt_record_disconnect();
            mqtt_state_lock();
            s_session_connected = false;
            s_mqtt_started = false;
            s_connect_started_ms = 0;
            mqtt_state_unlock();
            /* Do not depend solely on upstream auto-reconnect: schedule an
             * explicit restart with 5 s -> 10 s -> 30 s backoff. The
             * actual restart is done by mqtt_client_service(). */
            mqtt_client_schedule_reconnect("disconnected");
            break;
        case MQTT_EVENT_ERROR:
            s_panic_mqtt_connected = false;
            if (event->error_handle) {
                ESP_LOGW(TAG, "MQTT error event=%d error_type=%d connect_return_code=%d esp_tls_last_esp_err=%d (%s) esp_tls_stack_err=%d sock_errno=%d",
                         (int)event_id, (int)event->error_handle->error_type,
                         (int)event->error_handle->connect_return_code,
                         (int)event->error_handle->esp_tls_last_esp_err,
                         esp_err_to_name(event->error_handle->esp_tls_last_esp_err),
                         event->error_handle->esp_tls_stack_err,
                         event->error_handle->esp_transport_sock_errno);
                syslog_client_warn("MQTT error event=%d error_type=%d connect_return_code=%d esp_tls_last_esp_err=%d (%s) esp_tls_stack_err=%d sock_errno=%d",
                                   (int)event_id, (int)event->error_handle->error_type,
                                   (int)event->error_handle->connect_return_code,
                                   (int)event->error_handle->esp_tls_last_esp_err,
                                   esp_err_to_name(event->error_handle->esp_tls_last_esp_err),
                                   event->error_handle->esp_tls_stack_err,
                                   event->error_handle->esp_transport_sock_errno);
            } else {
                ESP_LOGW(TAG, "MQTT error event=%d (no error_handle, handle=%p)", (int)event_id, (void *)client);
                syslog_client_warn("MQTT error event=%d (no error_handle)", (int)event_id);
            }
            mqtt_record_error();
            mqtt_state_lock();
            s_session_connected = false;
            s_mqtt_started = false;
            mqtt_state_unlock();
            mqtt_client_schedule_reconnect("error");
            break;
        case MQTT_EVENT_DATA:
            if (event->topic && event->topic_len > 0 && event->data && event->data_len > 0) {
                char topic[128] = {0};
                char payload[256] = {0};
                int tlen = event->topic_len < (int)sizeof(topic) - 1 ? event->topic_len : sizeof(topic) - 1;
                int plen = event->data_len < (int)sizeof(payload) - 1 ? event->data_len : sizeof(payload) - 1;
                memcpy(topic, event->topic, tlen);
                memcpy(payload, event->data, plen);
                mqtt_client_handle_command(topic, payload);
            }
            break;
        default:
            break;
    }
}

/* Caller must hold mqtt_lock. The handle is destroyed and handle/connected
 * are cleared under that same lock, so a concurrent publish that holds
 * mqtt_lock cannot use a stale handle or read connected after release. */
static void mqtt_client_release(mqtt_client_t *client)
{
    if (!client || !client->handle) return;
    mqtt_state_lock();
    s_session_connected = false;
    mqtt_state_unlock();
    esp_mqtt_client_stop(client->handle);
    esp_mqtt_client_disconnect(client->handle);
    esp_mqtt_client_destroy(client->handle);
    client->handle = NULL;
    mqtt_state_lock();
    s_session_connected = false; /* a late CONNECTED may have set it again */
    s_mqtt_started = false;
    s_connect_started_ms = 0;
    mqtt_state_unlock();
}

bool mqtt_prefix_is_bare_default(const char *prefix)
{
    if (!prefix || !prefix[0]) return false;
    return strcmp(prefix, "growatt") == 0 || strcmp(prefix, "jk-bms") == 0;
}

bool mqtt_prefixes_collide(const char *growatt, const char *jk)
{
    if (!growatt || !growatt[0] || !jk || !jk[0]) return false;
    return strcmp(growatt, jk) == 0;
}

bool mqtt_validate_topic_prefixes(const char *growatt, const char *jk, char *err, size_t err_len)
{
    if (err && err_len) err[0] = '\0';
    if (!growatt || !growatt[0] || !jk || !jk[0]) {
        if (err && err_len) snprintf(err, err_len, "Topic prefixes must not be empty");
        return false;
    }
    if (mqtt_prefixes_collide(growatt, jk)) {
        if (err && err_len)
            snprintf(err, err_len, "Growatt and JK-BMS topic prefixes collide (%s)", growatt);
        return false;
    }
    return true;
}

void mqtt_suggest_unique_prefix(const char *base, const char *device_id, char *out, size_t out_size)
{
    if (!out || out_size == 0) return;
    out[0] = '\0';
    if (!base || !base[0]) return;
    /* Prefer a human-readable device_id when it is plain alphanumeric/-/_ . */
    if (device_id && device_id[0]) {
        bool ok = true;
        for (const char *p = device_id; *p; p++) {
            if (!(((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                   (*p >= '0' && *p <= '9') || *p == '-' || *p == '_')))
                ok = false;
        }
        if (ok) {
            snprintf(out, out_size, "%s-%s", base, device_id);
            return;
        }
    }
    uint8_t mac[6] = {0};
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK) {
        esp_read_mac(mac, ESP_MAC_BASE);
    }
    if (mac[0] || mac[1] || mac[2] || mac[3] || mac[4] || mac[5]) {
        snprintf(out, out_size, "%s-%02x%02x%02x%02x%02x%02x",
                 base, mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    } else {
        snprintf(out, out_size, "%s-default", base);
    }
}

void mqtt_log_topic_prefix_warning(const char *growatt, const char *jk)
{
    bool g_bare = mqtt_prefix_is_bare_default(growatt);
    bool j_bare = mqtt_prefix_is_bare_default(jk);
    if (!g_bare && !j_bare) return;
    if (g_bare && j_bare)
        ESP_LOGW(TAG, "Both MQTT topic prefixes use bare defaults (%s/%s); other devices may collide. "
                      "Use device-unique prefixes, e.g. growatt-<device_id or MAC> / jk-bms-<device_id or MAC>",
                      growatt, jk);
    else
        ESP_LOGW(TAG, "MQTT topic prefix '%s' is the bare default with no device-specific suffix; "
                      "use a device-unique suffix (see GET /mqtt_status suggested_* fields)",
                      g_bare ? growatt : jk);
}

bool mqtt_password_is_default(const char *password)
{
    return password && strcmp(password, "test1234") == 0;
}

void mqtt_client_init(mqtt_client_t *client)
{
    if (!client) return;
    /* Create mutex first (boot single-threaded), then serialize
     * handle replacement. Double-init (previously app_main called
     * init() again after app_state_init) used to destroy the live
     * client and re-create it while the upstream task was connecting.
     * Callers must not call init() twice on the same client. */
    mqtt_init_mutex();
    mqtt_lock();
    /* Connect/save used to memset the live handle away, leaving the old
     * client running. A second client with the same ID then fought it. */
    mqtt_client_release(client);
    int saved_port = client->port;
    bool saved_tls = client->use_tls;
    bool saved_enabled = client->enabled || (g_state && g_state->mqtt_enabled);
    /* Preserve any existing client credentials/host/topics if the g_state
     * side is empty (e.g. init called before settings_load, or a transient
     * clear): a memset + copy from empty g_state used to overwrite a live
     * configured client with the hard-coded defaults and lose the real
     * broker credentials on every boot. */
    char saved_host[64] = {0}, saved_user[32] = {0}, saved_password[64] = {0};
    char saved_topic[64] = {0}, saved_jk[64] = {0};
    strncpy(saved_host, client->host, sizeof(saved_host) - 1);
    strncpy(saved_user, client->user, sizeof(saved_user) - 1);
    strncpy(saved_password, client->password, sizeof(saved_password) - 1);
    strncpy(saved_topic, client->topic_base, sizeof(saved_topic) - 1);
    strncpy(saved_jk, client->jk_topic_base, sizeof(saved_jk) - 1);
    memset(client, 0, sizeof(*client));
    if (g_state) {
        app_state_take_lock();
        if (g_state->mqtt_host[0]) strncpy(client->host, g_state->mqtt_host, sizeof(client->host) - 1);
        else if (saved_host[0]) strncpy(client->host, saved_host, sizeof(client->host) - 1);
        if (g_state->mqtt_user[0]) strncpy(client->user, g_state->mqtt_user, sizeof(client->user) - 1);
        else if (saved_user[0]) strncpy(client->user, saved_user, sizeof(client->user) - 1);
        if (g_state->mqtt_password[0]) strncpy(client->password, g_state->mqtt_password, sizeof(client->password) - 1);
        else if (saved_password[0]) strncpy(client->password, saved_password, sizeof(client->password) - 1);
        if (g_state->mqtt_topic[0]) strncpy(client->topic_base, g_state->mqtt_topic, sizeof(client->topic_base) - 1);
        else if (saved_topic[0]) strncpy(client->topic_base, saved_topic, sizeof(client->topic_base) - 1);
        if (g_state->jk_bms_topic[0]) strncpy(client->jk_topic_base, g_state->jk_bms_topic, sizeof(client->jk_topic_base) - 1);
        else if (saved_jk[0]) strncpy(client->jk_topic_base, saved_jk, sizeof(client->jk_topic_base) - 1);
        app_state_give_lock();
    }
    if (!client->jk_topic_base[0]) strncpy(client->jk_topic_base, "jk-bms", sizeof(client->jk_topic_base) - 1);
    if (!client->topic_base[0]) strncpy(client->topic_base, "growatt", sizeof(client->topic_base) - 1);
    client->port = saved_port > 0 ? saved_port : 1883;
    client->use_tls = saved_tls;
    /* v1.1.9: preserve enabled across init like port/use_tls, otherwise
     * re-init after a deferred start resets enabled=false and
     * mqtt_client_service() can never start the client. */
    client->enabled = saved_enabled;
    mqtt_set_session_prefixes(client);
    s_mqtt = client;
    mqtt_client_clear_reconnect();
    mqtt_state_lock();
    s_mqtt_started = false;
    s_mqtt_start_pending = false;
    mqtt_state_unlock();
    /* 1.3.0-rc8: snapshot topics/password before unlocking; log after
     * mqtt_unlock(). Warning logs were previously inside mqtt_lock(). */
    char init_topic[64] = {0}, init_jk[64] = {0}, init_password[64] = {0};
    strncpy(init_topic, client->topic_base, sizeof(init_topic) - 1);
    strncpy(init_jk, client->jk_topic_base, sizeof(init_jk) - 1);
    strncpy(init_password, client->password, sizeof(init_password) - 1);
    mqtt_unlock();
    /* Bare defaults are warned, not auto-renamed: changing the published
     * topics on boot would break existing subscribers/Grafana silently. */
    mqtt_log_topic_prefix_warning(init_topic, init_jk);
    if (mqtt_password_is_default(init_password))
        ESP_LOGW(TAG, "MQTT password is the insecure default (test1234); change it on first setup");
}

esp_err_t mqtt_client_start(mqtt_client_t *client)
{
    if (mqtt_client_is_ota_paused()) {
        ESP_LOGW(TAG, "MQTT start refused: OTA paused");
        syslog_client_warn("MQTT start refused: OTA paused");
        return ESP_ERR_INVALID_STATE;
    }
    if (!client || !client->host[0]) return ESP_ERR_INVALID_ARG;
    /* Guard re-entry: if already connected with a live handle, do not
     * destroy/re-create the client (double-init / double-start from
     * app_main, polling task and httpd handlers raced the upstream
     * worker task on .231). Check under mqtt_lock, the same lock that
     * guards handle/connected in publish and release. */
    mqtt_init_mutex();
    mqtt_lock();
    bool already_connected = s_mqtt == client && client->handle && mqtt_client_is_connected();
    mqtt_unlock();
    if (already_connected) {
        ESP_LOGI(TAG, "MQTT start ignored: already connected");
        syslog_client_debug("MQTT start ignored: already connected");
        return ESP_OK;
    }
    /* Defer until Wi-Fi STA has an IP (or AP fallback). Starting before
     * the STA join fails with "Host is unreachable" and can corrupt the
     * upstream MQTT worker stack; display mqtt_mon.c does the same
     * Wi-Fi guard. mqtt_client_service() retries via pending flag. */
    if (!mqtt_client_wifi_ready()) {
        char wifi_mode[8] = {0}, wifi_ip[16] = {0};
        bool sta_connected = false;
        if (g_state) {
            app_state_take_lock();
            strncpy(wifi_mode, g_state->wifi_mode, sizeof(wifi_mode) - 1);
            strncpy(wifi_ip, g_state->wifi_sta_ip, sizeof(wifi_ip) - 1);
            sta_connected = g_state->wifi_sta_connected;
            app_state_give_lock();
        }
        ESP_LOGW(TAG, "MQTT start deferred: Wi-Fi STA not connected yet (mode=%s sta_connected=%d ip=%s host=%s port=%d)",
                  wifi_mode, (int)sta_connected, wifi_ip, client->host, client->port);
        syslog_client_warn("MQTT start deferred: Wi-Fi STA not connected yet (mode=%s sta_connected=%d ip=%s host=%s port=%d)",
                           wifi_mode, (int)sta_connected, wifi_ip, client->host, client->port);
        /* Explicit start intent: keep enabled=true even if g_state flag
         * is still false, so a deferred start is not dropped by init. */
        mqtt_init_mutex();
        mqtt_lock();
        client->enabled = true;
        mqtt_unlock();
        mqtt_client_mark_start_pending();
        return ESP_ERR_WIFI_NOT_CONNECT;
    }
    mqtt_init_mutex();
    mqtt_lock();
    /* OTA may have paused MQTT since the check above. */
    if (mqtt_client_is_ota_paused()) {
        mqtt_unlock();
        return ESP_ERR_INVALID_STATE;
    }
    /* Refresh the client from g_state before connecting: settings_load /
     * POST /mqtt_config update g_state, but a stale client (populated
     * before load or by a previous init) used to keep the default host/
     * user/password. Re-sync here so start never uses stale credentials. */
    if (g_state) {
        app_state_take_lock();
        if (g_state->mqtt_host[0]) strncpy(client->host, g_state->mqtt_host, sizeof(client->host) - 1);
        if (g_state->mqtt_user[0]) strncpy(client->user, g_state->mqtt_user, sizeof(client->user) - 1);
        if (g_state->mqtt_password[0]) strncpy(client->password, g_state->mqtt_password, sizeof(client->password) - 1);
        if (g_state->mqtt_topic[0]) strncpy(client->topic_base, g_state->mqtt_topic, sizeof(client->topic_base) - 1);
        if (g_state->jk_bms_topic[0]) strncpy(client->jk_topic_base, g_state->jk_bms_topic, sizeof(client->jk_topic_base) - 1);
        if (g_state->mqtt_client.port > 0) client->port = g_state->mqtt_client.port;
        client->use_tls = g_state->mqtt_client.use_tls;
        app_state_give_lock();
    }
    /* Mark intent before attempting: a failed start must be retryable
     * via mqtt_client_service() backoff instead of leaving a dead
     * (handle==NULL) client that no DISCONNECTED event will ever reach. */
    /* Re-check under the same lock that serializes release/init: a
     * concurrent start that acquired mqtt_lock first may have already
     * connected. Do not destroy/re-create in that case. */
    if (s_mqtt == client && client->handle && mqtt_client_is_connected()) {
        mqtt_unlock();
        ESP_LOGI(TAG, "MQTT start ignored (re-check under lock): already connected");
        syslog_client_debug("MQTT start ignored (re-check under lock): already connected");
        return ESP_OK;
    }
    client->enabled = true;
    mqtt_client_release(client);
    mqtt_set_session_prefixes(client);
    esp_mqtt_client_config_t config = {0};
    config.network.timeout_ms = MQTT_NETWORK_TIMEOUT_MS;
    config.outbox.limit = MQTT_OUTBOX_LIMIT_BYTES;
    config.broker.address.hostname = client->host;
    config.broker.address.port = client->port;
    config.broker.address.transport = client->use_tls ? MQTT_TRANSPORT_OVER_SSL : MQTT_TRANSPORT_OVER_TCP;
    if (client->use_tls) {
        config.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
    }
    config.credentials.authentication.password = client->password;
    config.credentials.username = client->user;
    uint8_t mac[6] = {0};
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK) {
        esp_read_mac(mac, ESP_MAC_BASE);
    }
    snprintf(s_client_id, sizeof(s_client_id), "esp32s3-%02x%02x%02x%02x%02x%02x",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    config.credentials.client_id = s_client_id;
    /* Broker at 192.168.8.200 closes the connection on MQTT 3.1.1 /
     * 5.0 (no CONNACK); it only answers 3.1.0. Use 3.1 (3.1.0) so the
     * worker negotiates a protocol the broker accepts. */
    config.session.protocol_ver = MQTT_PROTOCOL_V_3_1;
    client->handle = esp_mqtt_client_init(&config);
    if (!client->handle) {
        /* 1.3.0-rc8: unlock before ESP_LOG/syslog/schedule_reconnect. */
        const char *init_host = client->host;
        int init_port = client->port;
        bool init_tls = client->use_tls;
        mqtt_unlock();
        ESP_LOGE(TAG, "Failed to init MQTT client (host=%s port=%d client_id=%s tls=%d)",
                  init_host, init_port, s_client_id, (int)init_tls);
        syslog_client_error("Failed to init MQTT client (host=%s port=%d client_id=%s)",
                             init_host, init_port, s_client_id);
        mqtt_client_schedule_reconnect("init");
        return ESP_FAIL;
    }
    esp_mqtt_client_register_event(client->handle, MQTT_EVENT_ANY, mqtt_event_handler, client);
    /* Set flags before the worker can run, so an immediate DISCONNECTED
     * and the retry it schedules are not overwritten afterwards.
     * Attempts are cleared on CONNECTED, not here: starting the worker
     * proves nothing, and clearing pinned the backoff at 5 s. */
    mqtt_state_lock();
    s_next_retry_ms = 0;
    s_reconnect_pending = false;
    s_mqtt_started = true;
    s_mqtt_start_pending = false;
    s_connect_started_ms = app_now_ms();
    mqtt_state_unlock();
    esp_err_t err = esp_mqtt_client_start(client->handle);
    if (err != ESP_OK) {
        esp_err_t start_err = err;
        const char *start_host = client->host;
        int start_port = client->port;
        mqtt_client_release(client);
        mqtt_unlock();
        ESP_LOGE(TAG, "esp_mqtt_client_start failed: %s (%d) host=%s port=%d client_id=%s",
                  esp_err_to_name(start_err), (int)start_err, start_host, start_port, s_client_id);
        syslog_client_error("esp_mqtt_client_start failed: %s (%d) host=%s port=%d client_id=%s",
                             esp_err_to_name(start_err), (int)start_err, start_host, start_port, s_client_id);
        mqtt_client_schedule_reconnect("start");
        return start_err;
    }
    if (err == ESP_OK) {
        client->enabled = true;
        if (g_state) {
            app_state_take_lock();
            g_state->mqtt_enabled = true;
            app_state_give_lock();
        }
        /* v1.1.11: release mqtt_lock before settings_save_mqtt() so a
         * concurrent poll_once holding app_state_lock cannot deadlock
         * against save taking app_state_lock while mqtt_lock is held. */
        mqtt_unlock();
        settings_save_mqtt();
        app_state_log("MQTT started");
        syslog_client_info("MQTT started");
    } else {
        mqtt_unlock();
    }
    return err;
}

esp_err_t mqtt_client_stop(mqtt_client_t *client)
{
    if (!client) return ESP_OK;
    mqtt_init_mutex();
    mqtt_lock();
    mqtt_client_release(client);
    mqtt_client_clear_reconnect();
    mqtt_state_lock();
    s_mqtt_start_pending = false;
    s_mqtt_started = false;
    mqtt_state_unlock();
    client->enabled = false;
    if (g_state) {
        app_state_take_lock();
        g_state->mqtt_enabled = false;
        app_state_give_lock();
    }
    /* v1.1.11: release mqtt_lock before NVS I/O (same reason as start). */
    mqtt_unlock();
    settings_save_mqtt();
    return ESP_OK;
}

static esp_err_t s_last_publish_err = ESP_OK;

void mqtt_client_publish_begin(void)
{
    s_publish_deadline_ms = app_now_ms() + MQTT_PUBLISH_BUDGET_MS;
}

/* Queue one QoS 1 message. esp-mqtt copies topic and payload, and its own
 * worker writes the socket. Success means queued, not acknowledged. */
static esp_err_t mqtt_publish_text(const char *topic, const char *text, int retain)
{
    if (!topic || !text) return ESP_ERR_INVALID_ARG;
    mqtt_init_mutex();
    int id = -2;
    while (true) {
        uint64_t now = app_now_ms();
        /* Budget spent: skip the rest of this cycle without touching any
         * lock, so slow calls cannot add up to a watchdog timeout. */
        if (now >= s_publish_deadline_ms) break;
        if (!s_mqtt_mutex ||
            xSemaphoreTake(s_mqtt_mutex, pdMS_TO_TICKS(s_publish_deadline_ms - now)) != pdTRUE) break;
        mqtt_state_lock();
        bool paused = s_mqtt_ota_paused;
        if (paused) s_publish_attempts_during_ota++;
        mqtt_state_unlock();
        if (paused) {
            mqtt_unlock();
            ESP_LOGW(TAG, "MQTT publish refused: OTA paused topic=%s", topic);
            syslog_client_warn("MQTT publish refused: OTA paused topic=%s", topic);
            return ESP_ERR_INVALID_STATE;
        }
        if (!s_mqtt || !s_mqtt->handle || !mqtt_client_is_connected()) {
            mqtt_unlock();
            mqtt_record_publish_dropped(topic);
            s_last_publish_err = ESP_ERR_INVALID_STATE;
            return ESP_ERR_INVALID_STATE;
        }
        /* mqtt_lock keeps the handle alive for the call; it is never held
         * while waiting for outbox room. */
        id = esp_mqtt_client_enqueue(s_mqtt->handle, topic, text, strlen(text), 1, retain, true);
        mqtt_unlock();
        if (id != -2) break;
        vTaskDelay(pdMS_TO_TICKS(MQTT_OUTBOX_RETRY_MS));
    }
    if (id < 0) {
        mqtt_record_publish_failed(topic); /* throttled log */
        s_last_publish_err = ESP_FAIL;
        return ESP_FAIL;
    }
    mqtt_record_publish_success();
    s_last_publish_err = ESP_OK;
    return ESP_OK;
}

static esp_err_t mqtt_publish_json(const char *topic, const char *json)
{
    return mqtt_publish_text(topic, json, 0);
}

static float jk_cell_voltage(const jk_bms_state_t *bms, uint8_t cell_num)
{
    /* JK02_32S reports a 0-based cell number. */
    int idx = cell_num;
    if (idx < 0 || idx >= JK_BMS_MAX_CELLS) {
        return bms->avg_cell_voltage;
    }
    return bms->cell_voltages[idx] ? bms->cell_voltages[idx] : bms->avg_cell_voltage;
}

static float mqtt_eta_hours_or_none(float hours)
{
    /* -1 = no estimate. Reject non-finite / absurd hours so a near-zero
     * slope cannot publish values such as 1.37e14. 1000 h = 100 % / 0.1 %/h. */
    if (hours < 0.0f) return hours;
    if (!isfinite(hours) || hours > 1000.0f) return -1.0f;
    return hours;
}

static esp_err_t mqtt_publish_value(const char *topic, float value, int decimals, int retain)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "%.*f", decimals, (double)value);
    return mqtt_publish_text(topic, buf, retain);
}

/* Copy a session topic prefix. Never takes mqtt_lock, so it cannot block
 * the polling task after the publish budget has expired. */
static void mqtt_snapshot_prefix(bool jk, char out[64])
{
    mqtt_state_lock();
    memcpy(out, jk ? s_session_jk : s_session_growatt, sizeof(s_session_jk));
    mqtt_state_unlock();
}

/* Build the growatt/metrics payload as the previous dongle published it
 * (keys and values observed on 192.168.8.200:1883). See docs/mqtt.md. */
esp_err_t mqtt_client_publish_status(mqtt_client_t *client)
{
    if (!client) return ESP_ERR_INVALID_ARG;
    char topic_base[64];
    mqtt_snapshot_prefix(false, topic_base);
    char topic[128];
    snprintf(topic, sizeof(topic), "%s/status", topic_base);
    /* Legacy plain-text status, as observed: "Trying to read MODBUS" /
     * "Success reading modbus". */
    if (g_state && g_state->growatt.input_valid && g_state->growatt.modbus_online) {
        mqtt_publish_text(topic, "Success reading modbus", 0);
    } else {
        mqtt_publish_text(topic, "Trying to read MODBUS", 0);
    }

    if (!g_state || !g_state->growatt.input_valid) return s_last_publish_err;
    const growatt_state_t *g = &g_state->growatt;
    uint16_t in[128];
    app_state_take_lock();
    memcpy(in, g->input, sizeof(in));
    app_state_give_lock();

    /* 4 KB cannot live on the 4 KB polling-task stack. */
    static char buf[4096];
    snprintf(buf, sizeof(buf),
        "{\"System_Status\":%.2f,"
        "\"Vpv1\":%.2f,\"Ppv1_H\":%.2f,\"Ppv1_L\":%.2f,"
        "\"Buck1Curr\":%.2f,"
        "\"OP_Watt_H\":%.2f,\"OP_Watt_L\":%.2f,"
        "\"OP_VA_H\":%.2f,\"OP_VA_L\":%.2f,"
        "\"ACChr_Watt_H\":%.2f,\"ACChr_Watt_L\":%.2f,"
        "\"ACChr_VA_H\":%.2f,\"ACChr_VA_L\":%.2f,"
        "\"Bat_Volt\":%.2f,\"BatterySOC\":%.2f,"
        "\"Bus_Volt\":%.2f,\"Grid_Volt\":%.2f,\"Line_Freq\":%.2f,"
        "\"OutputVolt\":%.2f,\"OutputFreq\":%.2f,\"Ouput_DCV\":%.2f,"
        "\"InvTemp\":%.2f,\"DcDc_Temp\":%.2f,\"LoadPercent\":%.2f,"
        "\"Time_Total_H\":%.2f,\"Time_Total_L\":%.2f,\"Buck1_NTC\":%.2f,"
        "\"OP_Curr\":%.2f,\"Inv_Curr\":%.2f,"
        "\"AC_InWatt_H\":%.2f,\"AC_InWatt_L\":%.2f,"
        "\"AC_InVA_H\":%.2f,\"AC_InVA_L\":%.2f,"
        "\"FaultBit\":%.2f,\"WarningBit\":%.2f,\"FaultValue\":%.2f,\"WarningValue\":%.2f,"
        "\"ConstantPowerOKFlag\":%.2f,"
        "\"Epv1_today_H\":%.2f,\"Epv1_today_L\":%.2f,"
        "\"Epv1_Total_H\":%.2f,\"Epv1_Total_L\":%.2f,"
        "\"Eac_chrToday_H\":%.2f,\"Eac_chrToday_L\":%.2f,"
        "\"Eac_chrTotal_H\":%.2f,\"Eac_chrTotal_L\":%.2f,"
        "\"Ebat_dischrToday_H\":%.2f,\"Ebat_dischrToday_L\":%.2f,"
        "\"Ebat_dischrTotal_H\":%.2f,\"Ebat_dischrTotal_L\":%.2f,"
        "\"Eac_dischrToday_H\":%.2f,\"Eac_dischrToday_L\":%.2f,"
        "\"Eac_dischrTotal_H\":%.2f,\"Eac_dischrTotal_L\":%.2f,"
        "\"Eop_dischrToday_H\":%.2f,\"Eop_dischrToday_L\":%.2f,"
        "\"ACChrCurr\":%.2f,"
        "\"AC_DisChrWatt_H\":%.2f,\"AC_DisChrWatt_L\":%.2f,"
        "\"AC_DisChrVA_H\":%.2f,\"AC_DisChrVA_L\":%.2f,"
        "\"Bat_DisChrWatt_H\":%.2f,\"Bat_DisChrWatt_L\":%.2f,"
        "\"Bat_DisChrVA_H\":%.2f,\"Bat_DisChrVA_L\":%.2f,"
        "\"Bat_Watt_H\":%.2f,\"Bat_Watt_L\":%.2f,"
        "\"BatOverCharge\":%.2f,\"MpptFanSpeed\":%.2f,\"InvFanSpeed\":%.2f}",
        (double)in[0] * 0.1,
        (double)in[1] * 0.1, power_h(in[3], in[4]), power_l(in[3], in[4]),
        (double)in[7] * 0.1,
        power_h(in[9], in[10]), power_l(in[9], in[10]),
        power_h(in[11], in[12]), power_l(in[11], in[12]),
        power_h(in[13], in[14]), power_l(in[13], in[14]),
        power_h(in[15], in[16]), (double)in[17] * 0.1,
        (double)in[17] * 0.01, (double)in[18],
        (double)in[19] * 0.1, (double)in[20] * 0.1, (double)in[21] * 0.01,
        (double)in[22] * 0.1, (double)in[23] * 0.01, (double)in[24] * 0.1,
        (double)in[25] * 0.1, (double)in[26] * 0.1, (double)in[27] * 0.1,
        (double)in[30], (double)in[31], (double)in[32] * 0.1,
        (double)in[34] * 0.1, (double)in[35] * 0.1,
        power_h(in[36], in[37]), power_l(in[36], in[37]),
        power_h(in[38], in[39]), power_l(in[38], in[39]),
        (double)in[40], (double)in[41], (double)in[42], (double)in[44],
        (double)in[47],
        energy_h(in[48], in[49]), energy_l(in[49]),
        energy_h(in[50], in[51]), energy_l(in[51]),
        energy_h(in[56], in[57]), energy_l(in[57]),
        energy_h(in[58], in[59]), energy_l(in[59]),
        energy_h(in[60], in[61]), energy_l(in[61]),
        energy_h(in[62], in[63]), energy_l(in[63]),
        energy_h(in[64], in[65]), energy_l(in[65]),
        energy_h(in[66], in[67]), energy_l(in[67]),
        energy_h(in[85], in[86]), energy_l(in[86]),
        (double)in[68] * 0.1,
        power_h(in[69], in[70]), power_l(in[69], in[70]),
        power_h(in[71], in[72]), power_l(in[71], in[72]),
        power_h(in[73], in[74]), power_l(in[73], in[74]),
        power_h(in[75], in[76]), (double)in[77] * 0.1,
        signed_power_h(in[77], in[78]), signed_power_h(in[77], in[78]) * 65536.0,
        (double)in[80] * 0.1,
        (double)in[81], (double)in[82]);
    snprintf(topic, sizeof(topic), "%s/metrics", topic_base);
    mqtt_publish_json(topic, buf);
    char errors[512];
    error_format_growatt(in[40], in[41], in[42], errors, sizeof(errors));
    snprintf(topic, sizeof(topic), "%s/errors", topic_base);
    return mqtt_publish_text(topic, errors, 1);
}

esp_err_t mqtt_client_publish_jk_bms(mqtt_client_t *client)
{
    /* Do not suppress all JK publishes when offline/stale: state topics
     * below are retained and always published, so Grafana sees the
     * transition to offline / OFF. Sensor topics are only published
     * when fresh (< 15 s); stale/offline publishes retain the last
     * sensor values (state topics override them). */
    if (!client || !g_state) return ESP_ERR_INVALID_ARG;
    static bool s_jk_first_publish_done = false;
    bool first_publish = !s_jk_first_publish_done;
    char jk_prefix[64];
    mqtt_snapshot_prefix(true, jk_prefix);
    const char *prefix = jk_prefix[0] ? jk_prefix : "jk-bms";
    char topic[128];

    jk_bms_state_t bms;
    app_state_take_lock();
    bms = g_state->jk_bms.bms;
    app_state_give_lock();

    uint64_t now_ms = app_now_ms();
    bool jk_fresh = bms.online && bms.last_update_ms && now_ms >= bms.last_update_ms &&
                    (now_ms - bms.last_update_ms) < 15000;

    /* status: "online"/"offline" (retained, as observed) */
    snprintf(topic, sizeof(topic), "%s/status", prefix);
    mqtt_publish_text(topic, jk_fresh ? "online" : "offline", 1);

    /* binary_sensor / switch states (retained) */
    const char *on = "ON";
    const char *off = "OFF";
    snprintf(topic, sizeof(topic), "%s/binary_sensor/jk-bms_charging/state", prefix);
    mqtt_publish_text(topic, jk_fresh && bms.charge_mosfet ? on : off, 1);
    snprintf(topic, sizeof(topic), "%s/binary_sensor/jk-bms_discharging/state", prefix);
    mqtt_publish_text(topic, jk_fresh && bms.discharge_mosfet ? on : off, 1);
    snprintf(topic, sizeof(topic), "%s/binary_sensor/jk-bms_balancing/state", prefix);
    mqtt_publish_text(topic, jk_fresh && bms.balancing_action ? on : off, 1);
    snprintf(topic, sizeof(topic), "%s/binary_sensor/jk-bms_online_status/state", prefix);
    mqtt_publish_text(topic, jk_fresh ? on : off, 1);
    snprintf(topic, sizeof(topic), "%s/binary_sensor/jk-bms_jk_fresh/state", prefix);
    mqtt_publish_text(topic, jk_fresh ? on : off, 1);
    snprintf(topic, sizeof(topic), "%s/binary_sensor/jk-bms_heating/state", prefix);
    mqtt_publish_text(topic, jk_fresh && bms.temp_sensors[0] > 0.0f ? on : off, 1);

    snprintf(topic, sizeof(topic), "%s/switch/jk-bms_charging/state", prefix);
    mqtt_publish_text(topic, jk_fresh && bms.charge_enabled ? on : off, 1);
    snprintf(topic, sizeof(topic), "%s/switch/jk-bms_discharging/state", prefix);
    mqtt_publish_text(topic, jk_fresh && bms.discharge_enabled ? on : off, 1);
    snprintf(topic, sizeof(topic), "%s/switch/jk-bms_balancer/state", prefix);
    mqtt_publish_text(topic, jk_fresh && bms.balancer_enabled ? on : off, 1);
    snprintf(topic, sizeof(topic), "%s/switch/jk-bms_emergency/state", prefix);
    mqtt_publish_text(topic, jk_fresh && bms.emergency_enabled ? on : off, 1);
    snprintf(topic, sizeof(topic), "%s/switch/jk-bms_heating/state", prefix);
    mqtt_publish_text(topic, off, 1);

    if (!jk_fresh) return s_last_publish_err;

    /* Trend-only estimate (retained sensor topics). Publish both
     * directions whenever JK is fresh, using the hour fields already
     * computed by jk_bms_trend_update() (provisional or strict).
     * -1.0 means that direction has no estimate. When fresh with no
     * provisional result, publish -1 / -1 so retained MQTT values
     * cannot leave a stale ETA on the display. trend_valid remains
     * the strict confidence flag and is not the MQTT gate.
     * Do not change the legacy jk_bms JSON topic. */
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_time_to_full/state", prefix);
    mqtt_publish_value(topic, mqtt_eta_hours_or_none(bms.time_to_full_h), 2, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_time_to_empty/state", prefix);
    mqtt_publish_value(topic, mqtt_eta_hours_or_none(bms.time_to_empty_h), 2, 1);

    /* sensors */
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_state_of_charge/state", prefix);
    mqtt_publish_value(topic, (float)bms.soc, 0, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_total_voltage/state", prefix);
    mqtt_publish_value(topic, bms.battery_voltage, 2, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_current/state", prefix);
    mqtt_publish_value(topic, bms.battery_current, 2, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_power/state", prefix);
    mqtt_publish_value(topic, bms.battery_power, 2, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_charging_power/state", prefix);
    mqtt_publish_value(topic, bms.charge_mosfet ? bms.battery_power : 0.0f, 2, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_discharging_power/state", prefix);
    mqtt_publish_value(topic, bms.discharge_mosfet ? bms.battery_power : 0.0f, 2, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_power_tube_temperature/state", prefix);
    mqtt_publish_value(topic, bms.mos_temp, 1, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_average_cell_voltage/state", prefix);
    mqtt_publish_value(topic, bms.avg_cell_voltage, 3, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_delta_cell_voltage/state", prefix);
    mqtt_publish_value(topic, bms.delta_cell_voltage, 3, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_min_cell_voltage/state", prefix);
    mqtt_publish_value(topic, jk_cell_voltage(&bms, bms.min_cell_num), 3, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_max_cell_voltage/state", prefix);
    mqtt_publish_value(topic, jk_cell_voltage(&bms, bms.max_cell_num), 3, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_min_voltage_cell/state", prefix);
    mqtt_publish_value(topic, (float)bms.min_cell_num, 0, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_max_voltage_cell/state", prefix);
    mqtt_publish_value(topic, (float)bms.max_cell_num, 0, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_capacity_remaining/state", prefix);
    mqtt_publish_value(topic, (float)(bms.remaining_capacity_mAh / 1000.0), 3, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_total_battery_capacity_setting/state", prefix);
    mqtt_publish_value(topic, bms.nominal_capacity_ah, 0, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_charging_cycles/state", prefix);
    mqtt_publish_value(topic, (float)bms.cycle_count, 0, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_total_charging_cycle_capacity/state", prefix);
    mqtt_publish_value(topic, (float)bms.nominal_capacity_mAh, 0, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_total_runtime/state", prefix);
    mqtt_publish_value(topic, (float)bms.total_runtime_s, 0, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_balancing_current/state", prefix);
    mqtt_publish_value(topic, (float)bms.balance_current_mA / 1000.0f, 2, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_errors_bitmask/state", prefix);
    mqtt_publish_value(topic, (float)bms.errors_bitmask, 0, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_emergency_time_countdown/state", prefix);
    mqtt_publish_value(topic, 0.0f, 0, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_heating_current/state", prefix);
    mqtt_publish_value(topic, 0.0f, 2, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_errors/state", prefix);
    char jk_errors[512];
    error_format_jk((uint32_t)bms.errors_bitmask, jk_errors, sizeof(jk_errors));
    mqtt_publish_text(topic, jk_errors, 1);

    /* per-cell voltages / resistances */
    if (first_publish) {
        /* Skip the first per-cell burst; state/sensor topics above
         * already went out. The next fresh poll publishes the full set. */
        s_jk_first_publish_done = true;
        return s_last_publish_err;
    }
    uint8_t cell_count = bms.cell_count > JK_BMS_MAX_CELLS ? JK_BMS_MAX_CELLS : bms.cell_count;
    for (int i = 1; i <= JK_BMS_MAX_CELLS; i++) {
        if (i > cell_count) break;
        snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_cell_voltage_%d/state", prefix, i);
        mqtt_publish_value(topic, bms.cell_voltages[i - 1], 3, 1);
        snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_cell_resistance_%d/state", prefix, i);
        mqtt_publish_value(topic, bms.cell_resistances[i - 1], 3, 1);
    }
    /* temperature sensors */
    for (int i = 1; i <= JK_BMS_MAX_TEMP_SENSORS; i++) {
        snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_temperature_sensor_%d/state", prefix, i);
        mqtt_publish_value(topic, bms.temp_sensors[i - 1], 1, 1);
    }

    /* number (settings) state — 6 decimals as observed */
    snprintf(topic, sizeof(topic), "%s/number/jk-bms_cell_count/state", prefix);
    mqtt_publish_value(topic, (float)bms.cell_count, 6, 1);
    snprintf(topic, sizeof(topic), "%s/number/jk-bms_total_battery_capacity/state", prefix);
    mqtt_publish_value(topic, bms.nominal_capacity_ah, 6, 1);
    snprintf(topic, sizeof(topic), "%s/number/jk-bms_max_charge_current/state", prefix);
    mqtt_publish_value(topic, bms.max_charge_current, 6, 1);
    snprintf(topic, sizeof(topic), "%s/number/jk-bms_max_discharge_current/state", prefix);
    mqtt_publish_value(topic, bms.max_discharge_current, 6, 1);
    snprintf(topic, sizeof(topic), "%s/number/jk-bms_cell_voltage_undervoltage_protection/state", prefix);
    mqtt_publish_value(topic, bms.cell_uvp, 6, 1);
    snprintf(topic, sizeof(topic), "%s/number/jk-bms_cell_voltage_overvoltage_protection/state", prefix);
    mqtt_publish_value(topic, bms.cell_ovp, 6, 1);

    /* Legacy single-JSON topic for the web UI / non-HA consumers */
    char buf[512];
    snprintf(buf, sizeof(buf),
        "{\"soc\":%u,\"voltage\":%.2f,\"current\":%.2f,\"power\":%.1f,\"mos_temp\":%.1f,"
        "\"errors\":0x%08lx,\"charge\":%s,\"discharge\":%s,\"cells\":%u}",
        bms.soc, bms.battery_voltage, bms.battery_current, bms.battery_power, bms.mos_temp,
        (unsigned long)bms.errors_bitmask,
        bms.charge_mosfet ? "true" : "false", bms.discharge_mosfet ? "true" : "false", bms.cell_count);
    char topic_base[64];
    mqtt_snapshot_prefix(false, topic_base);
    snprintf(topic, sizeof(topic), "%s/jk_bms", topic_base);
    return mqtt_publish_json(topic, buf);
}

esp_err_t mqtt_client_publish_holding(mqtt_client_t *client)
{
    if (!client) return ESP_ERR_INVALID_ARG;
    char topic_base[64];
    mqtt_snapshot_prefix(false, topic_base);
    char buf[1024];
    app_state_take_lock();
    snprintf(buf, sizeof(buf),
        "{\"holding_0\":%u,\"output_config\":%u,\"charge_config\":%u,\"max_charge_current\":%u,\"bulk_charge_volt\":%u,\"float_charge_volt\":%u,\"battery_type\":%u,\"com_address\":%u}",
        g_state->growatt.holding[0], g_state->growatt.holding[1], g_state->growatt.holding[2],
        g_state->growatt.holding[34], g_state->growatt.holding[35], g_state->growatt.holding[36],
        g_state->growatt.holding[39], g_state->growatt.holding[30]);
    app_state_give_lock();
    char topic[128];
    snprintf(topic, sizeof(topic), "%s/holding", topic_base);
    mqtt_publish_json(topic, buf);
    snprintf(topic, sizeof(topic), "%s/controls", topic_base);
    return mqtt_publish_json(topic, buf);
}

static bool mqtt_payload_has_pin(const char *payload, char *command, size_t command_size)
{
    if (!payload || !command || command_size == 0) return false;
    command[0] = '\0';
    if (!device_pin_is_set()) return false;
    const char *space = strchr(payload, ' ');
    if (!space) return false;
    size_t pin_len = (size_t)(space - payload);
    char pin[32];
    if (pin_len == 0 || pin_len >= sizeof(pin)) return false;
    memcpy(pin, payload, pin_len);
    pin[pin_len] = '\0';
    if (!device_pin_matches(pin)) return false;
    while (*space == ' ') space++;
    snprintf(command, command_size, "%s", space);
    return command[0] != '\0';
}

void mqtt_client_handle_command(const char *topic, const char *payload)
{
    if (!topic || !payload) return;
    /* Runs in the esp-mqtt worker: no mqtt_lock (see lock order above). */
    const char *growatt_prefix = s_session_growatt;
    const char *jk = s_session_jk;
    char expect[96];
    char command[64];
    ESP_LOGI(TAG, "MQTT command: %s", topic);
    if (!mqtt_payload_has_pin(payload, command, sizeof(command))) {
        ESP_LOGW(TAG, "MQTT command ignored, PIN required");
        return;
    }
    snprintf(expect, sizeof(expect), "%s/command/polling", growatt_prefix);
    if (strcmp(topic, expect) == 0) {
        if (strcmp(command, "start") == 0) polling_start();
        else if (strcmp(command, "stop") == 0) polling_stop();
        return;
    }
    snprintf(expect, sizeof(expect), "%s/command/poll", growatt_prefix);
    if (strcmp(topic, expect) == 0 && strcmp(command, "now") == 0) {
        polling_request_once();
        return;
    }
    snprintf(expect, sizeof(expect), "%s/command/toggle", growatt_prefix);
    if (strcmp(topic, expect) == 0) {
        if (!ENABLE_WRITE_TEST) {
            ESP_LOGW(TAG, "MQTT toggle ignored: ENABLE_WRITE_TEST=0");
            return;
        }
        if (strcmp(command, "on") == 0) {
            if (!inverter_write_holding_async(0, 0x0000)) {
                ESP_LOGW(TAG, "Toggle on ignored, inverter write busy");
            }
        } else if (strcmp(command, "off") == 0) {
            if (!inverter_write_holding_async(0, 0x0100)) {
                ESP_LOGW(TAG, "Toggle off ignored, inverter write busy");
            }
        }
        return;
    }
    snprintf(expect, sizeof(expect), "%s/command/reset", growatt_prefix);
    if (strcmp(topic, expect) == 0 && strcmp(command, "reset") == 0) {
        esp_restart();
        return;
    }
    snprintf(expect, sizeof(expect), "%s/command/output", growatt_prefix);
    if (strcmp(topic, expect) == 0) {
        if (!ENABLE_WRITE_TEST) {
            ESP_LOGW(TAG, "MQTT output ignored: ENABLE_WRITE_TEST=0");
            return;
        }
        int value = -1;
        if (strcmp(command, "sbu") == 0 || strcmp(command, "0") == 0) value = 0;
        else if (strcmp(command, "solar") == 0 || strcmp(command, "1") == 0) value = 1;
        else if (strcmp(command, "utility") == 0 || strcmp(command, "2") == 0) value = 2;
        else if (strcmp(command, "sub") == 0 || strcmp(command, "3") == 0) value = 3;
        if (value < 0) {
            ESP_LOGW(TAG, "Output priority command ignored");
            return;
        }
        if (!inverter_write_holding_async(1, (uint16_t)value)) {
            ESP_LOGW(TAG, "Output priority ignored, inverter write busy");
        }
        return;
    }
    snprintf(expect, sizeof(expect), "%s/command/charger", growatt_prefix);
    if (strcmp(topic, expect) == 0) {
        if (!ENABLE_WRITE_TEST) {
            ESP_LOGW(TAG, "MQTT charger ignored: ENABLE_WRITE_TEST=0");
            return;
        }
        int value = -1;
        if (strcmp(command, "solar") == 0 || strcmp(command, "0") == 0) value = 0;
        else if (strcmp(command, "solarutility") == 0 || strcmp(command, "1") == 0) value = 1;
        else if (strcmp(command, "onlysolar") == 0 || strcmp(command, "2") == 0) value = 2;
        if (value < 0) {
            ESP_LOGW(TAG, "Charger priority command ignored");
            return;
        }
        if (!inverter_write_holding_async(2, (uint16_t)value)) {
            ESP_LOGW(TAG, "Charger priority ignored, inverter write busy");
        }
        return;
    }

    uint8_t reg = 0;
    snprintf(expect, sizeof(expect), "%s/command/charging", jk);
    if (strcmp(topic, expect) == 0) reg = 0x1D;
    snprintf(expect, sizeof(expect), "%s/command/discharging", jk);
    if (strcmp(topic, expect) == 0) reg = 0x1E;
    snprintf(expect, sizeof(expect), "%s/command/emergency", jk);
    if (strcmp(topic, expect) == 0) reg = 0x6B;
    if (!reg) return;
    if (strcmp(command, "on") != 0 && strcmp(command, "off") != 0) {
        ESP_LOGW(TAG, "JK-BMS command ignored");
        return;
    }
    portENTER_CRITICAL(&s_jk_mux);
    s_jk_reg = reg;
    s_jk_value = strcmp(command, "on") == 0 ? 1 : 0;
    s_jk_pending = true;
    portEXIT_CRITICAL(&s_jk_mux);
}

void mqtt_client_service(void)
{
    if (mqtt_client_is_ota_paused()) return; /* No-op during OTA: no start/reconnect/publish. */
    /* Explicit reconnect / deferred initial start: consume the backoff
     * scheduled by a DISCONNECTED event or a failed start, or the
     * initial pending flag set on boot / on the Wi-Fi STA IP event,
     * but only when enabled, not paused (OTA / polling pause halts
     * UART via polling_pause()), not connected, and Wi-Fi ready.
     * If start() fails or Wi-Fi is not ready, it re-schedules / keeps
     * the pending flag for the next poll. Flags are checked under the
     * state spinlock, then released before calling start() so the
     * event handler can update them while the worker task runs. */
    int attempt = 0;
    bool should_start = false;
    /* v1.1.9: gate on g_state->mqtt_enabled as well as client->enabled,
     * so a re-init that reset client->enabled cannot permanently block
     * service after a deferred start. */
    bool gstate_enabled = mqtt_gstate_enabled();
    /* Snapshot client flags under mqtt_lock (same lock as publish/release)
     * before taking the state spinlock for pending/reconnect flags. */
    bool client_enabled = false;
    bool client_connected = false;
    bool client_has_host = false;
    char host[64] = {0};
    mqtt_init_mutex();
    mqtt_lock();
    mqtt_client_t *client = s_mqtt;
    if (s_mqtt) {
        client_enabled = s_mqtt->enabled;
        client_has_host = s_mqtt->host[0] != '\0';
        strncpy(host, s_mqtt->host, sizeof(host) - 1);
        host[sizeof(host) - 1] = '\0';
    }
    mqtt_unlock();
    bool started_stuck = false;
    mqtt_state_lock();
    client_connected = s_session_connected;
    uint64_t check_ms = app_now_ms();
    bool connecting = s_connect_started_ms && check_ms >= s_connect_started_ms &&
                      check_ms - s_connect_started_ms < MQTT_CONNECT_GRACE_MS;
    if (s_mqtt_started && !connecting && !client_connected && !polling_is_paused()
        && (client_enabled || gstate_enabled) && client_has_host) {
        /* Started flag stuck while disconnected (e.g. start succeeded but
         * DISCONNECTED never fired, or start failed after setting started).
         * Clear it so service can retry; schedule reconnect so the next
         * attempt waits for backoff rather than firing immediately. */
        s_mqtt_started = false;
        started_stuck = true;
    }
    mqtt_state_unlock();
    if (started_stuck) {
        mqtt_client_schedule_reconnect("stuck_started");
    }
    mqtt_state_lock();
    client_connected = s_session_connected;
    /* v1.1.11: do not restart while a worker is already connecting
     * (s_mqtt_started) — destroying/re-creating the client mid-connect
     * was the previous crash-loop path. Also respect backoff: a pending
     * flag set by a failed start must wait for s_next_retry_ms, not
     * retry every poll. Initial pending (attempt 0) is still immediate. */
    if ((client_enabled || gstate_enabled) && client_has_host && !client_connected
        && !polling_is_paused() && !s_mqtt_started && !connecting
        && (s_mqtt_start_pending
            || (s_reconnect_pending && s_next_retry_ms && app_now_ms() >= s_next_retry_ms))) {
        if (s_reconnect_attempts > 0 && s_next_retry_ms && app_now_ms() < s_next_retry_ms) {
            /* Backoff not yet expired: keep pending for the next poll. */
            s_mqtt_start_pending = true;
        } else {
            should_start = true;
            attempt = s_reconnect_attempts;
            s_reconnect_pending = false;
        }
    }
    bool diag_blocked = started_stuck || should_start || s_mqtt_start_pending || s_reconnect_pending;
    /* 1.3.0-rc8: unlock BEFORE any ESP_LOG/syslog/mqtt_client_mark_start_pending.
     * The lock at 1467 (above) was previously held through the diag logs and
     * the mark_start_pending() call below, causing nested
     * portENTER_CRITICAL + ESP_LOG -> lock_acquire_generic abort
     * (IllegalInstruction, rc6 28 panics in 90 s). */
    mqtt_state_unlock();
    uint64_t now_ms = app_now_ms();
    static uint64_t s_last_service_diag_ms = 0;
    static uint64_t s_last_paused_deferred_ms = 0;
    /* Snapshot under a fresh lock, unlock before logging. */
    bool paused_pending = false;
    int paused_attempts = 0;
    mqtt_state_lock();
    paused_pending = s_mqtt_start_pending || s_reconnect_pending;
    paused_attempts = s_reconnect_attempts;
    mqtt_state_unlock();
    if (paused_pending && polling_is_paused()
        && (s_last_paused_deferred_ms == 0 || now_ms - s_last_paused_deferred_ms >= 10000)) {
        s_last_paused_deferred_ms = now_ms;
        ESP_LOGW(TAG, "MQTT start deferred in service: polling paused (OTA) pending=%d attempts=%d",
                 (int)paused_pending, paused_attempts);
        syslog_client_warn("MQTT start deferred in service: polling paused (OTA) pending=%d attempts=%d",
                           (int)paused_pending, paused_attempts);
    }
    if (diag_blocked || (!client_connected && (client_enabled || gstate_enabled) && client_has_host)) {
        if (now_ms - s_last_service_diag_ms >= 10000) {
            s_last_service_diag_ms = now_ms;
            bool pending = false;
            int attempts = 0;
            uint64_t next_retry = 0;
            bool started = false;
            mqtt_state_lock();
            pending = s_mqtt_start_pending || s_reconnect_pending;
            attempts = s_reconnect_attempts;
            next_retry = s_next_retry_ms;
            started = s_mqtt_started;
            mqtt_state_unlock();
            ESP_LOGW(TAG, "MQTT service diag: enabled=%d connected=%d started=%d pending=%d attempts=%d next_retry=%llu paused=%d wifi_ready=%d host=%s",
                     (int)(client_enabled || gstate_enabled), (int)client_connected, (int)started, (int)pending,
                     attempts, (unsigned long long)next_retry, (int)polling_is_paused(),
                     (int)mqtt_client_wifi_ready(), host);
            syslog_client_warn("MQTT service diag: enabled=%d connected=%d started=%d pending=%d attempts=%d next_retry=%llu paused=%d wifi_ready=%d host=%s",
                               (int)(client_enabled || gstate_enabled), (int)client_connected, (int)started, (int)pending,
                               attempts, (unsigned long long)next_retry, (int)polling_is_paused(),
                               (int)mqtt_client_wifi_ready(), host);
        }
    }
    if (should_start && !mqtt_client_wifi_ready()) {
        /* Keep pending: service is called every poll (and every 100 ms
         * while paused), so it will retry as soon as the IP event fires.
         * Fall through to JK handling (independent of MQTT/Wi-Fi). */
        mqtt_client_mark_start_pending();
        ESP_LOGW(TAG, "MQTT start deferred in service: Wi-Fi not ready");
        should_start = false;
    }
    if (should_start) {
        mqtt_state_lock();
        s_mqtt_start_pending = false;
        mqtt_state_unlock();
        ESP_LOGI(TAG, "MQTT reconnect attempt %d", attempt);
        syslog_client_info("MQTT reconnect attempt %d", attempt);
        esp_err_t start_err = mqtt_client_start(client);
        ESP_LOGI(TAG, "MQTT start returned: %s (%d)", esp_err_to_name(start_err), (int)start_err);
        syslog_client_info("MQTT start returned: %s (%d)", esp_err_to_name(start_err), (int)start_err);
        if (start_err != ESP_OK && start_err != ESP_ERR_WIFI_NOT_CONNECT) {
            mqtt_client_schedule_reconnect("start_return");
        } else if (start_err == ESP_ERR_WIFI_NOT_CONNECT) {
            mqtt_client_mark_start_pending();
        }
    }
    uint8_t reg = 0;
    uint32_t value = 0;
    portENTER_CRITICAL(&s_jk_mux);
    if (s_jk_pending) {
        reg = s_jk_reg;
        value = s_jk_value;
        s_jk_pending = false;
    }
    portEXIT_CRITICAL(&s_jk_mux);
    if (!reg) return;
    if (!g_state || !g_state->jk_bms.connected || !g_state->jk_bms.bms.settings_valid) {
        ESP_LOGW(TAG, "JK-BMS command ignored, settings are not ready");
        return;
    }
    if (atoi(g_state->jk_bms.bms.sw_version) < 11) {
        ESP_LOGW(TAG, "JK-BMS command ignored, software 11 or newer is required");
        return;
    }
    if (jk_bms_ble_write_register(reg, value, 4) != ESP_OK) {
        ESP_LOGW(TAG, "JK-BMS write 0x%02x failed", reg);
        return;
    }
    vTaskDelay(pdMS_TO_TICKS(250));
    jk_bms_ble_request_settings();
}
