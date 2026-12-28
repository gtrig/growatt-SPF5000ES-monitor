/* MQTT client: connection, subscriptions, command publishing. */

#include "mqtt_mon.h"

#include "model.h"
#include "syslog_client.h"
#include "settings.h"
#include "wifi_app.h"

#include <stdio.h>
#include <inttypes.h>
#include <string.h>
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "mqtt_client.h"

static const char *TAG = "mqtt_mon";
static esp_mqtt_client_handle_t s_client;
static bool s_connected;
static bool s_started;
static bool s_paused;
static char s_error[80];
static char s_client_id[32];
static char s_topic[160];
/* 1.3.1-rc10: s_payload (6144 B) moved from .bss (internal) to PSRAM.
 * The MQTT DATA accumulation buffer is accessed only from the MQTT
 * worker task (on_mqtt/finish_message); allocating it once in
 * mqtt_mon_init() frees 6 KiB of internal heap that otherwise fragments
 * the free block before esp_mqtt_client_start(). */
static char *s_payload = NULL;
#define MQTT_MON_PAYLOAD_SIZE 6144
static int s_topic_len;
static int s_payload_len;
/* v1.1.10: backoff for repeated esp_mqtt_client_init()/start() failures.
 * The upstream MQTT worker task allocates a 6,144-byte internal stack
 * (xTaskCreate/xTaskCreatePinnedToCore, no MALLOC_CAP_SPIRAM) and failed
 * on fresh boots when free_internal was only ~499 bytes. Retry at the
 * 500 ms mqtt_mon_poll() cadence forever spammed the log; instead, a
 * failure backs off 5 s -> 10 s -> 30 s (capped) and poll() returns
 * early until the backoff expires. Successful start clears the backoff.
 * v1.2.10: MQTT_EVENT_DISCONNECTED reuses the same s_next_retry_ms
 * mechanism with a fixed 5 s disconnect backoff, so poll() does not
 * retry start_client() immediately while Wi-Fi is still reconnecting
 * (esp_wifi_connect() on disconnect is immediate by design). poll()
 * also defers start until Wi-Fi has been connected for WIFI_STABLE_MS
 * (3 s), tracked from the first poll that sees wifi_app_connected().
 * Logs now include heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)
 * (largest_free_internal) alongside free_internal/free_heap, so captures
 * show whether the largest contiguous internal block, not total free,
 * is the constraint for the 6,144-byte worker task. */
/* 1.3.1-rc8: disconnect backoff 5 s -> 30 s, matching the new
 * network.reconnect_timeout_ms (30 s). Poll() must let the upstream
 * auto-reconnect run for 30 s before releasing/recreating the client
 * (the previous 5 s restart killed auto-reconnect and produced the
 * ~25 s disconnect cycle). See on_mqtt() / mqtt_mon_poll(). */
#define MQTT_DISCONNECT_BACKOFF_MS 30000u
/* 1.3.1-rc8: true while the upstream client is auto-reconnecting after
 * a disconnect. Poll() must not destroy it on the 500 ms cadence; it
 * only restarts after the 30 s backoff expires. Cleared on CONNECTED
 * or on a successful start_client(). */
static bool s_auto_reconnect_pending;
#define WIFI_STABLE_MS 3000u
static uint64_t s_next_retry_ms;
static int s_start_failures;
static uint64_t s_wifi_connected_at_ms;
static bool s_wifi_connected_seen;
/* 1.3.1-rc6: upstream MQTT worker needs a contiguous 6,144-byte internal
 * block (MQTT_TASK_STACK). rc5 logs showed largest_free_internal=2816
 * (and 1024/704/576/272) while free_internal was ~3,200 — start attempts
 * failed ESP_FAIL and backed off 5/10 s, then succeeded only after some
 * transient allocation freed (e.g. health_check deletion) raised the
 * largest free block to 6144/7168. Defer start until largest_free_internal
 * >= 6144, retrying on the next 500 ms poll, instead of burning backoff. */
#define MQTT_WORKER_STACK_MIN 6144

