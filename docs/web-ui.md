# Web UI

HTTP server on port 80 (`WEB_PORT`), `web_ui.c`.

## Handlers

| Endpoint | Method | Purpose |
|---|---|---|
| `/` | GET | Dashboard HTML. Polls `/status.json` and `/jk_bms` every 2 s and shows an inverter power-flow diagram, inverter metrics including consumption in watts, and live JK-BMS data. Battery voltage, SOC, and charge direction come from the JK-BMS. |
| `/ping` | GET | `pong` |
| `/status.json` | GET | Polling state, input array, holding 0-112, `holding_ext_valid`, `device_id`, status/charge/battery text, last request/response, log |
| `/poll` | POST | Request one poll cycle (async) |
| `/poll_start` / `/poll_stop` | POST | Start / stop polling (persisted) |
| `/toggle` | POST | Toggle holding 0 (`0x0000` / `0x0100`), only if `ENABLE_WRITE_TEST` |
| `/reset` | POST | `esp_restart()`. Used by Restart ESP on Controls and Reboot on Diagnostics. |
| `/version` | GET | `{"version": ..., "ui": "1.0.17", "partition": ..., "offset": ..., "size": ...}`. Bump `ESPGROWATT_VERSION` in `config.h` and the footer text whenever the firmware or UI changes. The footer shows the version on the right. |
| `/ota` | POST | Firmware upload (see [ota.md](ota.md)) |
| `/diagnostics` | GET | Diagnostics page with raw capture, a Reboot button, and the recent log. Reboot posts `/reset`. |
| `/raw` | POST | Raw RX capture |
| `/raw_all` / `/raw_baud_all` | POST | Exhaustive raw capture |
| `/write` | POST | `?addr=&value=` holding register write (polling enabled) |
| `/jk-bms` | GET | JK-BMS page with live cell data and a configuration form grouped into controls, battery, voltages, charge requests, currents, balancing, temperatures, heating, sleep, and emergency. The form loads after settings and device info arrive and writes one changed value at a time through `/jk_bms_config`. |
| `/jk_bms` | GET | JK-BMS JSON state, including settings used by the configuration form |
| `/jk_bms_connect` | POST | `?mac=AA:BB:CC:DD:EE:FF` — connect, enable, persist MAC |
| `/jk_bms_disconnect` | POST | Disconnect JK-BMS, persist disabled, stop auto-reconnect |
| `/jk_bms_config` | POST | `?key=&value=` write one JK-BMS setting. Keys cover the grouped controls and numeric settings on `/jk-bms`, including charge/discharge/balancer/heating switches, protection limits, and the device-info times. |
| `/controls` | GET | Holding 0-112 JSON. The Controls page groups the SPF 5000 ES settings and uses the manual names, including Solar battery utility (SBU) and Solar utility battery (SUB). |
| `/mqtt_config` | POST | `?host=&port=&user=&password=&topic=&growatt_topic=&jk_topic=&use_tls=` — configure + start |
| `/mqtt_connect` / `/mqtt_disconnect` | POST | Start / stop MQTT |
| `/mqtt_status` | GET | MQTT config + connected state, JK MAC/enabled |
| `/wifi` | GET | Wi-Fi page. The Device identifier card saves a header name with `POST /device_id` and does not reboot. |
| `/wifi_config` | POST | `?ssid=&password=&channel=&max_sta=&enabled=&open=` — persist, `esp_restart()`. Blank password keeps the saved one. `open=1` stores an empty password for an open network. |
| `/device_id` | POST | `?id=` — persist the header name. Empty clears it. Does not reboot. |
| `/wifi_scan_start` | POST | Start an async nearby-network scan. SoftAP switches to AP+STA for the scan. |
| `/wifi_scan` | GET | `{"scanning":...,"count":...,"error":"...","networks":[{"ssid","rssi","channel","auth","bssid","open"}]}` |
| `/*` | GET | 302 redirect to `http://192.168.4.1/` |

`max_uri_handlers` is 54.

## Dashboard mockup

`ui/dashboard_design.html` is a self-contained approval-gate mockup,
not live firmware. It previews: status banner, metric cards, input/holding
tables, controls (poll, toggle holding 0 confirm disabled, reset, OTA),
MQTT section (broker config, topic-prefix preview, publish preview,
subscribe commands), Wi-Fi config, JK-BMS section, diagnostics.

## Query helpers

`httpd_get_query_int()` / `httpd_get_query_str()` use
`httpd_req_get_url_query_str()` + `httpd_query_key_value()`.
`httpd_get_query_string` / `httpd_query_param_*` do not exist in ESP-IDF 5.5.
