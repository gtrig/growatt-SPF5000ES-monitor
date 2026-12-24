#include "web_ui.h"
#include "config.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_ota_ops.h"
#include "esp_app_desc.h"
#include "esp_partition.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "mqtt_client_app.h"
#include "jk_bms_ble.h"
#include "settings.h"

static const char *TAG = "web";

static const char DASHBOARD_HTML[] = R"HTML(<!DOCTYPE html>
<html>
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESPGrowatt Test</title>
<style>
body { font-family: system-ui, sans-serif; margin: 20px; background: #111; color: #eee; }
h1 { color: #ffcc00; }
table { border-collapse: collapse; width: 100%; }
th, td { border: 1px solid #444; padding: 6px; text-align: left; }
th { background: #222; }
.ok { color: #4caf50; } .bad { color: #f44336; }
button { padding: 8px 12px; }
pre { background: #222; padding: 10px; overflow: auto; }
</style>
</head>
<body>
<h1>Growatt SPF5000ES — Modbus Test</h1>
<p id="summary">Polling…</p>
<p><button onclick="fetch('/poll',{method:'POST'}).then(r=>r.text()).then(()=>location.reload())">Poll Now</button>
<button onclick="fetch('/poll_start',{method:'POST'}).then(r=>r.text()).then(t=>alert(t))">Start Polling</button>
<button onclick="fetch('/poll_stop',{method:'POST'}).then(r=>r.text()).then(t=>alert(t))">Stop Polling</button>
<button onclick="location.href='/reset'">Reset ESP</button></p>
<p><strong>OTA firmware upload</strong> (select a .bin, then upload — device will reboot)</p>
<form id="otaForm"><input type="file" id="otaFile" accept=".bin"><button type="button" onclick="uploadOta()">Upload Firmware</button></p>
<table>
<tr><th>Register</th><th>Raw</th><th>Decoded</th><th>Unit</th></tr>
<tbody id="rows"></tbody>
</table>
<p id="status"></p>
<p><strong>Last request / response</strong></p>
<pre id="frames"></pre>
<p><strong>Log</strong></p>
<pre id="log"></pre>
<script>
async function update() {
  try {
    const r = await fetch('/status.json');
    const j = await r.json();
    document.getElementById('summary').innerHTML =
      'Polling: <span class="' + (j.polling_enabled ? 'ok' : 'bad') + '">' + (j.polling_enabled ? 'ENABLED' : 'STOPPED') + '</span>' +
      ' Online: <span class="' + (j.modbus_online ? 'ok' : 'bad') + '">' + (j.modbus_online ? 'YES' : 'NO') + '</span>' +
      ' Polls: ' + j.poll_count + ' Failures: ' + j.failure_count +
      ' Last poll: ' + j.last_poll_ms + ' ms ago';
    const rows = [
      ['System Status (input 0)', j.input[0], j.status_text, ''],
      ['PV1 Voltage (input 1)', j.input[1], (j.input[1] * 0.1).toFixed(1), 'V'],
      ['Battery Voltage (input 17)', j.input[17], (j.input[17] * 0.01).toFixed(2), 'V'],
      ['Battery SOC (input 18)', j.input[18], j.input[18], '%'],
      ['Grid Voltage (input 20)', j.input[20], (j.input[20] * 0.1).toFixed(1), 'V'],
      ['Output Voltage (input 22)', j.input[22], (j.input[22] * 0.1).toFixed(1), 'V'],
      ['Output Frequency (input 23)', j.input[23], (j.input[23] * 0.01).toFixed(2), 'Hz'],
      ['Inverter Temp (input 25)', j.input[25], (j.input[25] * 0.1).toFixed(1), 'C'],
      ['Holding 0 (On/Off)', j.holding[0], j.holding[0].toString(16), 'hex'],
      ['Holding 1 (OutputConfig)', j.holding[1], j.output_config_text, ''],
      ['Holding 2 (ChargeConfig)', j.holding[2], j.charge_config_text, ''],
      ['Holding 30 (Com Address)', j.holding[30], j.holding[30], ''],
      ['Holding 39 (Battery Type)', j.holding[39], j.battery_type_text, ''],
      ['Holding 43 (DTC)', j.holding[43], j.holding[43], ''],
    ];
    document.getElementById('rows').innerHTML = rows.map(r =>
      '<tr><td>' + r[0] + '</td><td>' + r[1] + '</td><td>' + r[2] + '</td><td>' + r[3] + '</td></tr>').join('');
    document.getElementById('frames').textContent = 'REQ: ' + j.last_request_hex + '\nRESP: ' + j.last_response_hex + '\n' + j.last_error;
    document.getElementById('log').textContent = j.log.join('\n');
    document.getElementById('status').textContent = j.last_error;
  } catch(e) { console.error(e); }
}
async function uploadOta() {
  const f = document.getElementById('otaFile').files[0];
  if (!f) { alert('Select a .bin file'); return; }
  const buf = await f.arrayBuffer();
  fetch('/ota', {method:'POST', body: buf}).then(r=>r.text()).then(t=>alert(t));
}
update(); setInterval(update, 2000);
</script>
</body>
</html>)HTML";

static esp_err_t root_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, DASHBOARD_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t ping_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "pong", 4);
}

static esp_err_t status_json_handler(httpd_req_t *req)
{
    char *json = malloc(4096);
    if (!json) {
        return httpd_resp_send(req, NULL, 0);
    }
    app_state_take_lock();
    snprintf(json, 4096,
        "{\"polling_enabled\":%s,\"modbus_online\":%s,\"poll_count\":%lu,\"failure_count\":%lu,\"last_poll_ms\":%lu,"
        "\"last_error\":\"%s\",\"last_request_hex\":\"%s\",\"last_response_hex\":\"%s\","
        "\"last_raw_hex\":\"%s\",\"last_raw_count\":%d,"
        "\"status_text\":\"%s\",\"output_config_text\":\"%s\",\"charge_config_text\":\"%s\","
        "\"battery_type_text\":\"%s\",\"input\":[%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u],"
        "\"holding\":[%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u],\"log\":[",
        polling_is_enabled() ? "true" : "false",
        g_state->growatt.modbus_online ? "true" : "false",
        g_state->growatt.poll_count,
        g_state->growatt.failure_count,
        (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS - g_state->growatt.last_poll_ms),
        g_state->growatt.last_error,
        g_state->modbus.last_request_hex,
        g_state->modbus.last_response_hex,
        g_state->modbus.last_raw_hex,
        g_state->modbus.last_raw_count,
        growatt_system_status_text(g_state->growatt.input[0]),
        growatt_output_config_text(g_state->growatt.holding[1]),
        growatt_charge_config_text(g_state->growatt.holding[2]),
        growatt_battery_type_text(g_state->growatt.holding[39]),
        g_state->growatt.input[0], g_state->growatt.input[1], g_state->growatt.input[2], g_state->growatt.input[3], g_state->growatt.input[4],
        g_state->growatt.input[5], g_state->growatt.input[6], g_state->growatt.input[7], g_state->growatt.input[8], g_state->growatt.input[9],
        g_state->growatt.input[10], g_state->growatt.input[11], g_state->growatt.input[12], g_state->growatt.input[13], g_state->growatt.input[14],
        g_state->growatt.input[15], g_state->growatt.input[16], g_state->growatt.input[17], g_state->growatt.input[18], g_state->growatt.input[19],
        g_state->growatt.input[20], g_state->growatt.input[21], g_state->growatt.input[22], g_state->growatt.input[23], g_state->growatt.input[24],
        g_state->growatt.input[25], g_state->growatt.input[26], g_state->growatt.input[27], g_state->growatt.input[28], g_state->growatt.input[29],
        g_state->growatt.input[30], g_state->growatt.input[31], g_state->growatt.input[32], g_state->growatt.input[33], g_state->growatt.input[34],
        g_state->growatt.input[35], g_state->growatt.input[36], g_state->growatt.input[37], g_state->growatt.input[38], g_state->growatt.input[39],
        g_state->growatt.input[40], g_state->growatt.input[41], g_state->growatt.input[42], g_state->growatt.input[43], g_state->growatt.input[44],
        g_state->growatt.holding[0], g_state->growatt.holding[1], g_state->growatt.holding[2], g_state->growatt.holding[3], g_state->growatt.holding[4],
        g_state->growatt.holding[5], g_state->growatt.holding[6], g_state->growatt.holding[7], g_state->growatt.holding[8], g_state->growatt.holding[9],
        g_state->growatt.holding[10], g_state->growatt.holding[11], g_state->growatt.holding[12], g_state->growatt.holding[13], g_state->growatt.holding[14],
        g_state->growatt.holding[15], g_state->growatt.holding[16], g_state->growatt.holding[17], g_state->growatt.holding[18], g_state->growatt.holding[19],
        g_state->growatt.holding[20], g_state->growatt.holding[21], g_state->growatt.holding[22], g_state->growatt.holding[23], g_state->growatt.holding[24],
        g_state->growatt.holding[25], g_state->growatt.holding[26], g_state->growatt.holding[27], g_state->growatt.holding[28], g_state->growatt.holding[29],
        g_state->growatt.holding[30], g_state->growatt.holding[31], g_state->growatt.holding[32], g_state->growatt.holding[33], g_state->growatt.holding[34],
        g_state->growatt.holding[35], g_state->growatt.holding[36], g_state->growatt.holding[37], g_state->growatt.holding[38], g_state->growatt.holding[39],
        g_state->growatt.holding[40], g_state->growatt.holding[41], g_state->growatt.holding[42], g_state->growatt.holding[43], g_state->growatt.holding[44]);
    app_state_give_lock();

    /* Append log lines as a JSON array before closing the object */
    char log_json[512];
    app_state_take_lock();
    size_t offset = strlen(json);
    for (int i = 0; i < g_state->log_count; i++) {
        int idx = (g_state->log_head - 1 - i + MAX_LOG_LINES) % MAX_LOG_LINES;
        if (idx < 0) idx += MAX_LOG_LINES;
        snprintf(log_json, sizeof(log_json), "\"%s\"", g_state->log_lines[idx]);
        if (offset < 4096 - 512) {
            offset += snprintf(json + offset, 4096 - offset, "%s%s", i ? "," : "", log_json);
        }
    }
    if (offset < 4096 - 2) {
        offset += snprintf(json + offset, 4096 - offset, "]}");
    }
    app_state_give_lock();

    httpd_resp_set_type(req, "application/json");
    esp_err_t err = httpd_resp_send(req, json, strlen(json));
    free(json);
    return err;
}

static esp_err_t poll_handler(httpd_req_t *req)
{
    /* Set a flag; the polling task performs the poll. This keeps the
     * HTTP handler from blocking the Wi-Fi task. */
    polling_request_once();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "OK", 2);
}

static esp_err_t raw_baud_all_handler(httpd_req_t *req)
{
    polling_stop();
    char buf[4096];
    size_t off = 0;
    const uint32_t bauds[2] = {115200, 9600};
    const uint8_t funcs[2] = {0x04, 0x03};
    const uint16_t counts[2] = {1, 2};
    for (int b = 0; b < 2; b++) {
        for (int slave = 1; slave <= 5; slave++) {
            for (int f = 0; f < 2; f++) {
                for (int c = 0; c < 2; c++) {
                    if (off >= sizeof(buf) - 64) break;
                    int n = modbus_raw_capture_baud_ex(&g_state->modbus, bauds[b], slave, funcs[f], 0, counts[c], 400);
                    int written = snprintf(buf + off, sizeof(buf) - off,
                                    "baud=%lu slave=%u func=0x%02x addr=0 count=%u raw=%d: %s\n",
                                    (unsigned long)bauds[b], slave, funcs[f], counts[c], n, g_state->modbus.last_raw_hex);
                    if (written < 0) break;
                    off += (size_t)written;
                    vTaskDelay(200 / portTICK_PERIOD_MS);
                }
            }
        }
    }
    modbus_set_baud(&g_state->modbus, MODBUS_BAUD_RATE);
    polling_start();
    app_state_log("RAW_BAUD_ALL done");
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, buf, off);
}

static esp_err_t raw_all_handler(httpd_req_t *req)
{
    polling_stop();
    bool was_enabled = false; /* raw_all is diagnostic only; polling is stopped above */
    (void)was_enabled;
    if (!polling_is_enabled()) {
        /* keep diagnostic working even when polling was stopped */
    }
    char buf[2048];
    size_t off = 0;
    const uint8_t funcs[2] = {0x04, 0x03};
    const uint16_t counts[2] = {1, 2};
    for (int slave = 1; slave <= 5; slave++) {
        for (int f = 0; f < 2; f++) {
            for (int c = 0; c < 2; c++) {
                if (off >= sizeof(buf) - 64) break;
                int n = modbus_raw_capture_ex(&g_state->modbus, slave, funcs[f], 0, counts[c], 400);
                int written = snprintf(buf + off, sizeof(buf) - off,
                                "slave=%u func=0x%02x addr=0 count=%u raw=%d: %s\n",
                                slave, funcs[f], counts[c], n, g_state->modbus.last_raw_hex);
                if (written < 0) break;
                off += (size_t)written;
                vTaskDelay(200 / portTICK_PERIOD_MS);
            }
        }
    }
    app_state_log("RAW_ALL done");
    polling_start();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, buf, off);
}

