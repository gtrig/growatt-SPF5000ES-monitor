#include "model.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "ui_common.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static device_live_t s_dev[DISPLAY_MAX_DEVICES];
static SemaphoreHandle_t s_lock;

static const char *STATUS_TEXT[] = {
    "Standby", "PV & Grid Supporting Loads", "Battery Discharging", "Fault", "Flash",
    "PV Charging", "Grid Charging", "PV & Grid Charging", "PV & Grid Charging + Bypass",
    "PV Charging + Bypass", "Grid Charging + Bypass", "Bypass", "PV Charging + Discharge"
};
static const char *OUTPUT_CFG[] = {
    "Solar battery utility (SBU)", "Solar first", "Utility first", "Solar utility battery (SUB)"
};
static const char *CHARGE_CFG[] = { "Solar first", "Solar and utility", "Only solar" };

static bool prefix_match(const char *topic, const char *prefix, const char **rest)
{
    size_t n = strlen(prefix);
    if (!n || strncmp(topic, prefix, n) != 0 || topic[n] != '/') return false;
    *rest = topic + n + 1;
    return true;
}

static float json_num(cJSON *root, const char *key)
{
    cJSON *item = cJSON_GetObjectItemCaseSensitive(root, key);
    return cJSON_IsNumber(item) ? (float)item->valuedouble : 0;
}

static void parse_metrics(device_live_t *d, const char *payload)
{
    cJSON *root = cJSON_Parse(payload);
    if (!root) return;
    d->status_code = (int)lroundf(json_num(root, "System_Status") * 10.0f);
    d->pv_v = json_num(root, "Vpv1");
    d->pv_w = json_num(root, "Ppv1_H");
    d->pv_a = json_num(root, "Buck1Curr");
    d->load_w = json_num(root, "OP_Watt_H");
    d->load_pct = json_num(root, "LoadPercent");
    d->out_v = json_num(root, "OutputVolt");
    d->out_hz = json_num(root, "OutputFreq");
    d->grid_v = json_num(root, "Grid_Volt");
    d->grid_hz = json_num(root, "Line_Freq");
    d->ac_chg = json_num(root, "ACChr_Watt_H");
    d->ac_in = json_num(root, "AC_InWatt_H");
    d->inv_temp = json_num(root, "InvTemp");
    d->dcdc = json_num(root, "DcDc_Temp");
    d->buck = json_num(root, "Buck1_NTC");
    d->today_kwh = json_num(root, "Epv1_today_H");
    d->total_kwh = json_num(root, "Epv1_Total_H");
    /* Consumption today: the inverter's own Op discharge energy counter
     * (registers 85-86), not the battery + grid discharge sum — the sum
     * undercounts (e.g. 2.7 kWh vs 4.7 kWh on the Giordis device). */
    d->load_today_kwh = json_num(root, "Eop_dischrToday_H");
    d->metrics_valid = true;
    d->metrics_ms = now_ms();
    cJSON_Delete(root);
}

static void parse_holding(device_live_t *d, const char *payload)
{
    cJSON *root = cJSON_Parse(payload);
    if (!root) return;
    cJSON *item;
    if ((item = cJSON_GetObjectItem(root, "holding_0")) && cJSON_IsNumber(item)) d->holding_0 = item->valueint;
    if ((item = cJSON_GetObjectItem(root, "output_config")) && cJSON_IsNumber(item)) d->output_config = item->valueint;
    if ((item = cJSON_GetObjectItem(root, "charge_config")) && cJSON_IsNumber(item)) d->charge_config = item->valueint;
    if ((item = cJSON_GetObjectItem(root, "battery_type")) && cJSON_IsNumber(item)) d->battery_type = item->valueint;
    cJSON_Delete(root);
}

static bool topic_is(const char *rest, const char *want)
{
    return strcmp(rest, want) == 0;
}

