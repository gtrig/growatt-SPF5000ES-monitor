#include "mqtt_client_app.h"
#include "config.h"
#include "state.h"
#include "jk_bms_ble.h"
#include "error_log.h"
#include "esp_log.h"
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_mac.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
 * running. */
static uint64_t s_next_retry_ms;
static int s_reconnect_attempts;
static bool s_reconnect_pending;

static void mqtt_client_clear_reconnect(void)
{
    s_reconnect_attempts = 0;
    s_next_retry_ms = 0;
    s_reconnect_pending = false;
}

static void mqtt_client_schedule_reconnect(const char *reason)
{
    if (!s_mqtt || !s_mqtt->enabled || !s_mqtt->host[0]) return;
    if (s_reconnect_pending && s_next_retry_ms && app_now_ms() < s_next_retry_ms) return;
    s_reconnect_attempts++;
    uint64_t delay_ms = s_reconnect_attempts == 1 ? 5000 : (s_reconnect_attempts == 2 ? 10000 : 30000);
    s_next_retry_ms = app_now_ms() + delay_ms;
    s_reconnect_pending = true;
    ESP_LOGW(TAG, "MQTT reconnect scheduled attempt=%d in %llu ms (reason=%s)",
             s_reconnect_attempts, (unsigned long long)delay_ms, reason ? reason : "unknown");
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
    switch ((esp_mqtt_event_id_t)event_id) {
        case MQTT_EVENT_CONNECTED:
            ESP_LOGI(TAG, "MQTT connected");
            if (s_mqtt) s_mqtt->connected = true;
            mqtt_client_clear_reconnect();
            if (client && s_mqtt) {
                char topic[128];
                snprintf(topic, sizeof(topic), "%s/command/polling", s_mqtt->topic_base);
                esp_mqtt_client_subscribe_single(client, topic, 1);
                snprintf(topic, sizeof(topic), "%s/command/poll", s_mqtt->topic_base);
                esp_mqtt_client_subscribe_single(client, topic, 1);
                snprintf(topic, sizeof(topic), "%s/command/toggle", s_mqtt->topic_base);
                esp_mqtt_client_subscribe_single(client, topic, 1);
                snprintf(topic, sizeof(topic), "%s/command/reset", s_mqtt->topic_base);
                esp_mqtt_client_subscribe_single(client, topic, 1);
                snprintf(topic, sizeof(topic), "%s/command/output", s_mqtt->topic_base);
                esp_mqtt_client_subscribe_single(client, topic, 1);
                const char *jk = s_mqtt->jk_topic_base[0] ? s_mqtt->jk_topic_base : "jk-bms";
                snprintf(topic, sizeof(topic), "%s/command/charging", jk);
                esp_mqtt_client_subscribe_single(client, topic, 1);
                snprintf(topic, sizeof(topic), "%s/command/discharging", jk);
                esp_mqtt_client_subscribe_single(client, topic, 1);
                snprintf(topic, sizeof(topic), "%s/command/emergency", jk);
                esp_mqtt_client_subscribe_single(client, topic, 1);
            }
            break;
        case MQTT_EVENT_DISCONNECTED:
            ESP_LOGW(TAG, "MQTT disconnected");
            if (s_mqtt) s_mqtt->connected = false;
            /* Do not depend solely on upstream auto-reconnect: schedule an
             * explicit restart with 5 s -> 10 s -> 30 s backoff. The
             * actual restart is done by mqtt_client_service(). */
            mqtt_client_schedule_reconnect("disconnected");
            break;
        case MQTT_EVENT_ERROR:
            ESP_LOGW(TAG, "MQTT error");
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

static void mqtt_client_release(mqtt_client_t *client)
{
    if (!client || !client->handle) return;
    esp_mqtt_client_stop(client->handle);
    esp_mqtt_client_disconnect(client->handle);
    esp_mqtt_client_destroy(client->handle);
    client->handle = NULL;
    client->connected = false;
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
    /* Connect/save used to memset the live handle away, leaving the old
     * client running. A second client with the same ID then fought it. */
    mqtt_client_release(client);
    int saved_port = client->port;
    bool saved_tls = client->use_tls;
    memset(client, 0, sizeof(*client));
    if (g_state) {
        app_state_take_lock();
        strncpy(client->host, g_state->mqtt_host, sizeof(client->host) - 1);
        strncpy(client->user, g_state->mqtt_user, sizeof(client->user) - 1);
        strncpy(client->password, g_state->mqtt_password, sizeof(client->password) - 1);
        strncpy(client->topic_base, g_state->mqtt_topic, sizeof(client->topic_base) - 1);
        strncpy(client->jk_topic_base, g_state->jk_bms_topic, sizeof(client->jk_topic_base) - 1);
        app_state_give_lock();
    }
    if (!client->jk_topic_base[0]) strncpy(client->jk_topic_base, "jk-bms", sizeof(client->jk_topic_base) - 1);
    if (!client->topic_base[0]) strncpy(client->topic_base, "growatt", sizeof(client->topic_base) - 1);
    /* Bare defaults are warned, not auto-renamed: changing the published
     * topics on boot would break existing subscribers/Grafana silently. */
    mqtt_log_topic_prefix_warning(client->topic_base, client->jk_topic_base);
    if (mqtt_password_is_default(client->password))
        ESP_LOGW(TAG, "MQTT password is the insecure default (test1234); change it on first setup");
    client->port = saved_port > 0 ? saved_port : 1883;
    client->use_tls = saved_tls;
    client->enabled = false;
    client->connected = false;
    s_mqtt = client;
    mqtt_client_clear_reconnect();
}

esp_err_t mqtt_client_start(mqtt_client_t *client)
{
    if (!client || !client->host[0]) return ESP_ERR_INVALID_ARG;
    /* Mark intent before attempting: a failed start must be retryable
     * via mqtt_client_service() backoff instead of leaving a dead
     * (handle==NULL) client that no DISCONNECTED event will ever reach. */
    client->enabled = true;
    client->connected = false;
    mqtt_client_release(client);
    esp_mqtt_client_config_t config = {0};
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
    config.session.protocol_ver = MQTT_PROTOCOL_V_3_1_1;
    client->handle = esp_mqtt_client_init(&config);
    if (!client->handle) {
        ESP_LOGE(TAG, "Failed to init MQTT client");
        mqtt_client_schedule_reconnect("init");
        return ESP_FAIL;
    }
    esp_mqtt_client_register_event(client->handle, MQTT_EVENT_ANY, mqtt_event_handler, client);
    esp_err_t err = esp_mqtt_client_start(client->handle);
    if (err != ESP_OK) {
        mqtt_client_release(client);
        mqtt_client_schedule_reconnect("start");
        return err;
    }
    if (err == ESP_OK) {
        mqtt_client_clear_reconnect();
        client->enabled = true;
        if (g_state) {
            app_state_take_lock();
            g_state->mqtt_enabled = true;
            app_state_give_lock();
        }
        settings_save_mqtt();
        app_state_log("MQTT started: %s:%d", client->host, client->port);
    }
    return err;
}

esp_err_t mqtt_client_stop(mqtt_client_t *client)
{
    if (!client) return ESP_OK;
    mqtt_client_release(client);
    mqtt_client_clear_reconnect();
    client->enabled = false;
    client->connected = false;
    if (g_state) {
        app_state_take_lock();
        g_state->mqtt_enabled = false;
        app_state_give_lock();
    }
    settings_save_mqtt();
    return ESP_OK;
}

static void mqtt_publish_json_retain(const char *topic, const char *json, int retain);
static void mqtt_publish_json(const char *topic, const char *json)
{
    mqtt_publish_json_retain(topic, json, 0);
}

static void mqtt_publish_json_retain(const char *topic, const char *json, int retain)
{
    if (!s_mqtt || !s_mqtt->handle || !s_mqtt->connected) return;
    esp_mqtt_client_publish(s_mqtt->handle, topic, json, strlen(json), 1, retain);
}

static void mqtt_publish_text(const char *topic, const char *text, int retain)
{
    if (!s_mqtt || !s_mqtt->handle || !s_mqtt->connected) return;
    esp_mqtt_client_publish(s_mqtt->handle, topic, text, strlen(text), 1, retain);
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

static void mqtt_publish_value(const char *topic, float value, int decimals, int retain)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "%.*f", decimals, (double)value);
    mqtt_publish_text(topic, buf, retain);
}

/* Build the growatt/metrics payload as the previous dongle published it
 * (keys and values observed on 192.168.8.200:1883). See docs/mqtt.md. */
void mqtt_client_publish_status(mqtt_client_t *client)
{
    if (!client) return;
    char topic[128];
    snprintf(topic, sizeof(topic), "%s/status", client->topic_base);
    /* Legacy plain-text status, as observed: "Trying to read MODBUS" /
     * "Success reading modbus". */
    if (g_state && g_state->growatt.input_valid && g_state->growatt.modbus_online) {
        mqtt_publish_text(topic, "Success reading modbus", 0);
    } else {
        mqtt_publish_text(topic, "Trying to read MODBUS", 0);
    }

    if (!g_state || !g_state->growatt.input_valid) return;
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
    snprintf(topic, sizeof(topic), "%s/metrics", client->topic_base);
    mqtt_publish_json(topic, buf);
    char errors[512];
    error_format_growatt(in[40], in[41], in[42], errors, sizeof(errors));
    snprintf(topic, sizeof(topic), "%s/errors", client->topic_base);
    mqtt_publish_text(topic, errors, 1);
}

void mqtt_client_publish_jk_bms(mqtt_client_t *client)
{
    /* Do not suppress all JK publishes when offline/stale: state topics
     * below are retained and always published, so Grafana sees the
     * transition to offline / OFF. Sensor topics are only published
     * when fresh (< 15 s); stale/offline publishes retain the last
     * sensor values (state topics override them). */
    if (!client || !g_state) return;
    const char *prefix = client->jk_topic_base[0] ? client->jk_topic_base : "jk-bms";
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

    if (!jk_fresh) return;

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
    snprintf(topic, sizeof(topic), "%s/jk_bms", client->topic_base);
    mqtt_publish_json(topic, buf);
}

void mqtt_client_publish_holding(mqtt_client_t *client)
{
    if (!client) return;
    char buf[1024];
    app_state_take_lock();
    snprintf(buf, sizeof(buf),
        "{\"holding_0\":%u,\"output_config\":%u,\"charge_config\":%u,\"max_charge_current\":%u,\"bulk_charge_volt\":%u,\"float_charge_volt\":%u,\"battery_type\":%u,\"com_address\":%u}",
        g_state->growatt.holding[0], g_state->growatt.holding[1], g_state->growatt.holding[2],
        g_state->growatt.holding[34], g_state->growatt.holding[35], g_state->growatt.holding[36],
        g_state->growatt.holding[39], g_state->growatt.holding[30]);
    app_state_give_lock();
    char topic[128];
    snprintf(topic, sizeof(topic), "%s/holding", client->topic_base);
    mqtt_publish_json(topic, buf);
    snprintf(topic, sizeof(topic), "%s/controls", client->topic_base);
    mqtt_publish_json(topic, buf);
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
    if (!topic || !payload || !s_mqtt) return;
    char expect[96];
    char command[64];
    ESP_LOGI(TAG, "MQTT command: %s", topic);
    if (!mqtt_payload_has_pin(payload, command, sizeof(command))) {
        ESP_LOGW(TAG, "MQTT command ignored, PIN required");
        return;
    }
    snprintf(expect, sizeof(expect), "%s/command/polling", s_mqtt->topic_base);
    if (strcmp(topic, expect) == 0) {
        if (strcmp(command, "start") == 0) polling_start();
        else if (strcmp(command, "stop") == 0) polling_stop();
        return;
    }
    snprintf(expect, sizeof(expect), "%s/command/poll", s_mqtt->topic_base);
    if (strcmp(topic, expect) == 0 && strcmp(command, "now") == 0) {
        polling_request_once();
        return;
    }
    snprintf(expect, sizeof(expect), "%s/command/toggle", s_mqtt->topic_base);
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
    snprintf(expect, sizeof(expect), "%s/command/reset", s_mqtt->topic_base);
    if (strcmp(topic, expect) == 0 && strcmp(command, "reset") == 0) {
        esp_restart();
        return;
    }
    snprintf(expect, sizeof(expect), "%s/command/output", s_mqtt->topic_base);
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

    const char *jk = s_mqtt->jk_topic_base[0] ? s_mqtt->jk_topic_base : "jk-bms";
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
    /* Explicit reconnect: consume the backoff scheduled by a DISCONNECTED
     * event or a failed start, but only when enabled, not paused (OTA /
     * polling pause halts UART via polling_pause()), and not connected.
     * If start() fails, it re-schedules with the next backoff step. */
    if (s_mqtt && s_mqtt->enabled && s_mqtt->host[0] && !s_mqtt->connected
        && s_reconnect_pending && s_next_retry_ms && app_now_ms() >= s_next_retry_ms
        && !polling_is_paused()) {
        int attempt = s_reconnect_attempts;
        s_reconnect_pending = false;
        ESP_LOGI(TAG, "MQTT reconnect attempt %d", attempt);
        mqtt_client_start(s_mqtt);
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