static esp_err_t raw_handler(httpd_req_t *req)
{
    /* Diagnostic: one small read, capture all RX bytes for 1500 ms.
     * Use this to distinguish "no bytes at all" from echo/noise/bad header. */
    polling_stop();
    int count = modbus_raw_capture(&g_state->modbus, 1500);
    polling_start();
    app_state_log("RAW capture: %d bytes: %s", count, g_state->modbus.last_raw_hex);
    httpd_resp_set_type(req, "text/plain");
    char buf[512];
    snprintf(buf, sizeof(buf), "RAW: %d bytes: %s", count, g_state->modbus.last_raw_hex);
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t poll_start_handler(httpd_req_t *req)
{
    polling_start();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "Polling started", 15);
}

static esp_err_t poll_stop_handler(httpd_req_t *req)
{
    polling_stop();
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "Polling stopped", 15);
}

static esp_err_t toggle_handler(httpd_req_t *req)
{
#if ENABLE_WRITE_TEST
    if (!polling_is_enabled()) {
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "Polling stopped", 15);
    }
    uint16_t value = (g_state->growatt.holding[0] == 0x0000) ? 0x0100 : 0x0000;
    modbus_result_t result = modbus_write_single_register(&g_state->modbus, 0, value);
    if (result == MB_OK) {
        app_state_log("Write holding 0: 0x%04x OK", value);
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OK", 2);
    }
    app_state_log("Write holding 0 failed: %d", result);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "FAIL", 4);
