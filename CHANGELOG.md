# CHANGELOG

History only. Current behaviour is documented in `README.md`, `display/README.md`, and `docs/*.md`. This file is the single place for version and commit history.

## 1.2.8 — 2026-12-27 (`add9f10`, `6d58357`)

- Fix syslog stack-overflow boot loop in both projects: remove stack-local `record[2048]` / `sd[512]` / `msg[352]` from `syslog_client_log_v()`; heap-allocate work buffers once in `syslog_client_init()` via `syslog_alloc_work_buffers()` (PSRAM, `MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT`) and reuse under `syslog_lock_queue()`; write directly into the 256-byte queue entry (`SYSLOG_QUEUE_LEN 256`, `s_work_msg` = `SYSLOG_QUEUE_LEN - 160` = 96 B, `s_work_sd` = 512 B) with explicit truncation handling.
- Port `ota_finalize` to the inverter: `esp_ota_begin()`, `esp_ota_end()`, and `esp_ota_set_boot_partition()` now run from a 16 KiB internal-DRAM finalizer task (blocking, 30 s timeout, abort on timeout); `esp_ota_write()` stays on the httpd task. Inverter `web_ui_init()` sets only `stack_size = 32768` with no `MALLOC_CAP_SPIRAM`.
- Add Syslog Settings card to the inverter Web UI (between MQTT and Wi-Fi): `renderSyslog()` / `saveSyslog()` fetch `GET /syslog_status` and save via `POST /syslog_config`; no reboot.
- `6d58357`: correct `SYSLOG_QUEUE_LEN` to 256 B (32 × 256 B) in v1.2.8 docs and code comments.

## 1.2.7 — 2026-12-27

- Bump both `ESPGROWATT_VERSION` and `DISPLAY_VERSION` to `1.2.7` for consistency. Inverter: Syslog Settings card. Display: header/mockup version only, no UI change.

## 1.2.6 — 2026-12-27

- Bump both versions to `1.2.6` for consistency. Display already had an `ota_finalize` task; inverter gains one (see 1.2.8 entry for final implementation). Syslog build fix in both `syslog_client.c`: `sd` work buffer raised 192 → 512 B, Msg ID format changed `MSG-%06u` → `MSG-%06lu`; queue entry remains 256 B.

## 1.2.5 — 2026-12-27 (`454d0c7`)

- Add RFC 5424 Structured Data to syslog in both projects: real Proc ID (last two MAC bytes as 4 hex digits, never `-`), monotonic `MSG-%06lu` Msg ID, and one `[syslog@32473 level="..." tag="..." host="..." port="..."]` element before the MSG. Previously emitted `- - -` with no Structured Data.

## 1.2.4 — 2026-12-27 (`34ce651`)

- Fix `syslog_scrub()` infinite loop in both projects: only redact a key immediately followed by `=`, advance past the redacted value instead of rescanning from the message start; bounded iteration cap (32). Guard the inverter `settings_load()` syslog-host migration with the app_state mutex (created before `settings_load()`, `app_state_mutex_created()` guard).

## 1.2.3 — 2026-12-27

- Fix syslog RFC 5424 severity/priority mapping: DEBUG `<15>1`, INFO `<14>1`, WARN `<12>1`, ERROR `<11>1` (facility 1), unknown levels default to WARN. Previously hardcoded `<10>1` for every message.

## 1.2.2 — 2026-12-27

- Change syslog default host from `logs.arctosweblabs.gr` to `10.0.0.2` in both projects; migrate a stored legacy default host on first boot after the update (only when exactly the legacy default; custom hosts untouched). Display adds `POST /syslog_config` (no PIN, LAN only, port 1–65535) alongside `GET /syslog_status`.

## 1.2.1 — 2026-12-27

- Forward INFO/DEBUG to syslog (default level INFO=1) alongside WARN/ERROR, via `syslog_client_info()` / `syslog_client_debug()`; throttled `parse_metrics()` / `refresh_home()` diagnostics. Inverter: `POST /syslog_config` / `GET /syslog_status`.

## 1.2.0 — 2026-12-27 (`3362de3`)

- Add RFC 5424 UDP syslog (`SYSLOG_ENABLED=1`) to both projects. Fix syslog `s_started` race: set `s_started` before `xTaskCreateWithCaps()` and no longer exit on `!s_started`. Fix display OTA begin on PSRAM httpd task by moving `esp_ota_begin()` into the internal-DRAM `ota_finalize` task. Move version display from footer to the right side of the header menu on all six inverter pages (`/version` driven).

## 1.1.21 — 2026-12-27 (`e90d75b`)

- Fix `%.0f%%` int-format bug in display `parse_metrics()` / `refresh_home()`: `(int)lroundf(...)` passed to `%.0f%%` (expects `double`) printed `0%` always and corrupted the following `metrics_ms` value. Use `%d%%` with the integer argument.

## 1.1.20 — 2026-12-27

- Diagnostic logging only: log `LoadPercent` / `Epv1_today_H` / `Eop_dischrToday_H` and computed self-sufficiency with `metrics_ms` in `parse_metrics()`, and log `metrics_fresh`, snapshot `load_pct` / `today_kwh` / `load_today_kwh` and computed `ss` in `refresh_home()`.

## 1.1.19 — 2026-12-27

- Display: `grid_today_kwh` sums `Eac_chrToday_H` + `Eac_dischrToday_H` for total grid import today; `refresh_home()` shows `-` instead of frozen values when metrics are older than `METRICS_STALE_MS` (60 s).

## 1.1.18 — 2026-12-27