static void parse_jk(device_live_t *d, const char *rest, const char *payload)
{
    d->jk_seen = true;
    d->jk_ms = now_ms();
    if (topic_is(rest, "status")) {
        d->jk_online = strcmp(payload, "online") == 0;
        return;
    }
    if (strstr(rest, "jk-bms_state_of_charge")) d->soc = strtof(payload, NULL);
    else if (strstr(rest, "jk-bms_total_voltage")) d->batt_v = strtof(payload, NULL);
    else if (strstr(rest, "jk-bms_current/")) d->batt_a = strtof(payload, NULL);
    else if (strstr(rest, "jk-bms_power/")) d->batt_w = strtof(payload, NULL);
    else if (strstr(rest, "power_tube_temperature")) d->mos_temp = strtof(payload, NULL);
    else if (strstr(rest, "average_cell_voltage")) d->avg_cell = strtof(payload, NULL);
    else if (strstr(rest, "delta_cell_voltage")) d->delta = strtof(payload, NULL);
    else if (strstr(rest, "min_cell_voltage")) d->min_cell = strtof(payload, NULL);
    else if (strstr(rest, "max_cell_voltage")) d->max_cell = strtof(payload, NULL);
    else if (strstr(rest, "jk-bms_errors/")) strncpy(d->bms_errors, payload, sizeof(d->bms_errors) - 1);
    else if (strstr(rest, "switch/jk-bms_charging/")) {
        d->charge_sw = strcmp(payload, "ON") == 0;
        d->charge_sw_seen = true;
    } else if (strstr(rest, "switch/jk-bms_discharging/")) {
        d->discharge_sw = strcmp(payload, "ON") == 0;
        d->discharge_sw_seen = true;
    } else if (strstr(rest, "switch/jk-bms_emergency/")) {
        d->emergency_sw = strcmp(payload, "ON") == 0;
        d->emergency_sw_seen = true;
    } else if (strstr(rest, "jk-bms_charging/")) d->charging = strcmp(payload, "ON") == 0;
    else if (strstr(rest, "jk-bms_discharging/")) d->discharging = strcmp(payload, "ON") == 0;
    else if (strstr(rest, "jk-bms_balancing/")) d->balancing = strcmp(payload, "ON") == 0;
    else if (strstr(rest, "cell_count")) d->cell_count = (int)strtof(payload, NULL);
    else {
        for (int i = 1; i <= 16; i++) {
            char key[32];
            snprintf(key, sizeof(key), "cell_voltage_%d/", i);
            if (strstr(rest, key)) {
                d->cell_v[i - 1] = strtof(payload, NULL);
                if (d->cell_count < i) d->cell_count = i;
                break;
            }
        }
    }
}

void model_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    memset(s_dev, 0, sizeof(s_dev));
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) model_reset_device(i);
}

void model_lock(void) { xSemaphoreTake(s_lock, portMAX_DELAY); }
void model_unlock(void) { xSemaphoreGive(s_lock); }

device_live_t *model_device(int index)
{
    if (index < 0 || index >= DISPLAY_MAX_DEVICES) return NULL;
    return &s_dev[index];
}

void model_reset_device(int index)
{
    if (index < 0 || index >= DISPLAY_MAX_DEVICES) return;
    memset(&s_dev[index], 0, sizeof(s_dev[index]));
    s_dev[index].status_code = -1;
    s_dev[index].output_config = -1;
    strncpy(s_dev[index].errors, "No MQTT data", sizeof(s_dev[index].errors) - 1);
    strncpy(s_dev[index].bms_errors, "None", sizeof(s_dev[index].bms_errors) - 1);
    strncpy(s_dev[index].last_cmd, "None", sizeof(s_dev[index].last_cmd) - 1);
}

void model_handle_topic(const char *topic, const char *payload)
{
    display_settings_t *cfg = settings_get();
    model_lock();
    for (int i = 0; i < DISPLAY_MAX_DEVICES; i++) {
        if (!cfg->devices[i].enabled) continue;
        const char *rest = NULL;
        if (cfg->devices[i].growatt[0] && prefix_match(topic, cfg->devices[i].growatt, &rest)) {
            if (topic_is(rest, "status")) strncpy(s_dev[i].mqtt_status, payload, sizeof(s_dev[i].mqtt_status) - 1);
            else if (topic_is(rest, "metrics")) parse_metrics(&s_dev[i], payload);
            else if (topic_is(rest, "errors")) strncpy(s_dev[i].errors, payload, sizeof(s_dev[i].errors) - 1);
            else if (topic_is(rest, "holding") || topic_is(rest, "controls")) parse_holding(&s_dev[i], payload);
            model_unlock();
            return;
        }
        if (cfg->devices[i].jk[0] && prefix_match(topic, cfg->devices[i].jk, &rest)) {
            parse_jk(&s_dev[i], rest, payload);
            model_unlock();
            return;
        }
    }
    model_unlock();
}

device_view_state_t model_view_state(int index, uint32_t now)
{
    model_lock();
    device_live_t *d = model_device(index);
    if (!d) {
        model_unlock();
        return DEV_VIEW_OFFLINE;
    }
    device_live_t snap = *d;
    model_unlock();
    if (!snap.metrics_valid) return DEV_VIEW_OFFLINE;
    if (now - snap.metrics_ms > METRICS_STALE_MS) return DEV_VIEW_STALE;
    if (snap.status_code == 3 || (snap.errors[0] && strcmp(snap.errors, "None") != 0 && strcmp(snap.errors, "No MQTT data") != 0)) {
        return DEV_VIEW_FAULT;
    }
    return DEV_VIEW_LIVE;
}

const char *model_status_text(int code)
{
    if (code < 0 || code > 12) return "Unknown";
    return STATUS_TEXT[code];
}

const char *model_output_cfg(int code)
{
    if (code < 0 || code > 3) return "Unknown";
    return OUTPUT_CFG[code];
}

const char *model_charge_cfg(int code)
{
    if (code < 0 || code > 2) return "Unknown";
    return CHARGE_CFG[code];
}
