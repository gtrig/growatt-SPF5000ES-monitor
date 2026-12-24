#include "mqtt_client_app.h"
#include "state.h"
#include "jk_bms_ble.h"
#include "esp_log.h"
#include "esp_event.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "mqtt";
static mqtt_client_t *s_mqtt = NULL;
/* H/L duplicate-scaled helpers: H = raw*0.1, L = raw*25.6 */
#define H(x) ((double)((float)(x) * 0.1f))
#define L(x) ((double)((float)(x) * 25.6f))

static void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t event = event_data;
    if (!event) return;
    esp_mqtt_client_handle_t client = event->client;
    switch ((esp_mqtt_event_id_t)event_id) {
        case MQTT_EVENT_CONNECTED:
            ESP_LOGI(TAG, "MQTT connected");
            if (s_mqtt) s_mqtt->connected = true;
            if (client && s_mqtt) {
                char topic[128];
                snprintf(topic, sizeof(topic), "%s/command/#", s_mqtt->topic_base);
                esp_mqtt_client_subscribe_single(client, topic, 1);
                snprintf(topic, sizeof(topic), "%s/command/#", s_mqtt->jk_topic_base);
                esp_mqtt_client_subscribe_single(client, topic, 1);
                snprintf(topic, sizeof(topic), "%s/#", s_mqtt->jk_topic_base);
                /* JK-BMS command topics use the HA pattern
                 * <prefix>/<type>/<name>/command — subscribing to the
                 * wildcard above captures those too. */
                esp_mqtt_client_subscribe_single(client, topic, 1);
            }
            break;
        case MQTT_EVENT_DISCONNECTED:
            ESP_LOGW(TAG, "MQTT disconnected");
            if (s_mqtt) s_mqtt->connected = false;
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
        strncpy(client->host, g_state->mqtt_host, sizeof(client->host) - 1);
        strncpy(client->user, g_state->mqtt_user, sizeof(client->user) - 1);
        strncpy(client->password, g_state->mqtt_password, sizeof(client->password) - 1);
        strncpy(client->topic_base, g_state->mqtt_topic, sizeof(client->topic_base) - 1);
        strncpy(client->jk_topic_base, g_state->jk_bms_topic, sizeof(client->jk_topic_base) - 1);
    }
    if (!client->jk_topic_base[0]) strncpy(client->jk_topic_base, "jk-bms", sizeof(client->jk_topic_base) - 1);
    if (!client->topic_base[0]) strncpy(client->topic_base, "growatt", sizeof(client->topic_base) - 1);
    client->port = saved_port > 0 ? saved_port : 1883;
    client->use_tls = saved_tls;
    client->enabled = false;
    client->connected = false;
    s_mqtt = client;
}

esp_err_t mqtt_client_start(mqtt_client_t *client)
{
    if (!client || !client->host[0]) return ESP_ERR_INVALID_ARG;
    mqtt_client_release(client);
    esp_mqtt_client_config_t config = {0};
    config.broker.address.hostname = client->host;
    config.broker.address.port = client->port;
    config.broker.address.transport = client->use_tls ? MQTT_TRANSPORT_OVER_SSL : MQTT_TRANSPORT_OVER_TCP;
    config.credentials.authentication.password = client->password;
    config.credentials.username = client->user;
    config.credentials.client_id = "esp32s3-growatt";
    config.session.protocol_ver = MQTT_PROTOCOL_V_3_1_1;
    client->handle = esp_mqtt_client_init(&config);
    if (!client->handle) {
        ESP_LOGE(TAG, "Failed to init MQTT client");
        return ESP_FAIL;
    }
    esp_mqtt_client_register_event(client->handle, MQTT_EVENT_ANY, mqtt_event_handler, client);
    esp_err_t err = esp_mqtt_client_start(client->handle);
    if (err == ESP_OK) {
        client->enabled = true;
        if (g_state) g_state->mqtt_enabled = true;
        settings_save_mqtt();
        app_state_log("MQTT started: %s:%d", client->host, client->port);
    }
    return err;
}

esp_err_t mqtt_client_stop(mqtt_client_t *client)
{
    if (!client) return ESP_OK;
    mqtt_client_release(client);
    client->enabled = false;
    client->connected = false;
    if (g_state) g_state->mqtt_enabled = false;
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

static void mqtt_publish_value(const char *topic, float value, int decimals, int retain)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "%.*f", decimals, (double)value);
    mqtt_publish_text(topic, buf, retain);
}

