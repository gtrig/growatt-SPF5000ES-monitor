# Web UI

HTTP server on port 80 (`WEB_PORT`), `web_ui.c`.

## Handlers

| Endpoint | Method | Purpose |
|---|---|---|
| `/` | GET | Dashboard HTML. Polls `/status.json` and `/jk_bms` every 5 s, skips polling while the page is hidden, and fetches `/version` once. Shows an inverter power-flow diagram, inverter metrics including consumption in watts, named Growatt faults and warnings, live JK-BMS data, and the last 5 errors kept on the device. Battery voltage, SOC, and charge direction come from the JK-BMS. BMS errors are shown by name, with the hex mask beside them. JK data is treated as stale after 15 s without an update. |
| `/registers` | GET | Input 0-97 and holding 0-112 tables. The last input block is labeled 90-97. Energy high words are shown as kWh. Input 40, 41, and 42 are decoded as the fault code and warning bits. Input 42 is named Warning bit high and input 44 is named DTC. |
| `/controls` | GET | Controls page. Groups the SPF 5000 ES settings and uses the manual names, including Solar battery utility (SBU) and Solar utility battery (SUB). Loads holding values from `/controls.json`. |
| `/settings` `/jk-bms` `/diagnostics` `/metrics` | GET | Settings, JK-BMS, Diagnostics, and Metrics pages. Settings holds the device identifier, device PIN, MQTT, Syslog, and Wi-Fi forms. `/wifi` and `/mqtt` redirect to `/settings`. |
| `/app.css` `/app.js` | GET | Shared UI assets |
| `/ping` | GET | `pong` |
| `/status.json` | GET | Polling state, input 0-97, holding 0-112, `holding_ext_valid`, `device_id`, status/charge/battery text, last request/response, log, `device_time`, `error_log` with the last 5 inverter and JK-BMS errors, and (1.3.0-rc9) `boot_count`, `rollback_count`, `ota_state`, `mark_valid_done`, `health_ok`, `health_reason`, `last_panic_*`. Returns 500 if the JSON would truncate. |
| `/poll` | POST | Request one poll cycle (async) |
| `/poll_start` / `/poll_stop` | POST | Start / stop polling (persisted) |
| `/toggle` | POST | Toggle holding 0 (`0x0000` / `0x0100`). `ENABLE_WRITE_TEST=1` — see `/write` above. |
| `/reset` | POST | `esp_restart()`. Used by Restart ESP on Controls and Reboot on Diagnostics. |
| `/version` | GET | `{"version": ..., "ui": "1.3.1", "partition": ..., "offset": ..., "size": ..., "boot_count": ..., "rollback_count": ..., "ota_state": ..., "health_ok": ..., "health_reason": ..., "last_panic_count": ..., "last_panic_reason": ..., "last_panic_task": ..., "last_panic_pc": ..., "last_panic_uptime_ms": ...}` (1.3.1). Bump `ESPGROWATT_VERSION` in `config.h` and the header text whenever the firmware or UI changes. |
| `/ota` | POST | Firmware upload (see [ota.md](ota.md)) |
| `/diagnostics` | GET | Diagnostics page with raw capture, a Reboot button, TCP debug at the current hostname `:1234`, the last 5 device errors, and the recent log. Reboot posts `/reset`. |
| `/raw` | POST | Raw RX capture |
| `/raw_all` / `/raw_baud_all` | POST | Exhaustive raw capture |
| `/write` | POST | `?addr=&value=` holding register write (polling enabled, device PIN required). Standby-only and lithium rules are enforced. `ENABLE_WRITE_TEST=1`, so `write_holding_setting()` returns 503 only when disabled. |
| `/jk_bms` | GET | JK-BMS JSON state, including settings used by the configuration form. `online` is true only if the last update is under 15 s. |
| `/jk_bms_connect` | POST | `?mac=AA:BB:CC:DD:EE:FF` — connect, enable, persist MAC |
| `/jk_bms_disconnect` | POST | Disconnect JK-BMS, persist disabled, stop auto-reconnect |
| `/jk_bms_config` | POST | `?key=&value=` write one JK-BMS setting. Keys cover the grouped controls and numeric settings on `/jk-bms`, including charge/discharge/balancer/heating switches, protection limits, and the device-info times. |
| `/jk_settings` / `/jk_info` | POST | Request the settings or device-info frame again |
| `/jk_bms_scan_start` / `/jk_bms_scan_stop` | POST | Start or stop a BLE discovery scan |
| `/jk_bms_scan` | GET | Scan results. Device names and the connected MAC are JSON-escaped. Returns 500 if the JSON would truncate. |
| `/jk_bms_scan_connect` | POST | `?index=` connect to a scan result and persist that MAC |
| `/controls.json` | GET | Holding 0-112 JSON, plus output/charge config, charge currents, battery type, and Modbus address |
| `/mqtt_config` | POST | `?host=&port=&user=&password=&topic=&growatt_topic=&jk_topic=&use_tls=` — configure + start. Empty topic prefixes and Growatt/JK collisions are rejected with `400 Bad Request`; bare defaults (`growatt`/`jk-bms`) are warned (not rejected) and the response warns when both are bare defaults. The default MQTT password `test1234` is flagged in the log when set — change it on first setup. |
| `/mqtt_connect` / `/mqtt_disconnect` | POST | Start / stop MQTT |
| `/mqtt_status` | GET | MQTT config, connected state, `use_tls`, JK MAC/enabled. Also returns `default_growatt_topic`, `default_jk_topic`, `both_default_topics`, `default_mqtt_password`, `suggested_growatt_topic`, `suggested_jk_topic` (device-unique suggestion: `growatt-<device_id>` or `growatt-<STA MAC hex>`), and `warnings` (advisory only — bare defaults / default password do not change published topics), plus diagnostic counters: `publish_attempts`, `publish_success`, `publish_failed`, `publish_dropped_disconnected`, `reconnect_attempts`, `disconnects`, `errors`, `last_connect_ms`, `last_disconnect_ms`, `last_publish_ms`, `next_retry_ms`, `started`, `pending`, and (1.3.0-rc9) OTA pause diagnostics: `ota_paused`, `last_ota_pause_ms`, `last_ota_resume_ms`, `publish_attempts_during_ota`. |
| `/syslog_config` | POST | `?host=&port=&tag=&enabled=&level=` — persist syslog config (defaults `10.0.0.2:5514`, tag `ESPGrowatt`, level INFO=1; `level=0` DEBUG, `1` INFO, `2` WARN, `3` ERROR). PIN-protected; no reboot; calls `syslog_client_update_config()`. The Settings Syslog card (`renderSyslog()` / `saveSyslog()` in `app.js`, form `syslog-form`, fields `syslog-host`/`syslog-port`/`syslog-tag`/`syslog-level`/`syslog-enabled`, button `btn-syslog-save`, status `syslog-status`) builds the same query and calls this endpoint via `postFetch()` (PIN prompt included), and refreshes `syslog-status` from `GET /syslog_status`. Port must be 1-65535. |
| `/syslog_status` | GET | Syslog config and counters: `enabled`, `compile_enabled` (`SYSLOG_ENABLED`), `host`, `port`, `tag`, `level`, `hostname`, `sent`, `dropped`, `queued`, `resolve_failed`, `send_failed`, `queue_drops`, `dropped_not_started`, `dropped_disabled`, `dropped_queue_full`, `dropped_no_work_buffers`, `gated`, `poll_failures`, `wifi_disconnects`, `mqtt_disconnects`. The Settings Syslog card fetches this in `pollAll()` (gated by `$('syslog-host')`) and renders `host:port`, `tag`, `level`, `sent`/`dropped`/`queued` into `syslog-status`. Display also exposes `GET /syslog_status` (no PIN, LAN only) and `POST /syslog_config` (no PIN — LAN only, port 1–65535) with the same detailed counters (display hostname is always `GRWDisplay`). |
| `/wifi_status` | GET | STA/AP mode, SSID, and IP (`sta_ip`, `sta_ssid`, `ap_ssid`, `sta_enabled`). Strings are JSON-escaped. The Settings Wi-Fi page (`renderWifi` in `app.js`) shows `wifi-sta` as `Connected <ip>` and `wifi-current` as `Home Wi-Fi: <ssid> · <ip>` in STA mode, or `Access point: <ap_ssid> · 192.168.4.1` in AP mode. |
| `/wifi_config` | POST | `?ssid=&password=&channel=&max_sta=&enabled=&open=` — persist, `esp_restart()`. Blank password keeps the saved one. `open=1` stores an empty password for an open network. |
| `/device_id` | POST | `?id=` — persist the header name. Empty clears it. Does not reboot. |
| `/wifi_scan_start` | POST | Start an async nearby-network scan. SoftAP switches to AP+STA for the scan. |
| `/wifi_scan` | GET | `{"scanning":...,"count":...,"error":"...","networks":[{"ssid","rssi","channel","auth","bssid","open"}]}` |
| `/pin_status` | GET | `{"set": true/false}`. The PIN itself is not returned. |
| `/pin` | POST | `?pin=` sets the first PIN without a PIN. Later changes require `X-ESPGrowatt-Pin`. Length 4-31. |
| `/poll_interval` | POST | `?interval=` milliseconds, clamped to 2000-60000 |
| `/*` | GET | 302 redirect to `http://<current Host>/` |

