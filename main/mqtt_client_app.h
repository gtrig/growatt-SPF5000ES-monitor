#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <mqtt_client.h>

typedef struct {
    esp_mqtt_client_handle_t handle;
    bool enabled;
    bool connected;
    char host[64];
    char user[32];
    char password[64];
    char topic_base[64];       /* Growatt topic prefix, e.g. "growatt" */
    char jk_topic_base[64];    /* JK-BMS topic prefix, e.g. "jk-bms" */
    int port;
    bool use_tls;
} mqtt_client_t;

void mqtt_client_init(mqtt_client_t *client);
/* True when prefix is the bare default ("growatt" or "jk-bms") with no
 * device-specific suffix, so two devices can publish to the same topic. */
bool mqtt_prefix_is_bare_default(const char *prefix);
/* True when growatt and jk prefixes are equal (a within-device collision). */
bool mqtt_prefixes_collide(const char *growatt, const char *jk);
/* Validates effective topic prefixes. Returns false only on collision;
 * bare defaults are warnings, not rejected (see mqtt_log_topic_prefix_warning),
 * so existing .231/.232 deployments are not broken silently. */
bool mqtt_validate_topic_prefixes(const char *growatt, const char *jk, char *err, size_t err_len);
/* Suggests a device-unique prefix: "<base>-<device_id>" when device_id is
 * set and alphanumeric, else "<base>-<STA MAC hex>" (e.g. growatt-aabbccddeeff). */
void mqtt_suggest_unique_prefix(const char *base, const char *device_id, char *out, size_t out_size);
/* Warns (ESP_LOGW) when either prefix is a bare default; logs both defaults
 * together when growatt and jk-bms are both bare. Never rejects. */
void mqtt_log_topic_prefix_warning(const char *growatt, const char *jk);
/* True when password is the insecure default "test1234". */
bool mqtt_password_is_default(const char *password);
esp_err_t mqtt_client_start(mqtt_client_t *client);
esp_err_t mqtt_client_stop(mqtt_client_t *client);
/* True when the client has a live handle and is connected. */
bool mqtt_client_is_connected(void);
/* True when MQTT may start: STA is connected (IP event) or the device
 * is in AP mode (no STA config / STA fallback). False while a STA
 * join is still pending. */
bool mqtt_client_wifi_ready(void);
/* Mark MQTT start as pending so mqtt_client_service() starts it once
 * Wi-Fi is ready. Used on boot and when the Wi-Fi STA IP event fires. */
void mqtt_client_mark_start_pending(void);
/* Notify that Wi-Fi STA is connected / ready: schedule a prompt MQTT
 * start via mqtt_client_service() instead of starting directly from
 * the Wi-Fi event handler. */
void mqtt_client_notify_wifi_ready(void);
void mqtt_client_publish_status(mqtt_client_t *client);
void mqtt_client_publish_jk_bms(mqtt_client_t *client);
void mqtt_client_publish_holding(mqtt_client_t *client);
void mqtt_client_handle_command(const char *topic, const char *payload);
void mqtt_client_service(void);