static uint32_t s_publish_attempts = 0;
static uint32_t s_publish_success = 0;
static uint32_t s_publish_failed = 0;
static uint32_t s_publish_dropped_disconnected = 0;
static uint32_t s_disconnects = 0;
static uint32_t s_mqtt_errors = 0;
static uint64_t s_last_connect_ms = 0;
static uint64_t s_last_disconnect_ms = 0;
static uint64_t s_last_publish_fail_log_ms = 0;
#define MQTT_PUBLISH_FAIL_LOG_GAP_MS 5000u

static uint64_t now_ms_u64(void)
{
    return (uint64_t)(esp_timer_get_time() / 1000);
}

void mqtt_mon_get_stats(mqtt_mon_stats_t *out)
{
    if (!out) return;
    out->publish_attempts = s_publish_attempts;
    out->publish_success = s_publish_success;
    out->publish_failed = s_publish_failed;
    out->publish_dropped_disconnected = s_publish_dropped_disconnected;
    out->disconnects = s_disconnects;
    out->errors = s_mqtt_errors;
    out->last_connect_ms = s_last_connect_ms;
    out->last_disconnect_ms = s_last_disconnect_ms;
}

static void mqtt_mon_record_publish_success(void)
{
    s_publish_attempts++;
    s_publish_success++;
}

static void mqtt_mon_record_publish_failed(const char *topic, int id)
{
    s_publish_attempts++;
    s_publish_failed++;
    uint64_t now = now_ms_u64();
    if (now - s_last_publish_fail_log_ms >= MQTT_PUBLISH_FAIL_LOG_GAP_MS) {
        s_last_publish_fail_log_ms = now;
        ESP_LOGW(TAG, "MQTT publish failed topic=%s id=%d attempts=%lu success=%lu failed=%lu dropped=%lu",
                 topic ? topic : "(null)", id, (unsigned long)s_publish_attempts,
                 (unsigned long)s_publish_success, (unsigned long)s_publish_failed,
                 (unsigned long)s_publish_dropped_disconnected);
        syslog_client_warn("MQTT publish failed topic=%s id=%d attempts=%lu success=%lu failed=%lu dropped=%lu",
                           topic ? topic : "(null)", id, (unsigned long)s_publish_attempts,
                           (unsigned long)s_publish_success, (unsigned long)s_publish_failed,
                           (unsigned long)s_publish_dropped_disconnected);
    }
}