/* Build the growatt/metrics payload exactly as the legacy octal-ip
 * firmware published it (keys observed on 192.168.8.200:1883).
 * H/L pairs use the high register scaled by 0.1 for H and by 25.6 for
 * L (the ratio observed on the wire is 256:1). Energy pairs use the
 * same duplicate scaling from their high register. See
 * docs/mqtt.md for the register table. */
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
        "\"ACChrCurr\":%.2f,"
        "\"AC_DisChrWatt_H\":%.2f,\"AC_DisChrWatt_L\":%.2f,"
        "\"AC_DisChrVA_H\":%.2f,\"AC_DisChrVA_L\":%.2f,"
        "\"Bat_DisChrWatt_H\":%.2f,\"Bat_DisChrWatt_L\":%.2f,"
        "\"Bat_DisChrVA_H\":%.2f,\"Bat_DisChrVA_L\":%.2f,"
        "\"Bat_Watt_H\":%.2f,\"Bat_Watt_L\":%.2f,"
        "\"BatOverCharge\":%.2f,\"MpptFanSpeed\":%.2f,\"InvFanSpeed\":%.2f}",
        H(in[0]),
        H(in[1]), H(in[3]), L(in[3]),
        H(in[7]),
        H(in[9]), L(in[9]),
        H(in[11]), L(in[11]),
        H(in[13]), L(in[13]),
        H(in[13]), H(in[14]),
        (double)(in[17] * 0.01f), (double)in[18],
        H(in[20]), H(in[20]), (double)(in[21] * 0.01f),
        H(in[22]), (double)(in[23] * 0.01f), H(in[24]),
        H(in[25]), H(in[26]), H(in[27]),
        (double)in[30], (double)in[31], H(in[32]),
        H(in[34]), H(in[35]),
        H(in[36]), L(in[36]),
        H(in[36]), L(in[36]),
        (double)in[40], (double)in[41], (double)in[42], (double)in[43],
        (double)in[44],
        H(in[48]), L(in[48]),
        H(in[50]), L(in[50]),
        H(in[56]), L(in[56]),
        H(in[58]), L(in[58]),
        H(in[60]), L(in[60]),
        H(in[62]), L(in[62]),
        H(in[64]), L(in[64]),
        H(in[66]), L(in[66]),
        H(in[68]),
        H(in[69]), L(in[69]),
        H(in[69]), H(in[70]),
        H(in[77]), L(in[77]),
        H(in[77]), H(in[78]),
        H(in[77]), H(in[78]),
        H(in[80]),
        (double)in[81], (double)in[82]);
    snprintf(topic, sizeof(topic), "%s/metrics", client->topic_base);
    mqtt_publish_json(topic, buf);
}

void mqtt_client_publish_jk_bms(mqtt_client_t *client)
{
    if (!client || !g_state || !g_state->jk_bms.bms.online) return;
    const char *prefix = client->jk_topic_base[0] ? client->jk_topic_base : "jk-bms";
    char topic[128];

    jk_bms_state_t bms;
    app_state_take_lock();
    bms = g_state->jk_bms.bms;
    app_state_give_lock();

    /* status: "online" (retained, as observed) */
    snprintf(topic, sizeof(topic), "%s/status", prefix);
    mqtt_publish_text(topic, "online", 1);

    /* binary_sensor / switch states (retained) */
    const char *on = "ON";
    const char *off = "OFF";
    snprintf(topic, sizeof(topic), "%s/binary_sensor/jk-bms_charging/state", prefix);
    mqtt_publish_text(topic, bms.charge_mosfet ? on : off, 1);
    snprintf(topic, sizeof(topic), "%s/binary_sensor/jk-bms_discharging/state", prefix);
    mqtt_publish_text(topic, bms.discharge_mosfet ? on : off, 1);
    snprintf(topic, sizeof(topic), "%s/binary_sensor/jk-bms_balancing/state", prefix);
    mqtt_publish_text(topic, bms.balancing_action ? on : off, 1);
    snprintf(topic, sizeof(topic), "%s/binary_sensor/jk-bms_online_status/state", prefix);
    mqtt_publish_text(topic, on, 1);
    snprintf(topic, sizeof(topic), "%s/binary_sensor/jk-bms_heating/state", prefix);
    mqtt_publish_text(topic, bms.temp_sensors[0] > 0.0f ? on : off, 1);

    snprintf(topic, sizeof(topic), "%s/switch/jk-bms_charging/state", prefix);
    mqtt_publish_text(topic, bms.charge_mosfet ? on : off, 1);
    snprintf(topic, sizeof(topic), "%s/switch/jk-bms_discharging/state", prefix);
    mqtt_publish_text(topic, bms.discharge_mosfet ? on : off, 1);
    snprintf(topic, sizeof(topic), "%s/switch/jk-bms_balancer/state", prefix);
    mqtt_publish_text(topic, bms.balancing_action ? on : off, 1);
    snprintf(topic, sizeof(topic), "%s/switch/jk-bms_emergency/state", prefix);
    mqtt_publish_text(topic, off, 1);
    snprintf(topic, sizeof(topic), "%s/switch/jk-bms_heating/state", prefix);
    mqtt_publish_text(topic, off, 1);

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
    mqtt_publish_value(topic, bms.cell_voltages[bms.min_cell_num] ? bms.cell_voltages[bms.min_cell_num] : bms.avg_cell_voltage, 3, 1);
    snprintf(topic, sizeof(topic), "%s/sensor/jk-bms_max_cell_voltage/state", prefix);
    mqtt_publish_value(topic, bms.cell_voltages[bms.max_cell_num] ? bms.cell_voltages[bms.max_cell_num] : bms.avg_cell_voltage, 3, 1);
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
    mqtt_publish_text(topic, "", 1);

    /* per-cell voltages / resistances */
    for (int i = 1; i <= JK_BMS_MAX_CELLS; i++) {
        if (i > bms.cell_count) break;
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

void mqtt_client_handle_command(const char *topic, const char *payload)
{
    if (!topic || !payload) return;
    ESP_LOGI(TAG, "MQTT command: %s = %s", topic, payload);
    if (strstr(topic, "/polling") && strcmp(payload, "start") == 0) {
        polling_start();
    } else if (strstr(topic, "/polling") && strcmp(payload, "stop") == 0) {
        polling_stop();
    } else if (strstr(topic, "/poll") && strcmp(payload, "now") == 0) {
        polling_request_once();
    } else if (strstr(topic, "/toggle") && strcmp(payload, "on") == 0) {
        modbus_result_t result = MB_ERR_TIMEOUT;
        inverter_write_holding(0, 0x0000, 20000, &result);
    } else if (strstr(topic, "/toggle") && strcmp(payload, "off") == 0) {
        modbus_result_t result = MB_ERR_TIMEOUT;
        inverter_write_holding(0, 0x0100, 20000, &result);
    } else if (strstr(topic, "/reset")) {
        esp_restart();
    }
}
