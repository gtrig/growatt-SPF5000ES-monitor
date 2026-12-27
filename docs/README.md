# ESPGrowatt Documentation

> **Index / summary only.** This file is the cross-project summary.
> Do not duplicate long OTA, MQTT, or home-paging paragraphs here:
> OTA detail is in [ota.md](ota.md), MQTT detail in [mqtt.md](mqtt.md),
> and display home/setup detail in [../display/README.md](../display/README.md).
> Update those single sources first, then keep this summary in sync.

Index of documentation for the ESP32-S3 ESP-IDF firmware that replaces the
octal-ip WiFi-F dongle for a Growatt SPF5000ES (RS-232 via HW-027).

| Doc | What it covers |
|---|---|
| [architecture.md](architecture.md) | Tasks, modules, state, boot sequence |
| [modbus.md](modbus.md) | UART1/Modbus RTU protocol, register map, polling, CRC, TX/RX swap |
| [jk-bms-ble.md](jk-bms-ble.md) | NimBLE JK-BMS BLE only, frames, GATT, parsing |
| [mqtt.md](mqtt.md) | MQTT topics, configurable prefixes, payloads. `192.168.8.200:1883` is a historical probe address, not the default (inverter default `192.168.4.2:1883`; display has no baked-in default — see [mqtt.md](mqtt.md)) |
| [persistence.md](persistence.md) | NVS `settings` namespace, defaults, save/load points |
| [web-ui.md](web-ui.md) | HTTP handlers, dashboard, config endpoints |
| [tcp-debug.md](tcp-debug.md) | TCP debug server on port 1234, PIN-locked commands |
| [ota.md](ota.md) | Dual `ota_0`/`ota_1`, POST `/ota`, GET `/version` |
| [configuration.md](configuration.md) | `config.h`, `sdkconfig.defaults`, partitions, build/flash |
| [../display/README.md](../display/README.md) | Waveshare 800×480 MQTT monitor, setup, and flash |

## Current status