static void mqtt_mon_record_publish_dropped(const char *topic)
{
    s_publish_attempts++;
    s_publish_dropped_disconnected++;
    uint64_t now = now_ms_u64();
    if (now - s_last_publish_fail_log_ms >= MQTT_PUBLISH_FAIL_LOG_GAP_MS) {
        s_last_publish_fail_log_ms = now;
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

/* Largest contiguous free internal-DRAM block, in bytes. The upstream
 * MQTT worker needs a contiguous 6,144-byte block, so total free
 * (esp_get_free_internal_heap_size()) can look healthy while the
 * largest block is too small. heap_caps_get_largest_free_block()
 * reports exactly that constraint. */
static int largest_free_internal(void)
{
    return (int)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
}

/* Records a start failure and schedules the next retry with backoff
 * (5 s, 10 s, then 30 s cap). Logs the failure once per attempt. */
static void record_start_failure(const char *what, esp_err_t err)
{
    s_start_failures++;
    uint64_t delay_ms = s_start_failures == 1 ? 5000 : (s_start_failures == 2 ? 10000 : 30000);
    s_next_retry_ms = now_ms_u64() + delay_ms;
    ESP_LOGE(TAG, "%s failed (err=%s), backoff attempt=%d next_retry_in=%" PRIu64 " ms (free_internal=%d largest_free_internal=%d free_heap=%d)",
             what, esp_err_to_name(err), s_start_failures, delay_ms,
             (int)esp_get_free_internal_heap_size(), largest_free_internal(),
             (int)esp_get_free_heap_size());
    syslog_client_error("%s failed (err=%s), backoff attempt=%d", what, esp_err_to_name(err), s_start_failures);
    strncpy(s_error, "MQTT start failed (retrying)", sizeof(s_error) - 1);
}

/* Clears start-failure / disconnect backoff and Wi-Fi stability
 * tracking (called from init, successful start, pause, and apply).
 * Disconnect sets s_next_retry_ms without calling this; only a
 * successful start, pause, or apply clears a disconnect backoff. */
static void reset_start_backoff(void)
{
    s_start_failures = 0;
    s_next_retry_ms = 0;
    s_wifi_connected_at_ms = 0;
    s_wifi_connected_seen = false;
    s_auto_reconnect_pending = false;
}

/* Stops and destroys the MQTT client, clearing connection state. */
static void release_client(void)
{
    if (!s_client) return;
    esp_mqtt_client_stop(s_client);
    esp_mqtt_client_destroy(s_client);
    s_client = NULL;
    s_connected = false;
    s_started = false;
}

/* Subscribes the client to all enabled Growatt and JK topics. */
static void subscribe_all(esp_mqtt_client_handle_t client)
{
    display_settings_t *cfg = settings_get();
    int subscribed = 0;
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        if (!cfg->devices[i].enabled) continue;
        char topic[48];
        if (cfg->devices[i].growatt[0]) {
            snprintf(topic, sizeof(topic), "%s/#", cfg->devices[i].growatt);
            int id = esp_mqtt_client_subscribe(client, topic, 0);
            ESP_LOGI(TAG, "subscribed device %d growatt=%s topic=%s id=%d", i, cfg->devices[i].growatt, topic, id);
            if (id < 0) ESP_LOGW(TAG, "subscribe failed for %s (id=%d)", topic, id);
            else subscribed++;
        }
        if (cfg->devices[i].jk[0]) {
            snprintf(topic, sizeof(topic), "%s/#", cfg->devices[i].jk);
            int id = esp_mqtt_client_subscribe(client, topic, 0);
            ESP_LOGI(TAG, "subscribed device %d jk=%s topic=%s id=%d", i, cfg->devices[i].jk, topic, id);
            if (id < 0) ESP_LOGW(TAG, "subscribe failed for %s (id=%d)", topic, id);
            else subscribed++;
        }
    }
    ESP_LOGI(TAG, "subscribe_all: %d topics subscribed", subscribed);
    syslog_client_info("subscribe_all: %d topics subscribed", subscribed);
}

/* Enqueues a complete MQTT message (topic+payload) without parsing it. */
static void finish_message(void)
{
    if (s_topic_len <= 0 || !s_payload) return;
    s_topic[s_topic_len] = '\0';
    s_payload[s_payload_len] = '\0';
    /* Enqueue only — parse in the worker task so the callback never
     * holds the model lock or blocks the LVGL task. */
    model_enqueue_topic(s_topic, s_topic_len, s_payload, s_payload_len);
    s_topic_len = 0;
    s_payload_len = 0;
}

/* MQTT event handler: accumulates fragmented DATA, handles CONNECT/DISCONNECT/ERROR. */
static void on_mqtt(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    esp_mqtt_event_handle_t event = data;
    switch ((esp_mqtt_event_id_t)id) {
        case MQTT_EVENT_BEFORE_CONNECT:
            ESP_LOGI(TAG, "MQTT before_connect (protocol_ver=%d)", (int)event->protocol_ver);
            /* Broker detail is logged in start_client(); this confirms the
             * client is about to attempt a connection. */
            break;
        case MQTT_EVENT_CONNECTED:
            s_connected = true;
            s_auto_reconnect_pending = false;
            s_last_connect_ms = now_ms_u64();
            s_error[0] = '\0';
            ESP_LOGI(TAG, "MQTT connected event=%d (session_present=%d client_id=%s)",
                     (int)id, event->session_present, s_client_id[0] ? s_client_id : "(none)");
            syslog_client_info("MQTT connected (session_present=%d)", (int)event->session_present);
            subscribe_all(event->client);
            break;
        case MQTT_EVENT_DISCONNECTED:
            /* Clear s_started so mqtt_mon_poll() retries start_client() even
             * if the upstream auto-reconnect does not recover. Previously
             * s_started stayed true after a successful start, so poll() never
             * restarted the client and both devices stayed offline after a
             * single broker drop. v1.2.10: also set s_next_retry_ms to
             * now + MQTT_DISCONNECT_BACKOFF_MS (5 s) so poll() does not
             * retry immediately on the next 500 ms cycle while Wi-Fi is
             * still reconnecting (esp_wifi_connect() is immediate on
             * disconnect). Do not increment s_start_failures (that is for
             * init/start failures) and do not call reset_start_backoff();
             * poll() respects s_next_retry_ms the same way it does for
             * start failures, and a successful start clears it. */
            /* 1.3.1-rc8: do not destroy the client on disconnect. The
             * upstream auto-reconnect (30 s) runs while
             * s_auto_reconnect_pending is set; poll() only restarts
             * after the 30 s backoff. Keep s_started=false so a
             * backoff-expired start_client() can restart it. */
            s_connected = false;
            s_started = false;
            s_auto_reconnect_pending = true;
            s_next_retry_ms = now_ms_u64() + MQTT_DISCONNECT_BACKOFF_MS;
            s_disconnects++;
            s_last_disconnect_ms = now_ms_u64();
            ESP_LOGW(TAG, "MQTT disconnected event=%d disconnects=%lu last_disconnect_ms=%llu (will retry start in %" PRIu64 " ms)",
                      (int)id, (unsigned long)s_disconnects, (unsigned long long)s_last_disconnect_ms,
                      (uint64_t)MQTT_DISCONNECT_BACKOFF_MS);
            syslog_client_warn("MQTT disconnected (will retry start)");
            strncpy(s_error, "MQTT disconnected", sizeof(s_error) - 1);
            break;
        case MQTT_EVENT_ERROR: {
            if (event->error_handle) {
                ESP_LOGE(TAG, "MQTT error: error_type=%d connect_return_code=%d esp_tls_last_esp_err=%d (%s) tls_stack_err=%d sock_errno=%d",
                          (int)event->error_handle->error_type,
                          (int)event->error_handle->connect_return_code,
                          (int)event->error_handle->esp_tls_last_esp_err,
                          esp_err_to_name(event->error_handle->esp_tls_last_esp_err),
                          event->error_handle->esp_tls_stack_err,
                          event->error_handle->esp_transport_sock_errno);
                syslog_client_error("MQTT error: error_type=%d connect_return_code=%d esp_tls_last_esp_err=%d (%s) tls_stack_err=%d sock_errno=%d",
                                     (int)event->error_handle->error_type,
                                     (int)event->error_handle->connect_return_code,
                                     (int)event->error_handle->esp_tls_last_esp_err,
                                     esp_err_to_name(event->error_handle->esp_tls_last_esp_err),
                                     event->error_handle->esp_tls_stack_err,
                                     event->error_handle->esp_transport_sock_errno);
            } else {
                ESP_LOGE(TAG, "MQTT error: no error_handle (event_id=%d) errors=%lu", (int)id, (unsigned long)s_mqtt_errors);
            }
            s_mqtt_errors++;
            strncpy(s_error, "MQTT connection error", sizeof(s_error) - 1);
            break;
        }
        case MQTT_EVENT_DATA: {
            if (!s_payload) break;
            if (event->current_data_offset == 0) {
                s_topic_len = event->topic_len;
                if (s_topic_len >= (int)sizeof(s_topic)) s_topic_len = sizeof(s_topic) - 1;
                memcpy(s_topic, event->topic, s_topic_len);
                s_payload_len = 0;
            }
            int copy = event->data_len;
            if (s_payload_len + copy >= MQTT_MON_PAYLOAD_SIZE) {
                copy = MQTT_MON_PAYLOAD_SIZE - 1 - s_payload_len;
            }
            if (copy > 0) {
                memcpy(s_payload + s_payload_len, event->data, copy);
                s_payload_len += copy;
            }
            if (event->current_data_offset + event->data_len >= event->total_data_len) {
                finish_message();
            }
            break;
        }
        default:
            break;
    }
}

/* Creates and starts the MQTT client from settings (Wi-Fi/host required). */
static void start_client(void)
{
    display_settings_t *cfg = settings_get();
    if (!cfg->mqtt_host[0]) {
        ESP_LOGW(TAG, "start_client: no broker host configured");
        return;
    }
    if (!wifi_app_connected()) {
        ESP_LOGW(TAG, "start_client: Wi-Fi not connected yet");
        return;
    }
    release_client();
    esp_mqtt_client_config_t config = {0};
    config.broker.address.hostname = cfg->mqtt_host;
    config.broker.address.port = cfg->mqtt_port > 0 ? cfg->mqtt_port : 1883;
    config.broker.address.transport = cfg->mqtt_tls ? MQTT_TRANSPORT_OVER_SSL : MQTT_TRANSPORT_OVER_TCP;
    if (cfg->mqtt_tls) config.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
    if (cfg->mqtt_user[0]) config.credentials.username = cfg->mqtt_user;
    if (cfg->mqtt_pass[0]) config.credentials.authentication.password = cfg->mqtt_pass;
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(s_client_id, sizeof(s_client_id), "lcdmon-%02x%02x%02x%02x%02x%02x",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    config.credentials.client_id = s_client_id;
    config.session.protocol_ver = MQTT_PROTOCOL_V_3_1_1;
    /* 1.3.1-rc6: explicit worker task priority (4, below net_task 5 /
     * httpd 8) and network timeout. 1.3.1-rc8: raise network.timeout_ms
     * 15 s -> 30 s and reconnect_timeout_ms 10 s -> 30 s so a slow/marginal
     * Wi-Fi TLS handshake does not abort with esp_tls_last_esp_err=32774
     * (ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT) after ~15 s, and the upstream
     * auto-reconnect (which was previously killed by poll() restarting
     * the client after a 5 s backoff) is given 30 s to recover instead
     * of producing the ~25 s disconnect cycle (15 s timeout + 10 s
     * reconnect). Session keepalive 120 s -> 30 s (client pings at half
     * the interval, i.e. every 15 s) so the broker does not idle-disconnect
     * the client on a marginal link — metrics_fresh went stale after ~60 s.
     * message_retransmit_timeout 1000 -> 5000 ms reduces resend churn.
     * Stack size is the upstream 6,144-byte default, guarded by the poll
     * heap defer. */
    config.task.priority = 4;
    config.task.stack_size = MQTT_WORKER_STACK_MIN;
    config.network.timeout_ms = 30000;
    config.network.reconnect_timeout_ms = 30000;
    config.session.keepalive = 30;
    config.session.disable_keepalive = false;
    config.session.message_retransmit_timeout = 5000;
    /* 1.3.1-rc9: buffer.size 8192 -> 1024 (upstream default, MQTT_BUFFER_SIZE_BYTE).
     * The 8192-byte in_buffer is allocated by plain malloc() in upstream
     * esp_mqtt_set_config() (mqtt_client.c:435). With SPIRAM_MALLOC_ALWAYSINTERNAL
     * (16384) that allocation comes from internal DRAM and is held for the
     * lifetime of the client. rc8 showed free_internal collapsing
     * 3535 -> 83-139 (largest_free_internal 48-112) within 44-91 s, i.e. after
     * MQTT connect, so the 8192 in_buffer plus the 6144 worker stack plus
     * TLS/lwIP buffers left no contiguous internal block for Wi-Fi TX
     * allocations -> `wifi:m f null`, ENOSPC, ping/HTTP dead, and the
     * ~49 s MQTT disconnect cycle (keepalive ping at 15 s, abort after
     * 30 s without PINGRESP). 1024 is safe: upstream mqtt_message_receive()
     * handles PUBLISH messages larger than the buffer by reading the header
     * only and continuing, and outbound publish is <80 bytes. The display's
     * own 6144-byte s_payload accumulation is unaffected. */
    config.buffer.size = 1024;
    config.buffer.out_size = 512;
    ESP_LOGI(TAG, "MQTT starting client_id=%s broker=%s:%d tls=%d user=%s free_internal=%d largest_free_internal=%d free_heap=%d",
             s_client_id, cfg->mqtt_host,
             cfg->mqtt_port > 0 ? cfg->mqtt_port : 1883,
             cfg->mqtt_tls, cfg->mqtt_user[0] ? cfg->mqtt_user : "(none)",
             (int)esp_get_free_internal_heap_size(), largest_free_internal(),
             (int)esp_get_free_heap_size());
    s_client = esp_mqtt_client_init(&config);
    if (!s_client) {
        record_start_failure("esp_mqtt_client_init", ESP_FAIL);
        return;
    }
    esp_err_t reg_err = esp_mqtt_client_register_event(s_client, MQTT_EVENT_ANY, on_mqtt, NULL);
    if (reg_err != ESP_OK) {
        ESP_LOGE(TAG, "esp_mqtt_client_register_event failed: %d (%s)", (int)reg_err, esp_err_to_name(reg_err));
    }
    ESP_LOGI(TAG, "MQTT start: free_internal=%d largest_free_internal=%d free_heap=%d before esp_mqtt_client_start()",
             (int)esp_get_free_internal_heap_size(), largest_free_internal(),
             (int)esp_get_free_heap_size());
    esp_err_t start_err = esp_mqtt_client_start(s_client);
    if (start_err != ESP_OK) {
        /* The upstream task creation is the failure diagnosed in v1.1.10;
         * record the heap state at failure and back off instead of
         * retrying every 500 ms. */
        release_client();
        record_start_failure("esp_mqtt_client_start", start_err);
        return;
    }
    reset_start_backoff();
    s_started = true;
    s_auto_reconnect_pending = false;
    strncpy(s_error, "Connecting to broker", sizeof(s_error) - 1);
}

/* Initialises MQTT monitor state. */
void mqtt_mon_init(void)
{
    if (!s_payload) {
        s_payload = heap_caps_malloc(MQTT_MON_PAYLOAD_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_payload) {
            ESP_LOGE(TAG, "mqtt_mon_init: PSRAM payload allocation failed");
            syslog_client_error("mqtt_mon_init: PSRAM payload allocation failed");
        }
    }
    s_error[0] = '\0';
    reset_start_backoff();
}

/* Pauses MQTT polling and releases the client (used before OTA flash writes).
 * mqtt_mon_poll() becomes a no-op until mqtt_mon_resume_polling(), and
 * release_client() stops + destroys the esp_mqtt_client task, so no MQTT
 * activity (connect / publish / callback) can occur while the httpd task
 * is writing flash or while ota_finalize_begin() freezes the cache. */
void mqtt_mon_pause_polling(void)
{
    s_paused = true;
    s_started = false;
    s_connected = false;
    reset_start_backoff();
    ESP_LOGI(TAG, "MQTT polling paused (client released)");
    syslog_client_info("MQTT polling paused (client released)");
    release_client();
}

/* Resumes MQTT polling after an aborted OTA upload. The pause already
 * cleared backoff and Wi-Fi stability tracking, so this only clears
 * the paused flag. */
void mqtt_mon_resume_polling(void)
{
    s_paused = false;
}

bool mqtt_mon_is_paused(void)
{
    return s_paused;
}

/* Releases the client and resets all devices (called on settings save). */
void mqtt_mon_apply(void)
{
    reset_start_backoff();
    release_client();
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        model_lock();
        model_reset_device(i);
        model_unlock();
    }
}

/* Starts the MQTT client if not already started, when Wi-Fi/host are configured.
 * Tracks Wi-Fi stability: the first poll that sees wifi_app_connected()
 * records s_wifi_connected_at_ms, and start_client() is deferred until
 * WIFI_STABLE_MS (3 s) has elapsed since then. A Wi-Fi drop resets the
 * tracking, so a reconnect restarts the stability window. */
void mqtt_mon_poll(void)
{
    if (s_paused) return;
    display_settings_t *cfg = settings_get();
    uint64_t now = now_ms_u64();
    bool wifi_connected = wifi_app_connected();
    if (wifi_connected && !s_wifi_connected_seen) {
        s_wifi_connected_at_ms = now;
        s_wifi_connected_seen = true;
    } else if (!wifi_connected) {
        s_wifi_connected_seen = false;
        s_wifi_connected_at_ms = 0;
    }
    if (!wifi_connected || !cfg->mqtt_host[0]) {
        if (s_started) release_client();
        if (!cfg->mqtt_host[0]) {
            ESP_LOGW(TAG, "mqtt_mon_poll: broker not set");
            strncpy(s_error, "Broker not set", sizeof(s_error) - 1);
        } else if (!wifi_connected) {
            ESP_LOGW(TAG, "mqtt_mon_poll: waiting for Wi-Fi");
            strncpy(s_error, "Waiting for Wi-Fi", sizeof(s_error) - 1);
        }
        return;
    }
    if (!s_started) {
        /* 1.3.1-rc8: while auto-reconnect is pending, do not destroy the
         * client on the 500 ms cadence. Wait for the 30 s backoff
         * (s_next_retry_ms) to let upstream reconnect; only then restart.
         * The previous 5 s restart killed auto-reconnect and caused the
         * ~25 s disconnect cycle. Skip 500 ms retries while a start failure or a disconnect is
         * backing off. The next attempt is logged once, in start_client(),
         * when the backoff expires; polling during the backoff is a no-op.
         * Likewise defer until Wi-Fi has been stable for WIFI_STABLE_MS. */
        if (s_next_retry_ms && now < s_next_retry_ms) {
            return;
        }
        if (now - s_wifi_connected_at_ms < WIFI_STABLE_MS) {
            strncpy(s_error, "Waiting for Wi-Fi to stabilise", sizeof(s_error) - 1);
            return;
        }
        /* 1.3.1-rc6: defer while the largest contiguous internal block is
         * too small for the upstream worker stack. Poll again in 500 ms;
         * do not consume the 5/10/30 s start-failure backoff. */
        if (largest_free_internal() < MQTT_WORKER_STACK_MIN) {
            strncpy(s_error, "Waiting for internal heap", sizeof(s_error) - 1);
            return;
        }
        start_client();
    }
}

/* Returns whether the MQTT client is currently connected. */
bool mqtt_mon_connected(void)
{
    return s_connected;
}

/* Returns the last MQTT error/status string. */
const char *mqtt_mon_error(void)
{
    return s_error;
}

/* Publishes a command to a device's MQTT topic and records last_cmd. */
static bool mqtt_mon_publish_cmd(int device_index, const char *prefix, const char *leaf, const char *command)
{
    display_settings_t *cfg = settings_get();
    if (device_index < 0 || device_index >= DISPLAY_MAX_DEVICES) return false;
    display_device_cfg_t *dev = &cfg->devices[device_index];
    if (!s_client || !s_connected) {
        char topic[72];
        if (prefix && prefix[0] && leaf) snprintf(topic, sizeof(topic), "%s/command/%s", prefix, leaf);
        else snprintf(topic, sizeof(topic), "(no-topic)");
        mqtt_mon_record_publish_dropped(topic);
        return false;
    }
    if (device_index < 0 || device_index >= DISPLAY_MAX_DEVICES || !prefix || !prefix[0] ||
        !dev->pin[0] || !leaf || !command) {
        return false;
    }
    char topic[72];
    char payload[80];
    snprintf(topic, sizeof(topic), "%s/command/%s", prefix, leaf);
    snprintf(payload, sizeof(payload), "%s %s", dev->pin, command);
    int id = esp_mqtt_client_publish(s_client, topic, payload, 0, 1, 0);
    if (id < 0) {
        mqtt_mon_record_publish_failed(topic, id);
        return false;
    }
    mqtt_mon_record_publish_success();
    model_lock();
    device_live_t *live = model_device(device_index);
    if (live) {
        snprintf(live->last_cmd, sizeof(live->last_cmd), "%s %s", leaf, command);
    }
    model_unlock();
    return true;
}

/* Sends a Growatt command via mqtt_mon_publish_cmd. */
bool mqtt_mon_send(int device_index, const char *leaf, const char *command)
{
    display_settings_t *cfg = settings_get();
    if (device_index < 0 || device_index >= DISPLAY_MAX_DEVICES) return false;
    return mqtt_mon_publish_cmd(device_index, cfg->devices[device_index].growatt, leaf, command);
}

/* Sends a JK-BMS command via mqtt_mon_publish_cmd. */
bool mqtt_mon_send_jk(int device_index, const char *leaf, const char *command)
{
    display_settings_t *cfg = settings_get();
    if (device_index < 0 || device_index >= DISPLAY_MAX_DEVICES) return false;
    return mqtt_mon_publish_cmd(device_index, cfg->devices[device_index].jk, leaf, command);
}