GET stays open. Until a PIN is set, other POST handlers return 401
`Set a device PIN first`. After that, state-changing POST handlers
require header `X-ESPGrowatt-Pin` and return 401 `PIN required` when
it is missing or wrong. The Settings page sets or changes the PIN.
Later mutations prompt for the PIN if this browser tab does not already
have it, store it in `sessionStorage`, and send it on mutations.
`max_uri_handlers` is 59.

`/status.json` also returns `poll_successes`, `poll_failures`, and
`last_poll_duration_ms` alongside existing `poll_count` / `failure_count`.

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
`url_decode_inplace()` only reads the two hex digits when both exist —
a trailing `%` is left untouched instead of reading past the string end.
The OTA handler's dead `received != expected` check after the receive
loop was removed, and `esp_ota_end()` failure does not call
`esp_ota_abort()` again (the handle is already freed). The OTA handler
calls `ota_finalize_begin_ota()` before the receive loop and
`ota_finalize_begin()` after it, so `esp_ota_begin()` /
`esp_ota_end()` / `esp_ota_set_boot_partition()` run from the
internal-DRAM finalizer task rather than the httpd task (see
[ota.md](ota.md)). `write_holding_setting()` returns 503 when
`ENABLE_WRITE_TEST` is 0, before calling `inverter_write_holding()`.
`ENABLE_WRITE_TEST` is `1`, so writes proceed when polling is enabled
and the device PIN is supplied. The Wi-Fi failsafe (`FAILSAFE_OUTPUT`,
see [configuration.md](configuration.md)) is the only automatic
re-enable path: it queues `holding[0] = 0x0000` via
`inverter_write_holding_async()` on Wi-Fi failure only, not on `/toggle`
or `/write` requests.