- Inverter firmware: `ESPGROWATT_VERSION` `1.2.8` (`main/config.h`).
  Build: `idf.py build` on 8 MB flash (`ota_0`/`ota_1` `0x300000`).
  Production devices `.231` and `.232` are updated via OTA only — do not
  flash the root build to `ttyACM0` (that device is the display). See
  [ota.md](ota.md). v1.2.8 fixes the syslog stack-overflow boot loop in both
  projects: `syslog_client_log_v()` no longer allocates `record[2048]`/`sd[512]`/
  `msg[352]` on the main-task stack; buffers are heap-allocated once via
  `syslog_alloc_work_buffers()` in `syslog_client_init()` and reused under
  `syslog_lock_queue()`, and the record is written directly into the
  256-byte queue entry (`SYSLOG_QUEUE_LEN 256`, `s_work_msg` is
  `SYSLOG_QUEUE_LEN - 160` (96 B), `s_work_sd` is 512 B) with explicit
  truncation handling (see [configuration.md](configuration.md)). v1.2.7 adds a Syslog card to the Web UI Settings page
  (populated from `GET /syslog_status`, saved via `POST /syslog_config`,
  no reboot; see [web-ui.md](web-ui.md)). v1.2.6 ports `ota_finalize` from the display to the
  inverter: `esp_ota_begin()`, `esp_ota_end()`, and
  `esp_ota_set_boot_partition()` now run from a 16 KiB internal-DRAM
  finalizer task (created early in `app_main()` before `web_ui_init()`,
  blocking with a 30 s timeout and aborting on timeout) instead of the
  httpd task, while `esp_ota_write()` stays on the httpd task; `polling_pause()`
  / `syslog_client_pause()` are still called before begin. v1.2.5 adds Structured Data to the syslog record (real
  Proc ID, monotonic `MSG-%06lu` Msg ID, `[syslog@32473 ...]` element before
  the MSG, so Sloggo decodes `procId`/`msgId`/`structuredData` instead of
  `-`/`-`/`-`). v1.2.4 fixes the `syslog_scrub()` infinite loop in both
  projects (only redacts a key immediately followed by `=`, advances past
  the redacted value instead of rescanning from the message start) and
  guards the `settings_load()` syslog-host migration with the app_state
  mutex (created before `settings_load()`, guarded by
  `app_state_mutex_created()`). v1.2.3 fixes the syslog RFC 5424
  severity/priority mapping
  (DEBUG `<15>1`, INFO `<14>1`, WARN `<12>1`, ERROR `<11>1`, facility 1).
  v1.2.2 changes the syslog default host to `10.0.0.2`
  and migrates a stored legacy `logs.arctosweblabs.gr` host on first boot
  after the update. v1.2.1 forwards INFO/DEBUG to syslog (default INFO=1)
  alongside WARN/ERROR. v1.2.0 adds RFC 5424 UDP syslog to Sloggo
  (`SYSLOG_ENABLED=1`, runtime `syslog_*` in NVS `settings`, `POST /syslog_config`
  PIN-protected + `GET /syslog_status`; see [configuration.md](configuration.md)),
  fixes the syslog `s_started` race, and moves the version to the right
  side of the header menu on all six pages (no longer in the footer).
  v1.1.14 reduces the AP retry reboot from 30 minutes to
  5 minutes and adds a `FAILSAFE_OUTPUT`-gated Wi-Fi failsafe: on STA
  failure only, `wifi_failsafe_reenable_output()` queues
  `holding[0] = 0x0000` when output is disabled (see
  [configuration.md](configuration.md)). v1.1.13 enables
  `ENABLE_WRITE_TEST=1` (writes allowed through `POST /toggle` /
  `POST /write` and MQTT `command/toggle` / `command/output`, still PIN /
  PIN-token gated) and stamps the six page footers in `main/web_ui.c`. v1.1.12 fixes the broker connect (init after
  `settings_load`, preserved credentials, MQTT 3.1.0). v1.1.10 (P1-10) fixes a first-online MQTT publish-burst
  crash: `mqtt_snapshot_prefix()` now reads `topic_base`/`jk_topic_base`
  under `mqtt_lock`, `handle`/`connected` are guarded consistently under
  `mqtt_lock` in publish/release/start/stop/is_connected/service, and
  `mqtt_init_mutex()` creates `s_mqtt_mutex` atomically under a critical
  section. v1.1.9 (P1-9) fixes the `.231` JK-BMS / MQTT stuck
  state: `jk_bms_ble_task()` now terminates a connection after 10 s if
  notify/GATT discovery never completes, with handshake retries up to
  5 attempts, and `mqtt_client_service()` no longer drops deferred
  starts because `mqtt_client_init()` reset `enabled=false` (preserved
  across init, pending/notify set `enabled=true` under lock, service
  gates on `g_state->mqtt_enabled || client->enabled`). v1.1.8 (P1-8)
  defers MQTT start until Wi-Fi STA has an IP (or AP fallback) and
  serializes init/start/stop with a mutex, fixing the v1.1.7 `.231`
  crash-loop (`StoreProhibited` panics before rollback);
  v1.1.7 (P1-5) validates topic prefixes on `POST /mqtt_config` (rejects empty / Growatt-JK collisions, warns on bare `growatt`/`jk-bms` defaults) and adds `default_*`/`suggested_*`/`warnings` fields to `GET /mqtt_status`, flagging the insecure default MQTT password `test1234`; v1.1.6 (P1-3) adds explicit MQTT reconnect/backoff
  (5 s -> 10 s -> 30 s, consumed by `mqtt_client_service()`, respecting
  `mqtt_enabled` and deferring during `polling_is_paused()`/OTA) and
  retained offline JK state: `mqtt_client_publish_jk_bms()` publishes
  `online`/`offline`, `online_status` and `jk_fresh` (`ON`/`OFF`) and
  switch states even when the BMS is offline/stale (> 15 s). See
  [mqtt.md](mqtt.md) and [configuration.md](configuration.md). v1.1.5 (P1-2) locks `g_state` in httpd handlers and
  snapshots it in `settings_save_*()` under `app_state_lock()`, and
  protects `s_write_pending`/`done`/`async` with a single `s_write_mutex`.
  v1.1.4 (P1-1) adds header-scan / TX-echo discard
  protection to `modbus_write_single_register()`, a global 900 ms
  `MIN_COMMAND_GAP_MS` gap tracked in `modbus_client_t.last_request_tick`
  (first read, writes after reads, reads after writes), and
  `poll_chunk_failed()` handling so every chunk failure clears
  `input_valid`/`holding_valid`, records `last_error`, and increments
  `failure_count`. v1.1.3 (P0-5) adds a 15 s task watchdog:
  `watchdog_init()` in `main/main.c` initializes `esp_task_wdt` with
  idle tasks on both cores subscribed and panic on timeout, fed only
  by a dedicated high-priority `watchdog_heartbeat_task` (priority 11,
  reset every 1000 ms, never from `polling_task` or the httpd task).
  v1.1.2 (P0-4) enforces `ENABLE_WRITE_TEST`: holding
  writes via `inverter_write_holding*()`, MQTT `command/toggle` /
  `command/output`, and `modbus_write_*()` / `modbus_set_*()` helpers are
  blocked unless `ENABLE_WRITE_TEST=1`; PIN gating still applies when
  enabled. See [modbus.md](modbus.md) and [configuration.md](configuration.md).