- Display view 1 only: remove AVG CELL / CELL DIFF / MIN-MAX health strip (views 2/3 keep `home_health_row()`).

## 1.1.17 — 2026-12-27

- Display view 1 redesign: current SOLAR/CONSUMPTION/GRID (W), today SOLAR/CONSUMPTION/GRID TODAY (kWh), and BATTERY (SOC icon + power) / SELF-SUFFICIENCY / LOAD% (coloured blue/green/red by `LoadPercent`).

## 1.1.16 — 2026-12-26 (`317624e`)

- Display: clear `s_started` on MQTT disconnect, log subscriptions/metrics; mark P0/P1 done (`77ab5bf`).

## 1.1.15 — 2026-12-26 (`32dfe92`)

- Display: add compact extra/flow/health to view 3, retain SOC, fix cell tiles / Welcome (P1-4).

## 1.1.14 — 2026-12-26 (`cc27edd`, `1ddb69a`)

- Inverter: add `FAILSAFE_OUTPUT` (Wi-Fi failsafe re-enable on STA failure only, `holding[0] == 0x0100`, throttled 30 s), cut AP retry reboot from 30 minutes to 5 minutes. Lock `g_state` / `s_write_*` in httpd handlers and `settings_save_*()`.

## 1.1.13 — 2026-12-26 (`54168c4`)

- Both: add 15 s task watchdog fed only by a dedicated high-priority heartbeat task. Inverter: `ENABLE_WRITE_TEST=1`, stamp six page footers.

## 1.1.12 — 2026-12-26 (`b9d15ee`, `733cbbc`)

- Inverter: fix broker connect — init after `settings_load`, preserve credentials, MQTT 3.1.0. Display: bounds-check `selected`/`edit_slot`, fix `model_enqueue_topic` lengths.

## 1.1.11 — 2026-12-26 (`16e615c`)

- Display: enable bootloader rollback, fix `ota_finalize` timeout.

## 1.1.10 — 2026-12-26 (`bd24123`)

- Inverter: JK notify timeout, MQTT enabled gate, publish-lock fixes (P1-9/P1-10).

## 1.1.9 — 2026-12-26 (`bd24123`)

- Inverter: JK notify timeout, MQTT enabled gate (P1-9).

## 1.1.8 — 2026-12-26 (`e8b3d80`)

- Inverter: defer MQTT until Wi-Fi ready, fix double-init crash-loop (P1-8).

## 1.1.7 — 2026-12-26 (`beb3391`)

- Inverter: validate MQTT topic prefixes on `POST /mqtt_config` (reject empty/colliding, warn on bare defaults), add warning/suggestion fields to `GET /mqtt_status`, flag default `test1234` password (P1-5).

## 1.1.6 — 2026-12-26 (`7e4b4c6`)

- Inverter: explicit MQTT reconnect/backoff (5 s → 10 s → 30 s), retained offline JK state (P1-3).

## 1.1.5 — 2026-12-26 (`1ddb69a`)

- Both: lock `g_state` / settings in httpd/UI handlers, protect `s_write_*` with a single lock (P1-2).

## 1.1.4 — 2026-12-26 (`d132671`)

- Inverter: write echo/header-scan protection, global 900 ms gap, partial-chunk staleness handling (P1-1).

## 1.1.3 — 2026-12-26 (`54168c4`)

- Both: 15 s task watchdog heartbeat (P0-5).

## 1.1.2 — 2026-12-26 (`256fa8a`)

- Inverter: enforce `ENABLE_WRITE_TEST` on write paths (P0-4).

## 1.1.1 — 2026-12-26 (`581b2fa`)

- Inverter: bounds-check `modbus_transaction`, fix `url_decode` OOB (P0-3).

## 1.1.0 — 2026-12-26 (`8e5cf1e`)

- Inverter: truncate JK cell display to `cell_count`; bump version to 1.1.0. Display: home-count paging, swipe fix, reversal, circular paging (`e40d761`).

## 1.0.11 — 2026-12-26 (`9946720`)

- Display: fix httpd/MQTT startup failures, em dash glyph.

## 1.0.9 — 2026-12-26 (`f2578a3`)

- Display: add OTA, show assigned STA IP.

## 1.0.8 — 2026-12-26 (`1e7cd6f`)

- Display: reserve detail/info/more heights to stop clipping in view 1.

## 1.0.7 — 2026-12-26 (`d36bdcc`)

- Display: enrich single-device home screen, fix spacing.

## 1.0.1 — 2026-12-26 (`039e685`)

- Display: colour battery charging green / discharging red.

## 1.0.0 — 2026-12-26 (`e755189`)

- Display: introduce `v1.0.0` version in header (gray).

## Pre-1.0.0 display work — 2025/2026-12-25

- Display: stop 0% SOC on non-SOC JK messages (`70414e4`); banner alignment fixes (`392b268`, `e9f7034`, `a759bd7`); stale threshold ~1 min (`4e95fef`); boot-loop fixes — move model queue to PSRAM (`b3d7202`), guard queue mutex takes (`7717701`), decouple MQTT callback from LVGL (`24486c9`); dot animation work (`62432a3`, `5f5fd64`, `106a210`); refactor P1–P4 into `logic.c` / per-screen structs (`7e091b3`, `0100d9a`, `46a5acf`, `f9ff06f`, `e7303e2`, `bab88ec`, `57b98a7`, `7863e38`, `927a82c`, `de1165f`).

## Documentation audit

- `b78c7b9`: audit documentation against code and add project-manager delegation rules.
- `5ccd2af` / `0adeff7`: add distribution expert / Git expert delegation and commit policy.
