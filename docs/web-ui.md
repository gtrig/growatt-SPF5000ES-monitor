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
| `/status.json` | GET | Polling state, input 0-97, holding 0-112, `holding_ext_valid`, `device_id`, status/charge/battery text, last request/response, log, `device_time`, and `error_log` with the last 5 inverter and JK-BMS errors. Returns 500 if the JSON would truncate. |
| `/poll` | POST | Request one poll cycle (async) |
| `/poll_start` / `/poll_stop` | POST | Start / stop polling (persisted) |
| `/toggle` | POST | Toggle holding 0 (`0x0000` / `0x0100`). Enabled in v1.1.13 (`ENABLE_WRITE_TEST=1`, v1.1.2, P0-4 enforcement unchanged) — see `/write` above. |
| `/reset` | POST | `esp_restart()`. Used by Restart ESP on Controls and Reboot on Diagnostics. |
| `/version` | GET | `{"version": ..., "ui": "1.2.8", "partition": ..., "offset": ..., "size": ...}`. Bump `ESPGROWATT_VERSION` in `config.h` and the header text whenever the firmware or UI changes. v1.2.8 fixes the syslog stack-overflow boot loop in both projects (heap-allocated scratch buffers, no `record[2048]` on the main-task stack; see [configuration.md](configuration.md)). v1.2.7 adds a Syslog card on Settings (between MQTT and Wi-Fi) populated from `GET /syslog_status` via `renderSyslog()` and saved via `saveSyslog()` to `POST /syslog_config`; it does not reboot, unlike Wi-Fi. v1.2.6 ports `ota_finalize` to the inverter: `esp_ota_begin()`, `esp_ota_end()`, and `esp_ota_set_boot_partition()` run from a 16 KiB internal-DRAM finalizer task (blocking, 30 s timeout, abort on timeout), `esp_ota_write()` stays on the httpd task, and `web_ui_init()` sets only `stack_size = 32768` with no `MALLOC_CAP_SPIRAM` (see [ota.md](ota.md)). v1.2.5 adds Structured Data to the syslog record (real Proc ID, monotonic `MSG-%06lu` Msg ID, `[syslog@32473 ...]` element; see [configuration.md](configuration.md#syslog-v125-both-projects)). v1.2.4 fixes the `syslog_scrub()` infinite loop in both projects (see [configuration.md](configuration.md#syslog-v125-both-projects)). v1.2.3 fixes the syslog RFC 5424 severity/priority mapping (DEBUG `<15>1`, INFO `<14>1`, WARN `<12>1`, ERROR `<11>1`, facility 1; unknown levels default to WARN `<12>1`). v1.2.2 changes the syslog default host to `10.0.0.2` and migrates a stored legacy `logs.arctosweblabs.gr` host on first boot. v1.2.1 forwards INFO/DEBUG to syslog (default INFO=1, throttled metrics diagnostics) via `POST /syslog_config` and `GET /syslog_status` (see below). v1.2.0 adds syslog (RFC 5424 UDP), fixes the syslog `s_started` race, and moves the version from the footer to the right side of the header menu on all six pages (`.header-version` in `app.css`, `.fw-version` updated by `app.js` from `/version`). v1.1.14 reduces the AP retry reboot from 30 minutes to 5 minutes and adds the `FAILSAFE_OUTPUT`-gated Wi-Fi failsafe: on STA failure only, `wifi_failsafe_reenable_output()` queues `holding[0] = 0x0000` when output is disabled. v1.1.13 enables `ENABLE_WRITE_TEST=1` (writes allowed, PIN-gated) and stamps the six page footers. v1.1.12 fixes the broker connect (init after `settings_load`, preserved credentials, MQTT 3.1.0). v1.1.10 (P1-10) fixes a first-online MQTT publish-burst crash by locking topic-prefix snapshots and `handle`/`connected` under `mqtt_lock` and making `s_mqtt_mutex` creation atomic. v1.1.9 (P1-9) fixes the `.231` JK-BMS notify / MQTT enabled stuck state (10 s notify timeout, 5 handshake tries, `enabled` preserved across init). v1.1.8 (P1-8) defers MQTT start until Wi-Fi STA has an IP (or AP fallback) and serializes init/start/stop with a mutex, fixing the v1.1.7 `.231` crash-loop; see [configuration.md](configuration.md) and [mqtt.md](mqtt.md). v1.1.7 (P1-5) validates topic prefixes on `POST /mqtt_config` (rejects empty/colliding growatt/jk prefixes, warns on bare defaults) and adds warning/suggestion fields to `GET /mqtt_status`; see [configuration.md](configuration.md) and [mqtt.md](mqtt.md). v1.1.6 (P1-3) adds explicit MQTT reconnect/backoff (5 s -> 10 s -> 30 s) and retained offline JK state; see [configuration.md](configuration.md) and [mqtt.md](mqtt.md). v1.1.5 (P1-2) locks `g_state` access in httpd handlers and `settings_save_*()` (snapshot under `app_state_lock()`), and protects `s_write_pending`/`done`/`async` with a single lock; see [configuration.md](configuration.md). v1.1.4 (P1-1) adds Modbus write echo/header-scan protection, a global 900 ms gap tracked in the Modbus layer, and partial-chunk staleness handling in `poll_once()`; see [configuration.md](configuration.md). |
| `/ota` | POST | Firmware upload (see [ota.md](ota.md)) |
| `/diagnostics` | GET | Diagnostics page with raw capture, a Reboot button, TCP debug at the current hostname `:1234`, the last 5 device errors, and the recent log. Reboot posts `/reset`. |
| `/raw` | POST | Raw RX capture |
| `/raw_all` / `/raw_baud_all` | POST | Exhaustive raw capture |
| `/write` | POST | `?addr=&value=` holding register write (polling enabled, device PIN required). Standby-only and lithium rules are enforced. Writes are enabled in v1.1.13 (`ENABLE_WRITE_TEST=1`; v1.1.2, P0-4 — `write_holding_setting()` returns 503 only when disabled). |
| `/jk_bms` | GET | JK-BMS JSON state, including settings used by the configuration form. `online` is true only if the last update is under 15 s. |
| `/jk_bms_connect` | POST | `?mac=AA:BB:CC:DD:EE:FF` — connect, enable, persist MAC |
| `/jk_bms_disconnect` | POST | Disconnect JK-BMS, persist disabled, stop auto-reconnect |
| `/jk_bms_config` | POST | `?key=&value=` write one JK-BMS setting. Keys cover the grouped controls and numeric settings on `/jk-bms`, including charge/discharge/balancer/heating switches, protection limits, and the device-info times. |
| `/jk_settings` / `/jk_info` | POST | Request the settings or device-info frame again |
| `/jk_bms_scan_start` / `/jk_bms_scan_stop` | POST | Start or stop a BLE discovery scan |
| `/jk_bms_scan` | GET | Scan results. Device names and the connected MAC are JSON-escaped. Returns 500 if the JSON would truncate. |
| `/jk_bms_scan_connect` | POST | `?index=` connect to a scan result and persist that MAC |
| `/controls.json` | GET | Holding 0-112 JSON, plus output/charge config, charge currents, battery type, and Modbus address |
| `/mqtt_config` | POST | `?host=&port=&user=&password=&topic=&growatt_topic=&jk_topic=&use_tls=` — configure + start. v1.1.7 (P1-5): empty topic prefixes and Growatt/JK collisions are rejected with `400 Bad Request`; bare defaults (`growatt`/`jk-bms`) are warned (not rejected) and the response warns when both are bare defaults. The default MQTT password `test1234` is flagged in the log when set — change it on first setup. |
| `/mqtt_connect` / `/mqtt_disconnect` | POST | Start / stop MQTT |
| `/mqtt_status` | GET | MQTT config, connected state, `use_tls`, JK MAC/enabled. v1.1.7 (P1-5): also returns `default_growatt_topic`, `default_jk_topic`, `both_default_topics`, `default_mqtt_password`, `suggested_growatt_topic`, `suggested_jk_topic` (device-unique suggestion: `growatt-<device_id>` or `growatt-<STA MAC hex>`), and `warnings` (advisory only — bare defaults / default password do not change published topics). |
| `/syslog_config` | POST | `?host=&port=&tag=&enabled=&level=` — persist syslog config (defaults `10.0.0.2:5514` in v1.2.2, unchanged in v1.2.4, v1.2.5, v1.2.6, v1.2.7, and v1.2.8 — v1.2.7 only adds the Settings UI card, v1.2.8 only fixes the syslog stack overflow, the backend is unchanged; tag `ESPGrowatt`, level INFO=1 in v1.2.1; `level=0` DEBUG, `1` INFO, `2` WARN, `3` ERROR). PIN-protected like `POST /mqtt_config` / `POST /wifi_config`; no reboot; calls `syslog_client_update_config()`. The Settings Syslog card (`renderSyslog()` / `saveSyslog()` in `app.js`, form `syslog-form`, fields `syslog-host`/`syslog-port`/`syslog-tag`/`syslog-level`/`syslog-enabled`, button `btn-syslog-save`, status `syslog-status`) builds the same query and calls this endpoint via `postFetch()` (PIN prompt included), and refreshes `syslog-status` from `GET /syslog_status`. Port must be 1-65535. In v1.2.4 (and v1.2.3), syslog priority is computed from `level` (facility 1: DEBUG `<15>1`, INFO `<14>1`, WARN `<12>1`, ERROR `<11>1`). v1.2.5 adds Structured Data to the syslog record: a real Proc ID (last two MAC bytes, never `-`), a monotonic `MSG-%06lu` Msg ID, and one `[syslog@32473 level="..." tag="..." host="..." port="..."]` element before the MSG. v1.2.4 fixes the `syslog_scrub()` infinite loop: a key is only redacted when immediately followed by `=`, and the search advances past the redacted value instead of rescanning from the message start. |
| `/syslog_status` | GET | Syslog config and counters: `enabled`, `compile_enabled` (`SYSLOG_ENABLED`), `host`, `port`, `tag`, `level`, `sent`, `dropped`, `queued`. The v1.2.7 Settings Syslog card fetches this in `pollAll()` (gated by `$('syslog-host')`) and renders `host:port`, `tag`, `level`, `sent`/`dropped`/`queued` into `syslog-status`. Display also exposes `GET /syslog_status` (no PIN, LAN only) and, in v1.2.2, `POST /syslog_config` (no PIN — LAN only, port 1–65535, unchanged in v1.2.4, v1.2.5, v1.2.6, v1.2.7, and v1.2.8). |
| `/wifi_status` | GET | STA/AP mode, SSID, and IP (`sta_ip`, `sta_ssid`, `ap_ssid`, `sta_enabled`). Strings are JSON-escaped. The Settings Wi-Fi page (`renderWifi` in `app.js`) shows `wifi-sta` as `Connected <ip>` and `wifi-current` as `Home Wi-Fi: <ssid> · <ip>` in STA mode, or `Access point: <ap_ssid> · 192.168.4.1` in AP mode. |
| `/wifi_config` | POST | `?ssid=&password=&channel=&max_sta=&enabled=&open=` — persist, `esp_restart()`. Blank password keeps the saved one. `open=1` stores an empty password for an open network. |
| `/device_id` | POST | `?id=` — persist the header name. Empty clears it. Does not reboot. |
| `/wifi_scan_start` | POST | Start an async nearby-network scan. SoftAP switches to AP+STA for the scan. |
| `/wifi_scan` | GET | `{"scanning":...,"count":...,"error":"...","networks":[{"ssid","rssi","channel","auth","bssid","open"}]}` |
| `/pin_status` | GET | `{"set": true/false}`. The PIN itself is not returned. |
| `/pin` | POST | `?pin=` sets the first PIN without a PIN. Later changes require `X-ESPGrowatt-Pin`. Length 4-31. |
| `/poll_interval` | POST | `?interval=` milliseconds, clamped to 2000-60000 |
| `/*` | GET | 302 redirect to `http://<current Host>/` |

GET stays open. Until a PIN is set, other POST handlers return 401 `Set a device PIN first`. After that, state-changing POST handlers require header `X-ESPGrowatt-Pin` and return 401 `PIN required` when it is missing or wrong. The Settings page sets or changes the PIN. Later mutations prompt for the PIN if this browser tab does not already have it, store it in `sessionStorage`, and send it on mutations. `max_uri_handlers` is 59 (v1.1.15 adds `POST /syslog_config` and `GET /syslog_status`).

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
`url_decode_inplace()` (v1.1.1, P0-3) only reads the two hex digits when
both exist — a trailing `%` is left untouched instead of reading past the
string end. The OTA handler's dead `received != expected` check after the
receive loop was removed, and `esp_ota_end()` failure does not call
`esp_ota_abort()` again (the handle is already freed). In v1.2.6 the
OTA handler calls `ota_finalize_begin_ota()` before the receive loop
and `ota_finalize_begin()` after it, so `esp_ota_begin()` /
`esp_ota_end()` / `esp_ota_set_boot_partition()` run from the
internal-DRAM finalizer task rather than the httpd task (see
[ota.md](ota.md)).
`write_holding_setting()` (v1.1.2, P0-4) returns 503 when
`ENABLE_WRITE_TEST` is 0, before calling `inverter_write_holding()`. In
v1.1.13 `ENABLE_WRITE_TEST` is `1`, so writes proceed when polling is
enabled and the device PIN is supplied. In v1.1.14, the Wi-Fi failsafe
(`FAILSAFE_OUTPUT`, see `configuration.md`) is the only automatic
re-enable path: it queues `holding[0] = 0x0000` via
`inverter_write_holding_async()` on Wi-Fi failure only, not on `/toggle`
or `/write` requests.