#else
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "Write disabled", 13);
#endif
}

static bool httpd_get_query_int(httpd_req_t *req, const char *key, int *out)
{
    char qstr[512];
    if (httpd_req_get_url_query_str(req, qstr, sizeof(qstr)) != ESP_OK) return false;
    char val[32] = {0};
    if (httpd_query_key_value(qstr, key, val, sizeof(val)) != ESP_OK) return false;
    *out = strtol(val, NULL, 10);
    return true;
}

static bool httpd_get_query_str(httpd_req_t *req, const char *key, char *out, size_t out_size)
{
    char qstr[512];
    if (httpd_req_get_url_query_str(req, qstr, sizeof(qstr)) != ESP_OK) return false;
    return httpd_query_key_value(qstr, key, out, out_size) == ESP_OK;
}

static esp_err_t write_handler(httpd_req_t *req)
{
    // POST /write?addr=34&value=70  (holding register write)
    // POST /write?addr=1&value=1    (output config)
    // POST /write?addr=2&value=0    (charge config)
    // POST /write?addr=35&value=560 (bulk charge volt, decivolts)
    // POST /write?addr=36&value=560 (float charge volt)
    // POST /write?addr=38&value=70  (AC charge current)
    // POST /write?addr=39&value=3   (battery type)
    // POST /write?addr=30&value=1   (com address)
    // POST /write?addr=0&value=0x0000/0x0100 (on/off)
    if (!polling_is_enabled()) {
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "Polling stopped", 15);
    }
    int addr = -1, value = -1;
    httpd_get_query_int(req, "addr", &addr);
    httpd_get_query_int(req, "value", &value);
    if (addr < 0 || value < 0) {
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "Missing addr/value", 17);
    }
    modbus_result_t result = modbus_write_holding_register(&g_state->modbus, (uint16_t)addr, (uint16_t)value);
    if (result == MB_OK) {
        app_state_log("Write holding %d = 0x%04x OK", addr, value);
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OK", 2);
    }
    app_state_log("Write holding %d failed: %d", addr, result);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "FAIL", 4);
}