- Display firmware: `DISPLAY_VERSION` `1.2.8`
  (`display/main/ui_common.h`), first install from `display/` to
  `ttyACM0`, subsequent updates via OTA (`POST /ota`, `GET /version`).
  v1.2.8 bumps the display version together with the inverter and fixes the
  syslog stack-overflow boot loop in both projects (heap-allocated scratch
  buffers, no `record[2048]` on the main-task stack; see [../display/README.md](../display/README.md)).
  v1.2.7 bumps the display version together with the inverter: no display
  UI change, only the home header / mockup version (`v1.2.7`). v1.2.6 bumps the display version together with the inverter for
  consistency only: the display already had an `ota_finalize` task, so its
  OTA behaviour is unchanged. v1.2.5 adds Structured Data to the syslog record (real Proc ID, monotonic
  `MSG-%06lu` Msg ID, `[syslog@32473 ...]` element before the MSG). v1.2.4 fixes the `syslog_scrub()` infinite loop (only redacts a key
  immediately followed by `=`, advances past the redacted value instead of
  rescanning from the message start). v1.2.3 fixes the syslog RFC 5424
  severity/priority mapping (DEBUG `<15>1`,
  INFO `<14>1`, WARN `<12>1`, ERROR `<11>1`, facility 1). v1.2.2 changes the syslog default host to `10.0.0.2`, migrates a stored
  legacy `logs.arctosweblabs.gr` host on first boot, and adds
  `POST /syslog_config` (no PIN — LAN only) alongside `GET /syslog_status`.
  v1.2.1 forwards INFO/DEBUG to syslog (default INFO=1, throttled
  `parse_metrics`/`refresh_home` diagnostics) alongside WARN/ERROR.
  v1.2.0 adds RFC 5424 UDP syslog to Sloggo (`SYSLOG_ENABLED=1` in
  `ui_common.h`, runtime `syslog_*` in NVS `lcdmon`, a `SETUP_SYSLOG`
  settings page, and `GET /syslog_status` without a PIN; see
  [configuration.md](configuration.md) and [../display/README.md](../display/README.md)).
  v1.1.17 (view 1 only) redoes the single-device home rows: current
  SOLAR/CONSUMPTION/GRID (W), today SOLAR/CONSUMPTION/GRID TODAY (kWh),
  and BATTERY (SOC icon + power)/SELF-SUFFICIENCY/LOAD% (coloured
  blue/green/red by `LoadPercent`). v1.1.20 (diagnostic logging only) logs
  `LoadPercent` / `Epv1_today_H` / `Eop_dischrToday_H` and computed
  self-sufficiency with `metrics_ms` in `parse_metrics()`, and logs
  `metrics_fresh`, snapshot `load_pct` / `today_kwh` / `load_today_kwh` and
  computed `ss` in `refresh_home()` before setting SELF-SUFFICIENCY / LOAD%.
  v1.1.21 fixes a printf-format bug in those 1.1.20 logs and home-card
  values: `parse_metrics()` and `refresh_home()` passed `(int)lroundf(...)`
  to `%.0f%%` (which expects a `double`), printing `0%` always on Xtensa
  and corrupting the following `metrics_ms` value. They now use `%d%%`
  with the integer argument.
  v1.1.19 makes GRID TODAY total grid
  import (`Eac_chrToday_H` + `Eac_dischrToday_H`) and shows `-` instead of
  frozen values when metrics are older than `METRICS_STALE_MS` (60 s).
  v1.1.18 removes the AVG CELL / CELL
  DIFF / MIN-MAX health strip from view 1 only (views 2/3 keep the
  shared `home_health_row()` and its refresh), keeping `info`/`more`.
  v1.1.15 (P1-4) adds compact view-3 extra/flow/health rows, Overview SOC
  retention on stale, 44 px cell tiles hidden beyond `cell_count`, and a
  no-op Welcome back. v1.1.14 (P1-2) locks `s_cfg` with a settings mutex:
  `settings_save()`
  snapshots `s_cfg` under the mutex, `ui_setup.c` guards `entry_done()`
  and other `settings_get()` writes, and `load_str()` truncates safely.
  Display bootloader rollback is now enabled (v1.1.11, `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`
  in `display/sdkconfig.defaults`); it was not enabled before v1.1.11.
  The LVGL adapter task moves to PSRAM, freeing 16 KiB of internal heap
  so the upstream 6,144-byte MQTT worker task (`esp_mqtt_client_start()`)
  allocates on a fresh boot; `mqtt_mon.c` logs free internal/heap before
  init/start and backs off 5 s -> 10 s -> 30 s on repeated failures
  instead of retrying every 500 ms. v1.1.13 (P0-5) adds a 15 s task
  watchdog: `watchdog_init()` in `display/main/main.c` initializes
  `esp_task_wdt` with idle tasks on both cores subscribed and panic on
  timeout, fed only by a dedicated high-priority `watchdog_heartbeat_task`
  (priority 11, reset every 1000 ms, never from `net_task` or the httpd
  task).
  `POST /ota` sets a flag before `ota_finalize_begin_ota()` that the LVGL tick
  renders as a centred, non-dismissible popup blocking touches until
  reboot or OTA abort. The popup's children are vertically centred
  (flex `LV_FLEX_ALIGN_CENTER`) and the warning is a separate red
  (`COL_BAD`) `DO NOT TURN OFF` label on its own line, separate from
  "The device is updating." and "The device will reboot automatically".
  A progress bar under the text lines shows the upload percentage
  (flag-only `ui_set_ota_progress()` after each `esp_ota_write()`,
  `received * 100 / Content-Length`, clamped 0..100) and "Verifying
  firmware..." during finalize (bar held at 100%). `esp_ota_begin()`,
  `esp_ota_end()` / `esp_ota_set_boot_partition()` run from an internal-DRAM
  `ota_finalize` task (not the PSRAM httpd task) to avoid the
  `s_task_stack_is_sane_when_cache_frozen()` crash before any `esp_ota_write`
  (with rollback enabled) or after a successful upload; MQTT is fully
  paused/destroyed before begin/finalize.
  Home views are 1 (single), 2 (dual), and 3 (grid for three or four
  devices) selected by the number of cards on the current page; the
  `home_count` setting (1, 2, or 4, default 4) slices enabled devices
  into `ceil(configured / count)` pages, with left/right swipe paging
  and a header "n / pages" indicator. The card disables gesture bubbling
  and press/release tracking pages only on a dominant-horizontal
  movement beyond 40 px, distinguishing a swipe from a tap. Swipe LEFT
  goes to the next page, swipe RIGHT to the previous page, and
  `home_page_step()` animates the rebuilt home body sliding in from
  +/-160 px to x=0 over 300 ms ease-out. Paging is circular:
  `home_page_step()` applies `delta` modulo `pages` via `home_next_page()`
  in `logic.c`, wrapping last -> first and first -> last, while preserving
  the swipe animation direction, `swipe_suppress_click`, and the
  "n / pages" indicator. View 1 (v1.1.19) has no GRID / INVERTER / ENERGY TOTAL
  detail row, no flow-story / bottom-status lines, and no AVG CELL /
  CELL DIFF / MIN-MAX health strip; its three rows
  (current W, today kWh, battery/self-sufficiency/LOAD%) are 108 px
  (current and battery) / flex-grow (today) with values Montserrat 28
  and captions Montserrat 14, while info/more
  stay fixed at 20 px. Views 2/3 keep their flow/note rows, their
  health row, and Montserrat 12/14 metrics captions/subs.
  Post-setup Settings open the `SETUP_MAIN` landing page, which shows the
  home display count and the assigned STA IP (`wifi_app_ip()`) as
  `Wi-Fi: <SSID> - <IP>` (plain ASCII hyphen; the em dash U+2014 is not
  in the Montserrat 14 glyph range) when connected, `No IP` when not.
  The display treats Growatt and JK data as stale after 60 s (the
  inverter's JK-BMS `online` flag still uses 15 s). The display is
  STA-only: no AP fallback, no 30-minute reboot — on disconnect it calls
  `esp_wifi_connect()` immediately; the inverter falls back STA -> AP with
  8 retries every 2 s, then reboots after 5 minutes (reduced from 30
  minutes in v1.1.14). See [../display/README.md](../display/README.md)
  and [ota.md](ota.md).
- Polling reads input 0-97 and holding 0-112. Live writes go through
  `POST /write` behind the device PIN and are enabled in v1.1.13
  (`ENABLE_WRITE_TEST=1`, v1.1.2, P0-4 enforcement unchanged). See
  [modbus.md](modbus.md) and [web-ui.md](web-ui.md).
- MQTT: publishes `growatt/status` + `growatt/metrics` (replicating legacy
  octal-ip payload) and JK-BMS HA-style state topics under configurable
  `growatt` / `jk-bms` prefixes. v1.1.7 (P1-5) enforces distinct prefixes:
  `POST /mqtt_config` rejects empty / colliding prefixes and warns on bare
  defaults, `GET /mqtt_status` suggests device-unique prefixes
  (`growatt-<device_id>` or `growatt-<STA MAC hex>`). v1.1.6 (P1-3) adds explicit reconnect/backoff
  (5 s -> 10 s -> 30 s) and retained offline JK state (`online`/`offline`,
  `jk_fresh` `ON`/`OFF`) when the BMS is offline/stale (> 15 s). See
  [mqtt.md](mqtt.md).
- Persistence: `settings_load()` in `app_state_init()`, saved on
  polling/MQTT/Wi-Fi/JK-BMS/PIN changes. See [persistence.md](persistence.md).
- Device PIN: GET stays open. Until a PIN is set, mutations return 401.
  After that, mutations require `X-ESPGrowatt-Pin`. Set or change the PIN
  on the Settings page. See [web-ui.md](web-ui.md).
- UI mockup: `ui/dashboard_design.html` is an approval-gate mockup, not
  live firmware. The live pages are served from `main/web_ui.c`.
- LCD monitor: `display/` is a separate ESP-IDF project for the Waveshare
  ESP32-S3-Touch-LCD-7. It reads the same MQTT topics and sends PIN
  commands. See [display/README.md](../display/README.md).
