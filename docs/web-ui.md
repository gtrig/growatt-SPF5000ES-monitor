# Web UI

HTTP server on port 80 (`WEB_PORT`), `web_ui.c`.

## Handlers

| Endpoint | Method | Purpose |
|---|---|---|
| `/` | GET | Dashboard HTML. Polls `/status.json` and `/jk_bms` every 5 s, skips polling while the page is hidden, and fetches `/version` once. After the header, the Inverter power flow card is the first content: heading, flow graph, legend, story, then the three summary cards (what the inverter is doing, what is feeding the load, battery), then the flow note. The connection banner sits immediately under that card. The compact Dashboard heading and metrics note follow the banner. Then inverter metric cards and JK-BMS metric cards in two columns on phone widths below 640 px (2 columns from 640 px, 3 from 1024 px, 4 from 1280 px), including consumption in watts, named Growatt faults and warnings, live JK-BMS data, and the last 5 errors kept on the device. Battery voltage, SOC, and charge direction come from the JK-BMS. BMS errors are shown by name, with the hex mask beside them. JK data is treated as stale after 15 s without an update. |
| `/registers` | GET | Input 0-97 and holding 0-112 tables. The last input block is labeled 90-97. Energy high words are shown as kWh. Input 40, 41, and 42 are decoded as the fault code and warning bits. Input 42 is named Warning bit high and input 44 is named DTC. |
| `/controls` | GET | Controls page. Groups the SPF 5000 ES settings and uses the manual names, including Solar battery utility (SBU) and Solar utility battery (SUB). Loads holding values from `/controls.json`. |
| `/settings` `/jk-bms` `/diagnostics` `/metrics` | GET | Settings, JK-BMS, Diagnostics, and Metrics pages. Settings holds the device identifier, device PIN, MQTT, Syslog, and Wi-Fi forms. `/wifi` and `/mqtt` redirect to `/settings`. |
| `/app.css` `/app.js` `/i18n.js` | GET | Shared UI assets. `/i18n.js` holds English and Greek strings and the language cookie helpers. |
| `/ping` | GET | `pong` |
| `/status.json` | GET | Polling state, input 0-97, holding 0-112, `holding_ext_valid`, `device_id`, status/charge/battery text, last request/response, log, `device_time`, `error_log` with the last 5 inverter and JK-BMS errors, and (1.3.0-rc9) `boot_count`, `rollback_count`, `ota_state`, `mark_valid_done`, `health_ok`, `health_reason`, `last_panic_*`. Returns 500 if the JSON would truncate. |
| `/poll` | POST | Request one poll cycle (async) |
| `/poll_start` / `/poll_stop` | POST | Start / stop polling (persisted) |
| `/toggle` | POST | Toggle holding 0 (`0x0000` / `0x0100`). `ENABLE_WRITE_TEST=1` — see `/write` above. |
| `/reset` | POST | `esp_restart()`. Used by Restart ESP on Controls and Reboot on Diagnostics. |
| `/version` | GET | `version` (build), `ui` (`1.3.4` in source), `partition`, `offset`, `size` and [boot diagnostics](#boot-diagnostics). Returns 500 on truncation. The six HTML headers use `ESPGROWATT_VERSION` from `main/config.h`. |
| `/ota` | POST | Firmware upload (see [ota.md](ota.md)) |
| `/diagnostics` | GET | Diagnostics page with raw capture, a Reboot button, TCP debug at the current hostname `:1234`, the last 5 device errors, and the recent log. Reboot posts `/reset`. |
| `/raw` | POST | Raw RX capture |
| `/raw_all` / `/raw_baud_all` | POST | Exhaustive raw capture |
| `/write` | POST | `?addr=&value=` holding register write (polling enabled, device PIN required). Standby-only and lithium rules are enforced. `ENABLE_WRITE_TEST=1`, so `write_holding_setting()` returns 503 only when disabled. |
| `/jk_bms` | GET | JK-BMS JSON state, including settings used by the configuration form. `online` is true only if the last update is under 15 s. Also `time_to_full_h`, `time_to_empty_h`, `estimate_valid`, `trend_slope_pct_per_h`, `trend_sample_count`, gated by the same 15 s freshness (`-1`/`0`/`false` when stale). 1.3.2-rc6: hour fields are filled from a provisional slope as soon as ≥2 samples, a non-zero span, and fresh data exist, so they can be ≥ 0 while `estimate_valid` is still false. `estimate_valid` remains the strict flag (≥10 samples, ≥300 s span, \|slope\| ≥ 0.1 %/h). Slope and sample count remain visible while fresh. 1.3.2-rc9: MQTT publishes these same hour fields while JK is fresh. 1.3.2-rc10: provisional hours require \|slope\| ≥ 0.1 %/h; HTTP emits `-1` for non-finite or `> 1000` h values. 1.3.2-rc3: `last_update_ms` (age since last BLE update, milliseconds) is formatted with `%llu` to match the `unsigned long long` argument. |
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
| `/mqtt_status` | GET | MQTT config, connected state, `use_tls`, JK MAC/enabled. Also returns `default_growatt_topic`, `default_jk_topic`, `both_default_topics`, `default_mqtt_password`, `suggested_growatt_topic`, `suggested_jk_topic` (device-unique suggestion: `growatt-<device_id>` or `growatt-<STA MAC hex>`), and `warnings` (advisory only — bare defaults / default password do not change published topics), plus diagnostic counters: `publish_attempts`, `publish_success` ([queued, not acknowledged](mqtt.md#publishing-and-locking)), `publish_failed`, `publish_dropped_disconnected`, `reconnect_attempts`, `disconnects`, `errors`, `last_connect_ms`, `last_disconnect_ms`, `last_publish_ms`, `next_retry_ms`, `started`, `pending`, and (1.3.0-rc9) OTA pause diagnostics: `ota_paused`, `last_ota_pause_ms`, `last_ota_resume_ms`, `publish_attempts_during_ota`. |
| `/syslog_config` | POST | `?host=&port=&tag=&enabled=&level=` — persist syslog config (defaults `10.0.0.2:5514`, tag `ESPGrowatt`, level INFO=1; `level=0` DEBUG, `1` INFO, `2` WARN, `3` ERROR). PIN-protected; no reboot; calls `syslog_client_update_config()`. The Settings Syslog card (`renderSyslog()` / `saveSyslog()` in `app.js`, form `syslog-form`, fields `syslog-host`/`syslog-port`/`syslog-tag`/`syslog-level`/`syslog-enabled`, button `btn-syslog-save`, status `syslog-status`) builds the same query and calls this endpoint via `postFetch()` (PIN prompt included), and refreshes `syslog-status` from `GET /syslog_status`. Port must be 1-65535. |
| `/syslog_status` | GET | Syslog config and counters: `enabled`, `compile_enabled` (`SYSLOG_ENABLED`), `host`, `port`, `tag`, `level`, `hostname`, `sent`, `dropped`, `queued`, `resolve_failed`, `send_failed`, `queue_drops`, `dropped_not_started`, `dropped_disabled`, `dropped_queue_full`, `dropped_no_work_buffers`, `gated`, `poll_failures`, `wifi_disconnects`, `mqtt_disconnects`. The Settings Syslog card fetches this in `pollAll()` (gated by `$('syslog-host')`) and renders `host:port`, `tag`, `level`, `sent`/`dropped`/`queued` into `syslog-status`. Display also exposes `GET /syslog_status` (no PIN, LAN only) and `POST /syslog_config` (no PIN — LAN only, port 1–65535) with the same detailed counters (display hostname is always `GRWDisplay`). 1.3.2-rc5: inverter boot/panic diagnostics are replayed by the syslog worker on the first ungated send loop (`mqtt_client_wifi_ready()` true and not paused; AP mode counts as ready), so those boot lines are not queued during the Wi-Fi wait and are no longer sent only while syslog is not started. Other early `syslog_client_*` calls (watchdog init, CRC, Wi-Fi join) still occur before start and can increment `dropped_not_started`. After the `.231` OTA of `1.3.2-rc5`, `GET /syslog_status` reported enabled, host `10.0.0.2:5514`, level 0, hostname `Home`; `sent` was growing (297 at recheck), `dropped` 9, `queue_drops` 8, `dropped_not_started` 11, `send_failed` 1, `gated` 58, `wifi_disconnects` 0. Collector content was not readable, so the boot_diag syslog lines were not observed on the collector. |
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

## HTTP timeouts and browser polling

`web_ui_init()` sets `max_uri_handlers=59`, `max_open_sockets=10`
and `lru_purge_enable=true`. The httpd stack is 24 KiB (24576 bytes) in internal
DRAM. `sdkconfig.defaults` sets `CONFIG_LWIP_MAX_SOCKETS=20`.
Socket send and receive waits are **5 s per operation**, not a limit
on handler runtime. Only the [OTA upload body](ota.md#upload-inverter)
retries receive timeouts for up to 120 s of inactivity.

The browser schedules `pollAll()` every 5 s, skipping hidden pages,
overlapping polls and busy settings. Each cycle shares **one 8 s deadline**
across sequential JSON GETs, including reading response bodies. A stalled
fetch is aborted and requests with no time left are skipped. Standalone
`fetchJson()` calls get their own 8 s budget. `/version` is retried on
later cycles until it loads.

The Diagnostics page suppresses new polls and duplicate raw scans while
`/raw`, `/raw_all` or `/raw_baud_all` runs. A baud sweep can occupy
httpd for about 40 s. Polling resumes when the POST settles or the
60 s guard expires. The guard does not cancel the POST; the 8 s JSON
timeout is not a global timeout on writes, scans or OTA uploads.

## Boot diagnostics

Both `GET /version` and `GET /status.json` include:

- `boot_count`, `rollback_count`, `ota_state`, `mark_valid_done`,
  `health_ok` and `health_reason`.
- `reset_reason` and `reset_reason_code`: the cause of this boot from
  `esp_reset_reason()`, independent of any stored panic.
- `last_panic_count`, `last_panic_reason` and `last_panic_pc` from the
  [boot cache](persistence.md#boot--panic-keys). `panic_storage_err` is
  zero on success, otherwise the boot-time storage error.
  `panic_saved_this_boot` means a new record was committed this boot.
  A watchdog can reset the device without leaving a capture. The last
  saved panic may be older than the most recent reset.
- Compatibility fields `last_panic_task` (`"(none)"`),
  `last_panic_uptime_ms`, `last_panic_free_heap` and
  `last_panic_largest_free` (zero) are not measured in panic context.

Only `GET /version` adds:

- `last_panic_generation`, `last_panic_description`, `last_panic_core`,
  `last_panic_exception` and `last_panic_sp`.
- `prev_breadcrumb`: the previous boot's last valid RTC sample (`seq`,
  `uptime_ms`, `free_heap`, `largest_free`, `action`), or `null` if
  unavailable. `action` is the polling task's last
  [recorded stage](configuration.md#panic-logging). This is not
  necessarily a snapshot of a panic.
- `heap_internal_8bit`: internal byte-addressable heap in bytes, excluding
  PSRAM. `free` is current free space, `minimum_free` the allocator's
  low-water value and `largest_free` the largest contiguous free block.
- `stack_hwm_bytes`: minimum unused stack in **bytes**, not words.
  `httpd` is measured during the request. `polling`, `jk_bms` and
  `syslog` sample themselves at most once every 5 s; `-1` means no
  sample yet, including tasks that never started.

`/status.json` also returns `poll_successes`, `poll_failures`, and
`last_poll_duration_ms` alongside existing `poll_count` / `failure_count`.
In `1.3.2-rc1` the `status_json_handler` diagnostic tail was fixed:
`%%s` literals for `health_reason` / `last_panic_reason` / `last_panic_task`
are now `%s`, and the `last_poll_ms` / `poll_successes` / `poll_failures`
/ `last_poll_duration_ms` arguments are passed in format order (poll age
first), so `last_poll_ms` reports the age since the last poll start,
`poll_successes` / `poll_failures` report their counts, and
`last_poll_duration_ms` reports the last poll duration. The pre-fix
build emitted literal `%s` strings and shifted values between these
fields (e.g. `last_panic_count` receiving a pointer address).

## Navigation

All six pages share the `#main-nav` navigation tabs in the header. On
desktop widths (`>= 720px`), the tab bar stays visible inline as before.
On mobile widths `<= 719px` (`max-width:719px`), the six-page tabs
collapse into a hamburger button in the mobile header (`aria-label`
localized via `nav.menu` in English and Greek, `aria-expanded`, and
`aria-controls="main-nav"`). Tapping the button opens a dropdown drawer
with a backdrop and page scroll lock; selecting a tab, tapping outside,
pressing Escape, or widening the viewport past `719px` closes it.

## Language

All six pages share a header language select (`#ui-language`) with
English and Ελληνικά. The select has no visible Language/Γλώσσα
label. Its accessible name is `aria-label` / `data-i18n-aria="lang.label"`
(`Language` or `Γλώσσα` for assistive tech only). `main/web/i18n.js`
applies `data-i18n` labels and Greek register/status/fault names.
Greek UI strings keep the English word inverter (or Inverter /
inverters when the English source is a label or plural). The
selection is stored in cookie
`espgrowatt_lang=en|el` with `path=/`, `max-age=31536000`, and
`SameSite=Lax`, so a later visit to any page restores the same language.
Without that cookie the UI stays English. This is independent of inverter
LCD language holding register 15 on Controls. The source keeps
the unlabeled select and the English word inverter in Greek strings.
Dashboard browser check on `.231` (2026-12-29):
version `1.3.3`, flow card then banner, unlabeled language
select, Greek keeps the word Inverter. HTML was 1.3.3
(`#flow-card` before `#banner`, `i18n.js` present,
`#ui-language` present, no `lang-label`, `dash-bms-eta-dir`
present). The `/i18n.js` Greek strings used
`inverter`/`Inverter` and contain no `αντιστροφ`.

## Balancer on the dashboard and `/jk-bms`

Both pages use the existing five-second `GET /jk_bms` poll. The Balancer
row shows **Active** or **Idle** and signed current (e.g. `+0.527 A`).
The Balancer checkbox in Configuration enables the feature; it does
not indicate activity. When active, the row and cell markers identify
**estimated** high- and low-voltage cells only if both are unambiguous.
JK02_32S does not report which cells are actually being balanced.

Missing data, a failed poll, a disabled or disconnected BMS, or 15 s
without cell info clears the reading to `—` and removes the markers,
even if settings are still arriving. See the [JSON fields and
estimation rules](jk-bms-ble.md#live-balancing-get-jk_bms).

## Dashboard BMS ETA

The dashboard JK-BMS section (in `main/web_ui.c`, rendered by
`renderDashBms()` / `renderDashBmsEta()` in `main/web/app.js` from the
existing `GET /jk_bms` poll — no new fetch) has a dedicated **BMS ETA**
metric card next to BMS charge. It shows only one direction at a
time, as `Xh Ym`, rounded to the nearest minute (`0h 0m` when the
hour value is 0). Charging (`battery_current > 0.2` A) shows Full
and `time_to_full_h` (`dash-bms-eta-dir` / `dash-bms-eta`) when
that value is ≥ 0. Discharging (`battery_current < -0.2` A) shows
Empty and `time_to_empty_h`. The unused Full or Empty label is not
shown. Idle or offline hides the direction label and shows `—`.
The card does not require `estimate_valid`; provisional hours from
`GET /jk_bms` are enough. If the pack is charging or discharging
but the matching hour field is still `-1` (fewer than 2 samples,
or slope not yet in that direction), the matching Full or Empty
label stays and the time is `—`. Hours `> 1000` or non-finite also
show `—`. Historical `.231`
`GET /jk_bms` shortly after the first rc5 boot: online, SOC 36,
`time_to_full_h` -1, `time_to_empty_h` -1, `estimate_valid`
false, `trend_sample_count` 8. Last recorded
`GET /jk_bms` snapshots from the 1.3.2 verification remain
historical: `.231` online, SOC 37, current 28.4,
`time_to_full_h` 6.68, `estimate_valid` true; `.232` online,
SOC 40, current 33.31, `time_to_full_h` 3.0, `estimate_valid`
false.

## JK-BMS ETA card (`/jk-bms`)

The `/jk-bms` page (in `main/web_ui.c`, `PAGE_JKBMS_HTML`) shows a new
ETA card in the summary row, next to `jk-summary-soc` / `jk-summary-power`
/ `jk-summary-avg`, distinct from the dashboard BMS ETA card. It uses
IDs `jk-eta` (time to full / empty), `jk-eta-slope` (SOC trend), and
`jk-eta-samples` (trend sample count). Rendered by `renderJk()` in
`main/web/app.js` from the existing `GET /jk_bms` poll via `state.jk` —
no new fetch. When the BMS is `online`, it shows `ETA full Xh Ym` only
while charging (`battery_current > 0.2` A) using `time_to_full_h` if
that value is ≥ 0, or `ETA empty Xh Ym` only while discharging
(`battery_current < -0.2` A) using `time_to_empty_h` if that value is
≥ 0. There is no fallback to the other direction. Hours/minutes are
rounded to the nearest minute (`0h 0m` when the corresponding hour
value is 0). The card does not require `estimate_valid`. Slope is
shown as `trend_slope_pct_per_h` in `% /h` and the sample count as
`trend_sample_count` whenever the BMS is online and fresh data exists,
even if `estimate_valid` is false. When the data is stale or the BMS
is offline, `jk-eta` shows `—` and `jk-eta-slope` / `jk-eta-samples`
are cleared to `—`. Introduced in `1.3.2-rc1`.
Absurd hours show `—`.

## Dashboard mockup

`ui/inverter_state_mockup.html` mirrors the dashboard BMS ETA direction
rule: charging shows only Full, discharging shows only Empty,
idle/offline show `—` with no Full/Empty label, and a provisional
hour value is shown even when `estimate_valid` is false. The mockup header also previews the language select
with no visible Language label.
The mockup matches the live dashboard order: power-flow graph first
inside the Inverter power flow card, with the three summary cards
below the graph, then the connection banner, then the Dashboard
heading and metric cards. Dashboard metric cards, including the JK-BMS
metric grid, are two columns on mobile widths below 640 px.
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