static esp_err_t jk_bms_connect_handler(httpd_req_t *req)
{
    char mac[18] = {0};
    if (httpd_get_query_str(req, "mac", mac, sizeof(mac))) {
        jk_bms_ble_connect_by_mac(mac);
        g_state->jk_bms.enabled = true;
        settings_save_jk_bms();
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "JK-BMS connect requested", 22);
    }
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "Missing mac", 10);
}

static esp_err_t jk_bms_handler(httpd_req_t *req)
{
    char buf[2048];
    app_state_take_lock();
    snprintf(buf, sizeof(buf),
        "{\"connected\":%s,\"online\":%s,\"mac\":\"%s\",\"name\":\"%s\",\"hw\":\"%s\",\"sw\":\"%s\","
        "\"cell_count\":%u,\"soc\":%u,\"battery_voltage\":%.2f,\"battery_current\":%.2f,"
        "\"avg_cell_voltage\":%.3f,\"delta_cell_voltage\":%.3f,\"mos_temp\":%.1f,\"errors\":0x%08lx,"
        "\"charge_mosfet\":%s,\"discharge_mosfet\":%s,\"max_charge_current\":%.2f,\"max_discharge_current\":%.2f,"
        "\"cell_uvp\":%.3f,\"cell_ovp\":%.3f,\"nominal_capacity_ah\":%.1f,\"last_update_ms\":%lu}",
        g_state->jk_bms.connected ? "true" : "false",
        g_state->jk_bms.bms.online ? "true" : "false",
        g_state->jk_bms.mac,
        g_state->jk_bms.bms.name,
        g_state->jk_bms.bms.hw_version,
        g_state->jk_bms.bms.sw_version,
        g_state->jk_bms.bms.cell_count,
        g_state->jk_bms.bms.soc,
        g_state->jk_bms.bms.battery_voltage,
        g_state->jk_bms.bms.battery_current,
        g_state->jk_bms.bms.avg_cell_voltage,
        g_state->jk_bms.bms.delta_cell_voltage,
        g_state->jk_bms.bms.mos_temp,
        (uint32_t)g_state->jk_bms.bms.errors_bitmask,
        g_state->jk_bms.bms.charge_mosfet ? "true" : "false",
        g_state->jk_bms.bms.discharge_mosfet ? "true" : "false",
        g_state->jk_bms.bms.max_charge_current,
        g_state->jk_bms.bms.max_discharge_current,
        g_state->jk_bms.bms.cell_uvp,
        g_state->jk_bms.bms.cell_ovp,
        g_state->jk_bms.bms.nominal_capacity_ah,
        (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS - g_state->jk_bms.bms.last_update_ms));
    app_state_give_lock();
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t mqtt_config_handler(httpd_req_t *req)
{
    // POST /mqtt_config?host=...&port=1883&user=...&password=...
    //   &topic=growatt&growatt_topic=growatt&jk_topic=jk-bms
    // "topic" is the legacy alias for the Growatt topic prefix.
    char port_str[16] = {0};
    httpd_get_query_str(req, "host", g_state->mqtt_host, sizeof(g_state->mqtt_host) - 1);
    httpd_get_query_str(req, "user", g_state->mqtt_user, sizeof(g_state->mqtt_user) - 1);
    httpd_get_query_str(req, "password", g_state->mqtt_password, sizeof(g_state->mqtt_password) - 1);
    if (httpd_get_query_str(req, "growatt_topic", g_state->mqtt_topic, sizeof(g_state->mqtt_topic) - 1)) {
    } else if (httpd_get_query_str(req, "topic", g_state->mqtt_topic, sizeof(g_state->mqtt_topic) - 1)) {
    }
    httpd_get_query_str(req, "jk_topic", g_state->jk_bms_topic, sizeof(g_state->jk_bms_topic) - 1);
    httpd_get_query_str(req, "jk_bms_topic", g_state->jk_bms_topic, sizeof(g_state->jk_bms_topic) - 1);
    if (httpd_get_query_str(req, "port", port_str, sizeof(port_str))) {
        g_state->mqtt_client.port = strtol(port_str, NULL, 10);
    }
    if (httpd_get_query_str(req, "use_tls", port_str, sizeof(port_str))) {
        g_state->mqtt_client.use_tls = (strtol(port_str, NULL, 10) != 0);
    }
    mqtt_client_init(&g_state->mqtt_client);
    /* Preserve port/tls set above after init (init resets use_tls) */
    if (g_state->mqtt_client.port == 0) g_state->mqtt_client.port = 1883;
    mqtt_client_start(&g_state->mqtt_client);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "MQTT configured", 13);
}

static esp_err_t wifi_config_handler(httpd_req_t *req)
{
    // POST /wifi_config?ssid=...&password=...&channel=1&max_sta=4
    // Persist and restart: the AP must restart to apply new credentials.
    char ssid[64] = {0}, password[32] = {0};
    int channel = -1, max_sta = -1;
    if (httpd_get_query_str(req, "ssid", ssid, sizeof(ssid))) strncpy(g_state->wifi_ssid, ssid, sizeof(g_state->wifi_ssid) - 1);
    if (httpd_get_query_str(req, "password", password, sizeof(password))) strncpy(g_state->wifi_password, password, sizeof(g_state->wifi_password) - 1);
    if (httpd_get_query_int(req, "channel", &channel)) g_state->wifi_channel = channel;
    if (httpd_get_query_int(req, "max_sta", &max_sta)) g_state->wifi_max_sta = max_sta;
    if (httpd_get_query_int(req, "enabled", &channel)) g_state->wifi_enabled = (channel != 0);
    settings_save_wifi();
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, "Wi-Fi configured, rebooting", 22);
    esp_restart();
    return ESP_OK;
}

static esp_err_t mqtt_status_handler(httpd_req_t *req)
{
    char buf[1024];
    snprintf(buf, sizeof(buf),
        "{\"enabled\":%s,\"connected\":%s,\"host\":\"%s\",\"port\":%d,\"user\":\"%s\","
        "\"growatt_topic\":\"%s\",\"jk_bms_topic\":\"%s\",\"jk_mac\":\"%s\",\"jk_enabled\":%s}",
        g_state->mqtt_enabled ? "true" : "false",
        g_state->mqtt_client.connected ? "true" : "false",
        g_state->mqtt_host, g_state->mqtt_client.port, g_state->mqtt_user,
        g_state->mqtt_topic, g_state->jk_bms_topic,
        g_state->jk_bms.mac, g_state->jk_bms.enabled ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t mqtt_connect_handler(httpd_req_t *req)
{
    mqtt_client_init(&g_state->mqtt_client);
    mqtt_client_start(&g_state->mqtt_client);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "MQTT started", 11);
}

static esp_err_t mqtt_disconnect_handler(httpd_req_t *req)
{
    mqtt_client_stop(&g_state->mqtt_client);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, "MQTT stopped", 11);
}

static esp_err_t controls_handler(httpd_req_t *req)
{
    // GET /controls -> JSON of all holding 0-44 controls
    char buf[4096];
    app_state_take_lock();
    snprintf(buf, sizeof(buf),
        "{\"holding\":[%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u],"
        "\"output_config\":%u,\"charge_config\":%u,\"max_charge_current\":%u,\"bulk_charge_volt\":%u,\"float_charge_volt\":%u,\"bat_low_to_uti\":%u,\"ac_charge_current\":%u,\"battery_type\":%u,\"com_address\":%u}",
        g_state->growatt.holding[0], g_state->growatt.holding[1], g_state->growatt.holding[2], g_state->growatt.holding[3], g_state->growatt.holding[4],
        g_state->growatt.holding[5], g_state->growatt.holding[6], g_state->growatt.holding[7], g_state->growatt.holding[8], g_state->growatt.holding[9],
        g_state->growatt.holding[10], g_state->growatt.holding[11], g_state->growatt.holding[12], g_state->growatt.holding[13], g_state->growatt.holding[14],
        g_state->growatt.holding[15], g_state->growatt.holding[16], g_state->growatt.holding[17], g_state->growatt.holding[18], g_state->growatt.holding[19],
        g_state->growatt.holding[20], g_state->growatt.holding[21], g_state->growatt.holding[22], g_state->growatt.holding[23], g_state->growatt.holding[24],
        g_state->growatt.holding[25], g_state->growatt.holding[26], g_state->growatt.holding[27], g_state->growatt.holding[28], g_state->growatt.holding[29],
        g_state->growatt.holding[30], g_state->growatt.holding[31], g_state->growatt.holding[32], g_state->growatt.holding[33], g_state->growatt.holding[34],
        g_state->growatt.holding[35], g_state->growatt.holding[36], g_state->growatt.holding[37], g_state->growatt.holding[38], g_state->growatt.holding[39],
        g_state->growatt.holding[40], g_state->growatt.holding[41], g_state->growatt.holding[42], g_state->growatt.holding[43], g_state->growatt.holding[44],
        g_state->growatt.holding[1], g_state->growatt.holding[2], g_state->growatt.holding[34], g_state->growatt.holding[35], g_state->growatt.holding[36],
        g_state->growatt.holding[37], g_state->growatt.holding[38], g_state->growatt.holding[39], g_state->growatt.holding[30]);
    app_state_give_lock();
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t reset_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, "Resetting...", 11);
    esp_restart();
    return ESP_OK;
}

static esp_err_t version_handler(httpd_req_t *req)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_app_desc_t *desc = esp_app_get_description();
    char buf[256];
    if (running && desc) {
        snprintf(buf, sizeof(buf),
                 "{\"version\":\"%s\",\"partition\":\"%s\",\"offset\":0x%08lx,\"size\":%lu}",
                 desc->version, running->label, (uint32_t)running->address, (uint32_t)running->size);
    } else {
        snprintf(buf, sizeof(buf), "{\"version\":\"unknown\",\"partition\":\"unknown\"}");
    }
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t ota_handler(httpd_req_t *req)
{
    esp_ota_handle_t handle = 0;
    const esp_partition_t *update_partition = esp_ota_get_next_update_partition(NULL);
    if (!update_partition) {
        ESP_LOGE(TAG, "No next OTA partition available");
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "No OTA partition", 15);
    }
    ESP_LOGI(TAG, "OTA upload to partition %s at 0x%x size %u",
             update_partition->label, update_partition->address, (uint32_t)update_partition->size);
    /* Stop Modbus polling / UART activity while flash is being written.
     * poll_once() refuses to run when s_polling_enabled is false. */
    polling_stop();
    esp_err_t begin_err = esp_ota_begin(update_partition, OTA_WITH_SEQUENTIAL_WRITES, &handle);
    if (begin_err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin failed: %d (%s)", (int)begin_err, esp_err_to_name(begin_err));
        polling_start();
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OTA begin failed", 15);
    }
    ESP_LOGI(TAG, "esp_ota_begin OK, handle=%d", (int)handle);
    static char buf[4096];
    size_t received = 0;
    while (1) {
        int ret = httpd_req_recv(req, buf, sizeof(buf));
        if (ret <= 0) {
            break;
        }
        received += (size_t)ret;
        ESP_LOGI(TAG, "OTA received %u/%u bytes", (uint32_t)received, (uint32_t)update_partition->size);
        if (esp_ota_write(handle, buf, ret) != ESP_OK) {
            ESP_LOGE(TAG, "esp_ota_write failed");
            esp_ota_abort(handle);
            polling_start();
            httpd_resp_set_type(req, "text/plain");
            return httpd_resp_send(req, "OTA write failed", 15);
        }
    }
    esp_err_t end_err = esp_ota_end(handle); /* handle freed on success or failure */
    if (end_err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_end failed: %d (%s), received %u", (int)end_err, esp_err_to_name(end_err), (uint32_t)received);
        polling_start();
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OTA end failed", 13);
    }
    /* esp_ota_end only validates the image; explicitly switch boot partition. */
    esp_err_t boot_err = esp_ota_set_boot_partition(update_partition);
    if (boot_err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %d (%s)", (int)boot_err, esp_err_to_name(boot_err));
        polling_start();
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_send(req, "OTA set boot failed", 16);
    }
    ESP_LOGI(TAG, "OTA end OK, total %u bytes, restarting", (uint32_t)received);
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_send(req, "OTA OK, rebooting", 13);
    esp_restart();
    return ESP_OK;
}

static esp_err_t wildcard_handler(httpd_req_t *req)
{
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    return httpd_resp_send(req, NULL, 0);
}

static httpd_handle_t s_server = NULL;

void web_ui_register_handlers(void)
{
    httpd_uri_t root = { .uri = "/", .method = HTTP_GET, .handler = root_handler };
    httpd_register_uri_handler(s_server, &root);

    httpd_uri_t status = { .uri = "/status.json", .method = HTTP_GET, .handler = status_json_handler };
    httpd_register_uri_handler(s_server, &status);

    httpd_uri_t ping = { .uri = "/ping", .method = HTTP_GET, .handler = ping_handler };
    httpd_register_uri_handler(s_server, &ping);

    httpd_uri_t poll = { .uri = "/poll", .method = HTTP_POST, .handler = poll_handler };
    httpd_register_uri_handler(s_server, &poll);

    httpd_uri_t toggle = { .uri = "/toggle", .method = HTTP_POST, .handler = toggle_handler };
    httpd_register_uri_handler(s_server, &toggle);

    httpd_uri_t reset = { .uri = "/reset", .method = HTTP_POST, .handler = reset_handler };
    httpd_register_uri_handler(s_server, &reset);

    httpd_uri_t version = { .uri = "/version", .method = HTTP_GET, .handler = version_handler };
    httpd_register_uri_handler(s_server, &version);

    httpd_uri_t ota = { .uri = "/ota", .method = HTTP_POST, .handler = ota_handler };
    httpd_register_uri_handler(s_server, &ota);

    httpd_uri_t raw = { .uri = "/raw", .method = HTTP_POST, .handler = raw_handler };
    httpd_register_uri_handler(s_server, &raw);

    httpd_uri_t raw_all = { .uri = "/raw_all", .method = HTTP_POST, .handler = raw_all_handler };
    httpd_register_uri_handler(s_server, &raw_all);

    httpd_uri_t raw_baud_all = { .uri = "/raw_baud_all", .method = HTTP_POST, .handler = raw_baud_all_handler };
    httpd_register_uri_handler(s_server, &raw_baud_all);

    httpd_uri_t write = { .uri = "/write", .method = HTTP_POST, .handler = write_handler };
    httpd_register_uri_handler(s_server, &write);

    httpd_uri_t jk_bms = { .uri = "/jk_bms", .method = HTTP_GET, .handler = jk_bms_handler };
    httpd_register_uri_handler(s_server, &jk_bms);

    httpd_uri_t controls = { .uri = "/controls", .method = HTTP_GET, .handler = controls_handler };
    httpd_register_uri_handler(s_server, &controls);

    httpd_uri_t mqtt_config = { .uri = "/mqtt_config", .method = HTTP_POST, .handler = mqtt_config_handler };
    httpd_register_uri_handler(s_server, &mqtt_config);

    httpd_uri_t mqtt_connect = { .uri = "/mqtt_connect", .method = HTTP_POST, .handler = mqtt_connect_handler };
    httpd_register_uri_handler(s_server, &mqtt_connect);

    httpd_uri_t mqtt_disconnect = { .uri = "/mqtt_disconnect", .method = HTTP_POST, .handler = mqtt_disconnect_handler };
    httpd_register_uri_handler(s_server, &mqtt_disconnect);

    httpd_uri_t wifi_config = { .uri = "/wifi_config", .method = HTTP_POST, .handler = wifi_config_handler };
    httpd_register_uri_handler(s_server, &wifi_config);

    httpd_uri_t mqtt_status = { .uri = "/mqtt_status", .method = HTTP_GET, .handler = mqtt_status_handler };
    httpd_register_uri_handler(s_server, &mqtt_status);

    httpd_uri_t jk_connect = { .uri = "/jk_bms_connect", .method = HTTP_POST, .handler = jk_bms_connect_handler };
    httpd_register_uri_handler(s_server, &jk_connect);

    httpd_uri_t poll_start = { .uri = "/poll_start", .method = HTTP_POST, .handler = poll_start_handler };
    esp_err_t start_err = httpd_register_uri_handler(s_server, &poll_start);
    if (start_err != ESP_OK) ESP_LOGE(TAG, "/poll_start register failed: %d (%s)", (int)start_err, esp_err_to_name(start_err));

    httpd_uri_t poll_stop = { .uri = "/poll_stop", .method = HTTP_POST, .handler = poll_stop_handler };
    esp_err_t stop_err = httpd_register_uri_handler(s_server, &poll_stop);
    if (stop_err != ESP_OK) ESP_LOGE(TAG, "/poll_stop register failed: %d (%s)", (int)stop_err, esp_err_to_name(stop_err));

    httpd_uri_t wildcard = {
        .uri = "/*",
        .method = HTTP_GET,
        .handler = wildcard_handler,
    };
    esp_err_t wild_err = httpd_register_uri_handler(s_server, &wildcard);
    if (wild_err != ESP_OK) {
        ESP_LOGE(TAG, "wildcard register failed: %d (%s)", (int)wild_err, esp_err_to_name(wild_err));
    }
}

void web_ui_init(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = WEB_PORT;
    config.stack_size = 32768;
    config.max_uri_handlers = 32; /* default is 8; we register 22 handlers */
    config.recv_wait_timeout = 120; /* OTA uploads are slow on the AP */
    config.send_wait_timeout = 120;
    config.uri_match_fn = httpd_uri_match_wildcard;
    if (httpd_start(&s_server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start HTTP server");
        return;
    }
    web_ui_register_handlers();
    ESP_LOGI(TAG, "HTTP server started on port %d", WEB_PORT);
}
