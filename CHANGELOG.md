# CHANGELOG

History only. Current behaviour is documented in `README.md`, `display/README.md`, and `docs/*.md`. This file is the single place for version and commit history.

## 1.3.7 (final) — 2027-01-02

- **Wi-Fi monitor stack & OTA reboot stability (inverter):**
  - Increased `wifi_monitor` task stack from 2048 B to 4096 B (`WIFI_MONITOR_STACK`) to fix restart stack overflow (`A stack overflow in task wifi_monitor`).
  - Added a shutdown handler to ignore Wi-Fi disconnects triggered by `esp_restart()`, avoiding disconnect logging, reconnect attempts, and failsafe work during OTA reboot.
- **Boot diagnostics (`main/boot_diag.c`):**
  - Panic capture now preserves the real abort message instead of `"Exception was unhandled."`.
- **Version & hardware verification:**
  - Bumped `ESPGROWATT_VERSION` and `DISPLAY_VERSION` to `1.3.7` (ESP-IDF 5.5.6 baseline).
  - Verified on `.231` (ESP-IDF 5.5.6, clean double-OTA restart, healthy heap ~34.8–36.3 KB min, Modbus/BMS/MQTT/syslog OK).

## 1.3.6 (final) — 2027-01-02

- **Two-level syslog (inverter):**
  - Split syslog into two independently toggleable channels: **Debug**
    (software diagnostics, levels `0..3`) and **Inverter & BMS**
    (device events, levels `1..3`), tagged with an RFC 5424 `channel`
    structured-data field.
  - Mapped device event criticality: `ERROR` for faults/alarms, `WARN`
    for warnings, offline states, disconnects, and failsafe triggers,
    and `INFO` for cleared states, online/connected events, and status
    transitions.
  - Added NVS keys `syslog_dbg`, `syslog_dev`, and `syslog_dlvl`, and
    runtime worker startup on config update without requiring a reboot.
- **Settings page (inverter web UI):**
  - Standardized Settings cards to a uniform layout with the **Save**
    button at the end of each section (**Favorites**, **Inverter**,
    **BMS**, and **General**).
  - Updated the Syslog card with per-channel enable toggles and level
    selectors.
- **Dashboard (inverter web UI):**
  - Added at-a-glance **Inverter** and **BMS** card groups matching
    the LCD display metrics (SOC bar, remaining/nominal Ah, cell delta
    mV, battery power badge, self-sufficiency, daily grid/solar/consumption
    kWh, and AC output state).
  - Renamed **JK-BMS** to **BMS** on the dashboard.
- **Version:**
  - Bumped `ESPGROWATT_VERSION` and `DISPLAY_VERSION` to `1.3.6`.

## 1.3.5 (final — deployed to `.231` and `.232`) — 2026-12-30

- **Settings redesign (inverter web UI):**
  - Unified Controls, JK-BMS, and Settings into a single tabbed
    `/settings` page with **Favorites**, **Inverter**, **BMS**, and
    **General** tabs.
  - Added `/ui_prefs` endpoint and NVS persistence for per-field
    favorites and the diagnostics visibility toggle.
  - Added `/diagnostics` page (holding Registers, raw capture, device
    errors, recent log, TCP debug info, and Reboot), hidden from the
    navigation menu until enabled.
- **JK-BMS ETA calculation:**
  - Replaced SOC-slope linear regression with an energy-based estimate:
    pack size (`nominal Ah × cells × 3.2 V`) × 60 s rolling-average
    watts × SOC, with a ±15 W deadband.
- **Power Flow chart (inverter web UI):**
  - Repositioned labels clear of all connecting lines on desktop and
    mobile: Solar label moved to the right of the Solar icon, and
    Inverter label placed in the bottom-right corner under Load.
  - Equalized vertical spacing so Solar→Inverter and Inverter→Battery
    icon-centre distances match across viewports.
  - Added a `Full in Xh YYm` / `Empty in Xh YYm` (or `—`) ETA line to
    the Battery node and switched ETA formatting to two-digit minutes.
- **Version & hardware testing:**
  - Bumped `ESPGROWATT_VERSION` and `DISPLAY_VERSION` to `1.3.5`.
  - Release candidates `1.3.5-rc2` (kWh ETA) and `1.3.5-rc3` (Power Flow
    layout) were verified on `.231` on 2026-12-30; final `1.3.5` is
    being deployed to `.231` and `.232` at release.

## 1.3.4 follow-up (display only; built, not deployed or verified on hardware)

- Home view 2 (two devices per page) now shows the same fields as view 1
  on each card. Added: GRID, GRID TODAY, SELF-SUFFICIENCY, and the
  ETA FULL / ETA EMPTY block. Load % moved under CONSUMPTION (was LOAD).
  Removed: PV volts/amps, output volts, flow story, AVG CELL / CELL DIFF /
  MIN-MAX, and the bottom status/error line.
- Fixes view 2 text that did not fit: the status line was drawn below the
  card, and battery power and ETA were cut off.
- Views 1 and 2 share the same row builders. Views 1 and 3 are unchanged.
- `DISPLAY_VERSION` stays `1.3.4`, so `ui` in `GET /version` does not
  distinguish this build from the deployed `1.3.4`.

## 1.3.4 (final — deployed to `.231`, `.232`, and display `.230`) — 2026-12-29

- Web UI hang and watchdog stability (inverter):
  - Syslog: the shared work-buffer lock is gone. Producers format into a
    local 96-byte buffer and hold a spinlock only for fixed-size copies.
    The worker formats the 256-byte record outside the lock.
  - Panic history: one versioned NVS blob, `panic_v1`, replaces the
    separate `last_panic_*` keys, some of which exceeded the NVS key
    length limit. `/version` and `/status.json` report the reset reason
    separately from saved panics. `/version` adds the previous boot's
    breadcrumb, internal heap and stack headroom.
  - HTTP: socket waits are 5 s, except OTA uploads, which allow 120 s of
    inactivity. Browser polling shares one 8 s deadline per cycle and
    does not overlap or run on hidden pages.
  - Memory: plain allocations above 512 bytes prefer PSRAM, as do the
    status and Wi-Fi scan buffers. The httpd stack is 24 KiB of internal
    RAM.
  - MQTT: the event handler no longer takes `mqtt_lock`, which removes a
    lock-order deadlock risk. Telemetry is queued with
    `esp_mqtt_client_enqueue()` within a 6 s budget per poll cycle. The
    5 s → 10 s → 30 s reconnect backoff resets only after a connected,
    subscribed session.
- JK-BMS balancer: `GET /jk_bms` adds `cell_age_ms`,
  `balancing_action`, `balancing_active`, `balance_current_a`,
  `estimated_high_cell` and `estimated_low_cell`. The dashboard and
  JK-BMS page show live activity and signed current. High/low cells are
  estimates from voltage, not IDs reported by the BMS.
- Display Inverter tab: Output source priority and Charger source
  priority dropdowns replace the four priority buttons. Selections still
  need a saved PIN and confirmation.
- New inverter MQTT command `<growatt>/command/charger` writes holding 2:
  `solar` / `0`, `solarutility` / `1`, `onlysolar` / `2`. It needs the
  PIN and `ENABLE_WRITE_TEST=1`. Older inverter firmware does not
  subscribe to it.
- Display fix: `charge_config` now resets to `-1`, so the charge source
  shows `Unknown` before settings arrive instead of Solar first.
- Inverter web UI mobile navigation (`<= 719px`): collapses the six-page
  tab bar into a localized hamburger button (`nav.menu` in English/Greek,
  `aria-expanded`, `aria-controls="main-nav"`) that opens a dropdown
  drawer with backdrop and scroll lock; closes on tab selection, outside
  tap, Escape, or widening past `719px` (desktop `>= 720px` unchanged;
  `ui/inverter_state_mockup.html` updated to match).
- Version bumped to `1.3.4` in both projects.
- Hardware baseline, RCs on `.231` only: `1.3.4-rc2` had three task
  watchdog resets, at about 251 s, 419 s and 821 s uptime. `1.3.4-rc3`
  then passed a 15-minute test: 421 HTTP requests OK, 0 timeouts,
  0 resets or new panics, 0 MQTT publish failures. Its minimum internal
  heap was 29,948 bytes. On rc2 it was 8,316 bytes just after a boot
  and 144 bytes before the first reset.
- Final `1.3.4` was built from this tree (`build/ESPGrowatt.bin`,
  1,703,424 bytes; `display/build/ESPGrowattDisplay.bin`, 1,701,280
  bytes; no `-rc` strings) and deployed via OTA:
  - `.231`: pre-OTA `1.3.4-rc3`, `ota_1`, `boot_count` 2562. After one
    OTA: `1.3.4`, `ota_0`, `boot_count` 2563, `health_ok` true. Brief
    post-OTA checks passed: HTTP all OK (0 timeouts), Modbus and JK-BMS
    online, MQTT connected (0 publish failures/disconnects), internal
    heap `minimum_free` 36,492 bytes, 0 resets.
  - `.232`: pre-OTA `1.3.3`, `ota_0`, `boot_count` 47. After one OTA:
    `1.3.4`, `ota_1`, `boot_count` 48, `health_ok` true. HTTP all OK
    (0 timeouts), JK-BMS reconnected and online (16 cells, errors 0),
    MQTT 0 failures, internal heap `minimum_free` 32,128 bytes, 0 resets.
  - Display `.230` (`192.168.8.230`): pre-OTA `1.3.3`, `ota_1`,
    `boot_count` 709. After one OTA: `1.3.4`, `ota_0`, `boot_count` 710,
    `health_ok` true. Verified via HTTP endpoints only; on-screen touch
    dropdowns were not verified remotely and remain a user visual check.
- A longer final soak was intentionally skipped at the user's direction
  (brief post-OTA checks only); the `1.3.4-rc3` 15-minute `.231` run
  remains the longer stability baseline (ending about 150 s past the
  last rc2 failure point).
- Historical IWDT reboots remain a known open issue; this promotion
  does not claim they are fixed.

## 1.3.3 (final — deployed to `.231`, `.232`, and display `.230`) — 2026-12-29

- Final promotion of verified `1.3.3-rc6`. Dashboard BMS ETA shows
  only Full while charging or Empty while discharging. The
  `1.3.3-rc6` image was verified on inverter `.231` only after OTA:
  `GET /version` `ui` `1.3.3-rc6`, `partition` `ota_1`,
  `boot_count` 2550, `health_ok` true, `last_panic_count` 0.
  A 120 s hold kept `boot_count` 2550. The live Greek dashboard
  showed `ETA BMS` / `Κενή —` while discharging at about `-4.8` A,
  with no Full/Πλήρης label. `.232` and display `.230` were not
  given the RC.
- Version bumped to `1.3.3` in both projects. Display firmware
  behaviour is unchanged; the bump mirrors the inverter version.
  1.3.3 release contents: web UI English/Greek, dashboard layout
  (power-flow first, banner under that card, two-column metrics on
  mobile), Greek strings that keep the English word inverter, and
  the directional dashboard BMS ETA card. See the RC entries below.
- Historical IWDT reboots remain a known open issue; this promotion
  does not claim they are fixed.
- Final `1.3.3` was built from the dirty tree and OTA'd to `.231`
  first. First final boot: `ui` `1.3.3`, `ota_0`, `boot_count`
  2551, `health_ok` true. During the 120 s hold `boot_count`
  rose 2551 → 2552. A later recheck found 2553. From 15:24
  through 15:26 `boot_count` stayed 2553, `health_ok` true,
  `ota_state` 2. Between 15:26 and 15:27 `boot_count` rose
  to 2554. From 15:27 through 15:29 `boot_count` stayed
  2554, `health_ok` true, `ota_state` 2. Extra reboots
  2551 → 2554 are unexplained; `last_panic_count` stayed 0.
  The Greek dashboard showed version `1.3.3` and
  `ETA BMS` / `Κενή —` while discharging.
- `.232` was updated only after `.231` was running `1.3.3`.
  Pre-OTA: `1.3.2`, `boot_count` 31. After OTA: `ui` `1.3.3`,
  `ota_0`, `boot_count` 32, `health_ok` true. A 60 s hold
  kept 32. Later watch through 15:29 kept 32.
- Display `.230` after OTA: `ui` `1.3.3`, `ota_1`,
  `boot_count` 708, `health_ok` true, `version`
  `v1.1.14-20-g3e58de0-dirty`. Pre-OTA: `1.3.2`,
  `boot_count` 707. LCD layout was not visually confirmed.

## 1.3.3-rc6 (RC — OTA'd to `.231` for verification; not sent to `.232`) — 2026-12-29

- Web UI dashboard BMS ETA card shows only one direction at a time.
  Charging (`battery_current > 0.2` A) shows Full and the time to
  full. Discharging (`battery_current < -0.2` A) shows Empty and the
  time to empty. Idle or offline shows `—` with no Full/Empty label.
  The card no longer keeps both Full and Empty labels visible.
- Version bumped to `1.3.3-rc6` in both projects. Display firmware
  behaviour is unchanged; the bump mirrors the inverter version.
  `.231` was OTA'd to `1.3.3-rc6` for verification: `ui`
  `1.3.3-rc6`, `ota_1`, `boot_count` 2550, `health_ok` true.
  A 120 s hold kept 2550. `.232` was not flashed and still runs
  `1.3.2`. Display `.230` was not updated and still reports
  `1.3.2`.

## 1.3.3-rc5 (RC — OTA'd to `.231` for verification; not sent to `.232`) — 2026-12-29

- Web UI Greek: the word inverter is not translated. Greek strings in
  `main/web/i18n.js` keep `inverter`, `Inverter`, or `inverters` to
  match the English source, and leave the rest of each sentence in
  Greek. Header language selector on all six pages and the inverter
  mockup: the visible Language/Γλώσσα label is removed. The select
  stays, with English and Ελληνικά, and keeps an accessible name via
  `aria-label` / `data-i18n-aria`.
- Version bumped to `1.3.3-rc5` in both projects. Display firmware
  behaviour is unchanged; the bump mirrors the inverter version.
  `.231` was OTA'd to `1.3.3-rc5` for verification. Live
  `.231` currently runs `1.3.3-rc5` (`ota_0`, `boot_count`
  2549, `ota_state` 2, `health_ok` true). First rc5 boot
  was 2547; extra reboots 2547 → 2549 are unexplained and
  `last_panic_count` stayed 0. `.232` was not flashed and
  still runs `1.3.2` (`boot_count` 31). Display `.230` was
  not updated and still reports `1.3.2`. Committed as
  `3e58de0`.

## 1.3.3-rc4 (RC, under development — not verified or deployed) — 2026-12-29

- Web UI dashboard: after the shared header, the Inverter power flow
  card is the first content. The connection/status banner (`#banner`)
  now sits immediately under that card, still above the Dashboard
  heading and metric cards. Banner IDs, pills, error line, and i18n
  attributes are unchanged. Other pages keep the banner under the
  header. The inverter mockup matches this dashboard order.
- Version bumped to `1.3.3-rc4` in both projects. Display firmware
  behaviour is unchanged; the bump mirrors the inverter version.
  Live devices still run `1.3.2`. Not committed. Not deployed.

## 1.3.3-rc3 (RC, under development — not verified or deployed) — 2026-12-29

- Web UI dashboard: inverter metric cards and JK-BMS metric cards lay
  out in two columns on phone widths below 640 px. From 640 px the
  existing wider layout remains (2 columns, then 3 at 1024 px and 4
  at 1280 px). Mobile card padding, gap, value size, and wrapping are
  tightened so half-width cards stay readable, including the inverter
  status badge. Power-flow graph layout is unchanged.
- Version bumped to `1.3.3-rc3` in both projects. Display firmware
  behaviour is unchanged; the bump mirrors the inverter version.
  Live devices still run `1.3.2`. Not committed. Not deployed.

## 1.3.3-rc2 (RC, under development — not verified or deployed) — 2026-12-29

- Web UI dashboard: after the shared header and connection banner, the
  Inverter power flow card is the first substantial content. Inside the
  card the order is heading, flow graph, legend, story, then the three
  summary cards ("What the inverter is doing", "What is feeding the
  load", "Battery"), then the flow note. The compact Dashboard heading
  and metrics note sit below the flow card so the graph loads first,
  especially on mobile. Element IDs and i18n attributes are unchanged.
- Version bumped to `1.3.3-rc2` in both projects. Display firmware
  behaviour is unchanged; the bump mirrors the inverter version.
  Live devices still run `1.3.2`. Not committed. Not deployed.

## 1.3.3-rc1 (RC, under development — not verified or deployed) — 2026-12-29

- Web UI language: English and Greek. A header language selector on all
  six inverter pages stores the choice in cookie `espgrowatt_lang`
  (`en` or `el`, path `/`, 1 year, SameSite=Lax) so it persists across
  loads. Static labels, JS status/fault strings, and register names
  follow the selected language. Default without a cookie is English.
  This is the browser UI language, not inverter LCD holding 15.
- Version bumped to `1.3.3-rc1` in both projects. Display firmware
  behaviour is unchanged; the bump mirrors the inverter version.
  Live devices still run `1.3.2`. Not committed. Not deployed.

## 1.3.2 (final — deployed to `.231`, `.232`, and display `.230`; committed as `c1f3e3d`) — 2026-12-29

- Final promotion only (no `-rcN` suffix, no major/minor/patch change
  beyond removing the RC suffix). The `1.3.2-rc10` image was verified
  on inverter `.231` only after OTA: `GET /version` `ui` `1.3.2-rc10`,
  `partition` `ota_1`, `boot_count` 2535, `health_ok` true,
  `last_panic_count` 0. A 180 s watch held `boot_count` 2535.
  MQTT ETA matched HTTP: `time_to_full` `9.78`, `time_to_empty`
  `-1.00`; later HTTP `time_to_full_h` 6.52, `estimate_valid` true,
  SOC 36, charging. No absurd ETA hours were observed. rc9 had
  failed earlier with interrupt-watchdog reboots and garbage ETA;
  the rc10 ETA clamp (`|slope| >= 0.1` %/h; reject non-finite or
  `> 1000` h) is in this source and was verified on `.231`.
  Historical interrupt-watchdog reboots remain a known open issue;
  this promotion does not claim they are fixed.
- Version bumped to `1.3.2` in both projects: `ESPGROWATT_VERSION` in
  `main/config.h`, `DISPLAY_VERSION` in `display/main/ui_common.h`,
  mockup headers, `README.md`, `display/README.md`,
  `display/ui/README.md`, `docs/README.md`, `docs/configuration.md`,
  `docs/architecture.md`, `docs/web-ui.md`, `docs/ota.md`,
  `docs/tcp-debug.md`, `docs/mqtt.md`, `docs/jk-bms-ble.md`.
  `GET /version` in source now reports `ui: "1.3.2"`. Previous
  `1.3.2-rc1`–`1.3.2-rc10` entries below are historical.
- 1.3.2 release contents (from the RC series, no new behaviour in
  this promotion): trend-only SOC ETA on the inverter (PSRAM sample
  ring, provisional hours, MQTT publish of the same hour fields);
  ETA clamp that rejects near-zero slopes and absurd hours; web and
  display ETA presentation; syslog boot-report replay; inverter
  HTTP/TCP socket budget and TCP debug `SO_RCVTIMEO`; boot/panic
  diagnostics. See the RC entries below for the per-increment detail.
- Final `1.3.2` was deployed to all three devices from the dirty
  tree, then the release was committed as `c1f3e3d`. Working tree
  was clean after that commit. `git describe` is
  `v1.1.14-18-gc1f3e3d`. Not pushed. Live inverter `GET /version`
  `version` remains `v1.1.14-17-g2eddae7-dirty` and display
  `version` remains `v1.1.14-17-g2eddae7` because the devices were
  flashed before the commit. Those pre-commit describe strings stay
  until a later rebuild and OTA.
- `.231` after final OTA first showed `GET /version` `ui` `1.3.2`,
  `partition` `ota_0`, `boot_count` 2536, `rollback_count` 3,
  `ota_state` 1 (boot snapshot), `health_ok` true,
  `last_panic_count` 0. `/status.json`: Modbus online,
  `poll_failures` 0. `/jk_bms`: online, SOC 37, current 28.4,
  `time_to_full_h` 6.68, `time_to_empty_h` -1, `estimate_valid`
  true. Distribution 60 s watch held `boot_count` 2536. Later PM
  recheck: `ui` `1.3.2`, `ota_0`, `boot_count` 2537, `ota_state`
  2, `health_ok` true, Modbus online, `poll_failures` 0,
  `last_panic_count` 0. A 60 s watch held 2537. The extra reboot
  2536 → 2537 is unexplained here. Historical IWDT reboots remain
  an open issue; this entry does not claim they are fixed.
- `.232` was updated only after `.231` verification passed.
  Pre-OTA it was `1.3.0`, `boot_count` 25. After OTA:
  `GET /version` `ui` `1.3.2`, `partition` `ota_1`, `boot_count`
  26, `rollback_count` 0, `ota_state` 0, `health_ok` true,
  `last_panic_count` 0. `/status.json`: Modbus online,
  `poll_failures` 0. `/jk_bms`: online, SOC 40, current 33.31,
  `time_to_full_h` 3.0, `time_to_empty_h` -1, `estimate_valid`
  false. Distribution 60 s watch held `boot_count` 26.
- Display `.230` after OTA: `GET /version` `ui` `1.3.2`,
  `partition` `ota_0`, `boot_count` 707, `rollback_count` 0,
  `ota_state` 1, `health_ok` true, `last_panic_count` 0.
  Pre-OTA: `1.3.2-rc7`, `boot_count` 706. `/dev/ttyACM0` was
  absent; OTA used `POST /ota`. `/syslog_status`: enabled, host
  `10.0.0.2:5514`, tag `ESPGrowattDisplay`, hostname `GRWDisplay`,
  `sent` 31, `dropped` 0. Distribution 60 s watch held
  `boot_count` 707. LCD layout was not visually confirmed.

## 1.3.2-rc10 (RC — source only; not committed; not deployed; live `.231` still `1.3.2-rc9`; display `.230` still `1.3.2-rc7`) — 2026-12-29

- RC increment only (no major/minor/patch bump until verified deployment).
  AGENTS.md single-digit rule is written for `major.minor.patch`; this
  project already used `1.3.0-rc10` and `1.3.1-rc10`, so the next RC
  after `1.3.2-rc9` is `1.3.2-rc10`. Not final `1.3.2`.
- Provisional SOC ETA hours now require the same minimum
  `|slope| >= 0.1` %/h as the strict `trend_valid` gate. The previous
  provisional check was `slope != 0.0f`, so a near-zero slope that
  printed as `0.000` still produced `(100-soc)/slope` or `soc/|slope|`
  values such as `137579060002816.00` on `GET /jk_bms`, the web UI,
  and MQTT. `jk_bms_trend_update()` now rejects non-finite slopes and
  non-finite or absurd hours (`> 1000` h, i.e. 100 % / 0.1 %/h).
  Inactive direction stays `-1`. HTTP, MQTT publish, the web UI, and
  display ETA formatters also reject non-finite / `> 1000` h values.
  `trend_valid` remains the strict confidence flag (≥10 samples,
  ≥300 s span, |slope| ≥ 0.1 %/h, fresh). Provisional hours still
  appear from ≥2 samples and a non-zero span once the slope is usable.
- Post-OTA reboot investigation on live `.231` after the rc9 OTA:
  syslog `boot_diag` proved the extra boots 2530–2534 were
  `reset=interrupt watchdog(5)`, with RAM panic
  `Interrupt wdt timeout` and previous breadcrumb `act=modbus`.
  Boot 2529 was the expected OTA `software reset` /
  `PENDING_VERIFY`. `rollback_count` stayed 3; image stayed rc9.
  HTTP `last_panic_count` stayed 0 because IWDT logs
  `interrupt watchdog reset, no persisted panic`. The same IWDT
  signature also appears on earlier boots today, including
  2527 → 2528 on rc8. addr2line of the IWDT PCs lands in FreeRTOS
  `vListInsert` / `spinlock_acquire` / `esp_cpu_compare_and_set`,
  not a single application line. The interrupt-off path that held
  a core past `CONFIG_ESP_INT_WDT_TIMEOUT_MS=3000` is not proven,
  so this RC does not invent an IWDT fix. Rollback, AP retry,
  MQTT `command/reset`, and FAILSAFE are not the observed cause.
- Version bumped to `1.3.2-rc10` in both projects: `ESPGROWATT_VERSION` in
  `main/config.h`, `DISPLAY_VERSION` in `display/main/ui_common.h`,
  mockup headers, `README.md`, `display/README.md`, `docs/README.md`,
  `docs/configuration.md`, `docs/architecture.md`, `docs/web-ui.md`,
  `docs/ota.md`, `docs/tcp-debug.md`, `docs/mqtt.md`,
  `docs/jk-bms-ble.md`, `display/ui/README.md`. Display ETA
  formatters reject absurd MQTT hours; layout is otherwise unchanged.
  `GET /version` in source now reports `ui: "1.3.2-rc10"`.
- Both projects built for this RC. Not committed. Not final `1.3.2`.
  Not deployed: live `.231` remains inverter `1.3.2-rc9` (`ota_0`,
  `boot_count` 2534 at the last check in this change), live display
  `.230` remains `1.3.2-rc7`, `.232` remains `1.3.0`. Hardware
  verification of the ETA gate needs a later OTA of this RC to
  `.231` only.

## 1.3.2-rc9 (RC — OTA'd to `.231` for verification; failed; not committed; display `.230` still `1.3.2-rc7`) — 2026-12-29

- RC increment only (no major/minor/patch bump until verified deployment).
  Inverter MQTT now publishes the same provisional SOC ETA hours that
  `GET /jk_bms` and the web UI already show. `mqtt_client_publish_jk_bms()`
  publishes retained `sensor/jk-bms_time_to_full/state` and
  `sensor/jk-bms_time_to_empty/state` as `%.2f` hours whenever JK data is
  fresh (< 15 s), using `time_to_full_h` / `time_to_empty_h` from
  `jk_bms_trend_update()`. Those fields are filled as soon as a
  provisional slope exists (≥2 samples, non-zero span, non-zero slope,
  fresh) and remain filled when the strict `trend_valid` gate later
  passes. `-1` is published for a direction with no estimate. When JK
  is fresh but there is no provisional estimate, both topics publish
  `-1` / `-1` so retained MQTT values cannot leave a stale ETA on the
  display. `trend_valid` / `estimate_valid` remain the strict confidence
  flag (≥10 samples, ≥300 s span, |slope| ≥ 0.1 %/h, fresh). The web UI
  gate is unchanged. Display rendering is unchanged: `model.c` sets
  `estimate_valid` when either ETA topic arrives, and `battery_eta_block()`
  shows the matching direction, including `-1` for the inactive one.
- `jk_bms_ble_init()` now sets `time_to_full_h` / `time_to_empty_h` to
  `-1.0` after the BMS memset. Settings/device frames can mark JK fresh
  before the first cell-info trend update; without this, MQTT/HTTP would
  publish `0.00`, which is a valid 100%/0% ETA.
- Version bumped to `1.3.2-rc9` in both projects: `ESPGROWATT_VERSION` in
  `main/config.h`, `DISPLAY_VERSION` in `display/main/ui_common.h`,
  mockup headers, `README.md`, `display/README.md`, `docs/README.md`,
  `docs/configuration.md`, `docs/architecture.md`, `docs/web-ui.md`,
  `docs/ota.md`, `docs/tcp-debug.md`, `docs/mqtt.md`,
  `docs/jk-bms-ble.md`, `display/ui/README.md`. Display functional
  code is unchanged aside from the version bump.
  `GET /version` in source now reports `ui: "1.3.2-rc9"`. Previous
  `1.3.2-rc8` entry below is historical.
- Both projects built successfully. Not committed. Not final `1.3.2`.
  Later OTA'd to `.231` only for verification. Post-OTA `ui`
  `1.3.2-rc9`, `ota_0`; extra boots 2530–2534 were interrupt-watchdog
  resets and MQTT/HTTP published absurd provisional hours. Display
  `.230` remains `1.3.2-rc7`, `.232` remains `1.3.0`. Verification
  failed; do not treat rc9 as stable.

## 1.3.2-rc8 (RC — inverter observed live on `.231`; not committed; not sent to `.232`; display not OTA'd) — 2026-12-29

- RC increment only (no major/minor/patch bump until verified deployment).
  Inverter HTTP/TCP reliability: raise the lwIP socket table and httpd
  session budget so dashboard keep-alives cannot exhaust sockets while
  MQTT/Modbus/ICMP continue. `sdkconfig.defaults` sets
  `CONFIG_LWIP_MAX_SOCKETS=20` and `CONFIG_LWIP_TCPIP_TASK_STACK_SIZE=4096`.
  `web_ui_init()` sets `max_open_sockets=10` and `lru_purge_enable=true`.
  120 s OTA recv/send timeouts are unchanged. The httpd stack remains
  32768 bytes in internal DRAM.
- `main/tcp_debug.c` sets client `SO_RCVTIMEO` to 60 s. An idle or
  stuck debug client is closed so it cannot hold a socket forever.
  The TCP debug command set is unchanged.
- Version bumped to `1.3.2-rc8` in both projects: `ESPGROWATT_VERSION` in
  `main/config.h`, `DISPLAY_VERSION` in `display/main/ui_common.h`,
  mockup headers, `README.md`, `display/README.md`, `docs/README.md`,
  `docs/configuration.md`, `docs/architecture.md`, `docs/web-ui.md`,
  `docs/ota.md`, `docs/tcp-debug.md`, `docs/mqtt.md`,
  `docs/jk-bms-ble.md`, `display/ui/README.md`. Display functional
  code is unchanged aside from the version bump.
  `GET /version` in source now reports
  `ui: "1.3.2-rc8"`. Previous `1.3.2-rc7` entry below is historical.
- Both projects built successfully. Not committed. Not final `1.3.2`.
  `.232` was not updated and remains `ui` `1.3.0`, `boot_count` 25.
  Display source is `1.3.2-rc8`; display `.230` was not OTA'd and
  remains `ui` `1.3.2-rc7`, `ota_1`, `boot_count` 706.
- Around 11:07–11:09 on 2026-12-29, live `.231` ping worked and MQTT
  `growatt/*` / `jk-bms/*` kept publishing, but HTTP port 80 and TCP
  debug 1234 accepted then reset/closed with no payload. This host
  had dashboard keep-alive sockets from Chrome and Cursor to
  `.231:80`. At 11:14 HTTP recovered without a reboot on the then
  live rc6 image. `GET /version`: `ui` `1.3.2-rc6`, `partition`
  `ota_0`, `boot_count` 2526, `rollback_count` 3, `ota_state` 2,
  `health_ok` true, `last_panic_count` 0. The stall matches lwIP
  socket / httpd session exhaustion: MQTT/Modbus/ICMP continued, new
  HTTP/TCP-debug accepts RST, then HTTP recovered on the same boot.
  Exact live socket occupancy was not dumped.
- After that rc6 recovery snapshot, `.231` later answered
  `GET /version` with `ui` `1.3.2-rc8`, `partition` `ota_1`,
  `boot_count` 2527, `ota_state` 1, `health_ok` true. This PM
  session did not run that OTA; the live image is recorded as
  observed. Shortly after, `/version` timed out once, then the
  device was on `boot_count` 2528. Early 2528 snapshot: uptime ~7 s,
  `poll_count` 1, `health_ok` false, JK offline, MQTT not yet
  connected. `last_panic_count` remained 0. A 60 s watch on boot
  2528 kept `ui` `1.3.2-rc8`, `ota_1`, and `boot_count` 2528;
  `health_ok` became true; `ota_state` became 2.
- Later PM snapshot on boot 2528: `GET /version` `ui` `1.3.2-rc8`,
  `partition` `ota_1`, `boot_count` 2528, `rollback_count` 3,
  `ota_state` 2, `health_ok` true, `health_reason`
  `first successful poll + MQTT connected`, `last_panic_count` 0.
  `GET /status.json`: `modbus_online` true, `poll_count` 8,
  `poll_failures` 0, `status_text` `PV Charging + Discharge`,
  `mark_valid_done` true, STA `192.168.8.231`. `GET /jk_bms`:
  online, SOC 31, `battery_current` 26.18, `estimate_valid` false,
  `trend_sample_count` 3, `time_to_full_h` 1.15, `time_to_empty_h`
  -1. TCP debug banner present; HEAP/STATUS `free_heap` ~6896959,
  `uptime` 79750 ms, polls 8, failures 0, polling ENABLED, online
  YES. `GET /mqtt_status`: connected, `disconnects` 0,
  `publish_success` 460, `publish_failed` 0. `GET /syslog_status`:
  enabled, host `10.0.0.2:5514`, hostname `Home`, `sent` 157,
  `dropped` 12, `queue_drops` 11, `dropped_not_started` 11,
  `wifi_disconnects` 0, `mqtt_disconnects` 0. Concurrent 8×
  `GET /version` all returned HTTP 200 with `1.3.2-rc8` / boot
  2528 / `health_ok` true. A long soak of the socket fix was not
  run. The extra reboot 2527 → 2528 after the rc8 image came up
  remains unexplained; `last_panic_count` stayed 0. Historical
  `.231` reboots with `last_panic_count` 0 remain open.

## 1.3.2-rc7 (RC — display OTA'd to `.230` for verification; inverter source not deployed; no commit) — 2026-12-29

- RC increment only (no major/minor/patch bump until verified deployment).
  Display view 1 home card: load percent moves under the CONSUMPTION
  watts as a Montserrat 16 sub (`11%`, or `-` when metrics are stale),
  keeping the previous colouring (blue `< 20%`, green `20–80%`, red
  `> 80%`). The former LOAD% block is replaced by an ETA block: caption
  `ETA FULL` while charging, `ETA EMPTY` while discharging, or `ETA`
  when idle; value is the matching time (`2h 15m` / `3h 40m`) or `-`
  when idle, stale, or no estimate.
- View 1 ETA uses existing `battery_is_charging()` /
  `battery_is_discharging()` and a companion `battery_eta_block()` that
  shares the same MQTT/`estimate_valid` + `JK_FRESH_MS` gate as
  `battery_time_estimate_text()`. The display does not use the inverter
  web UI provisional-hour rule. Last good ETA is retained on stale the
  same way views 2/3 `soc_sub` already does (`last_estimate_valid`).
  Views 2/3 metric structure is unchanged; `soc_sub` still shows the
  combined `"ETA full 2h 15m"` line.
- `display/ui/lcd_monitor_mockup.html` renders the view-1 card (one
  device on the page) with load % under consumption and the ETA block.
  Views 2/3 keep the generic `metrics3` card.
- Version bumped to `1.3.2-rc7` in both projects: `ESPGROWATT_VERSION` in
  `main/config.h`, `DISPLAY_VERSION` in `display/main/ui_common.h`,
  `display/ui/lcd_monitor_mockup.html` header, `README.md`,
  `display/README.md`, `display/ui/README.md`, `docs/README.md`,
  `docs/configuration.md`, `docs/web-ui.md`, `docs/jk-bms-ble.md`,
  `docs/mqtt.md`, `docs/ota.md`, `docs/architecture.md`,
  `ui/inverter_state_mockup.html`. Inverter functional code is unchanged
  aside from the version bump.
  `GET /version` in source now reports `ui: "1.3.2-rc7"`. Previous
  `1.3.2-rc6` entry below is historical.
- Display `1.3.2-rc7` was OTA'd to `192.168.8.230` via `POST /ota`.
  `/dev/ttyACM0` was not present. Pre-OTA, `.230` was `ui`
  `1.3.2-rc4`, `partition` `ota_0`, `boot_count` 705, `health_ok`
  true. Post-OTA PM recheck: `GET /version` returned `ui`
  `1.3.2-rc7`, `partition` `ota_1`, `boot_count` 706,
  `rollback_count` 0, `ota_state` 1, `health_ok` true,
  `last_panic_count` 0. `GET /syslog_status`: enabled, host
  `10.0.0.2:5514`, tag `ESPGrowattDisplay`, hostname `GRWDisplay`,
  `sent` 35, `dropped` 0. A 60 s distribution watch kept
  `boot_count` at 706 and `health_ok` true. `ota_state` 1 is the
  boot snapshot (`ESP_OTA_IMG_PENDING_VERIFY`); that field is not
  refreshed after mark-valid. LCD view-1 layout was not visually
  confirmed on the physical panel; verification is HTTP only.
  Inverter source was `1.3.2-rc7` at that display OTA and was not
  deployed by it. Last successful `.231` snapshot earlier was `ui`
  `1.3.2-rc6`, `boot_count` 2526, `health_ok` true. At that display
  OTA, `GET /version` on `.231` still reset the connection. Later
  HTTP recovery on the same rc6 boot is recorded in the rc8 entry.
  `.232` remains `1.3.0`, `ota_0`, `boot_count` 25. Not committed.
  Do not claim the inverter reboot cause is closed, or final `1.3.2`.

## 1.3.2-rc6 (RC — inverter OTA'd to `.231` for verification; not committed; not sent to `.232`) — 2026-12-29

- RC increment only (no major/minor/patch bump until verified deployment).
  Web UI BMS ETA now uses the samples already collected and shows only
  the relevant direction. `jk_bms_trend_update()` still computes a
  least-squares SOC slope from the RAM ring. As soon as a slope can be
  computed (≥2 samples, non-zero time span, JK data fresh < 15 s) and
  the slope is non-zero, it fills `time_to_full_h` when the slope is
  positive and `time_to_empty_h` when the slope is negative. That
  provisional fill happens even before the strict 10-sample / 300 s /
  0.1 %/h thresholds. `trend_valid` / `estimate_valid` remain the
  existing strict confidence flag.
- `GET /jk_bms` exposes the provisional hour fields while fresh, even
  when `estimate_valid` is false. Slope and sample count remain visible
  while fresh so the UI can show the improving estimate.
- Dashboard BMS ETA card (`renderDashBmsEta()` in `main/web/app.js`):
  charging (`battery_current > 0.2` A) shows Full from `time_to_full_h`
  when that value is ≥ 0, and Empty is `—`; discharging
  (`battery_current < -0.2` A) shows Empty from `time_to_empty_h` when
  that value is ≥ 0, and Full is `—`; idle or offline shows both `—`.
  The card does not require `estimate_valid`. If the pack is charging
  or discharging but the matching hour field is still `-1` (fewer than
  2 samples, or slope not yet in that direction), `—` is shown.
- `/jk-bms` ETA text uses the same direction rule: `ETA full …` only
  while charging, `ETA empty …` only while discharging, with no
  fallback to the other direction. Slope and sample count are shown
  whenever the BMS is online and fresh data exists, even if
  `estimate_valid` is false.
- MQTT still publishes `sensor/jk-bms_time_to_full/state` and
  `sensor/jk-bms_time_to_empty/state` only when fresh and `trend_valid`
  (≥10 samples, ≥300 s span, |slope| ≥ 0.1 %/h). Display ETA UI stays
  on that strict MQTT gate. `ui/inverter_state_mockup.html` matches the
  new web direction rule and can show a provisional ETA while
  `estimate_valid` is false.
- Version bumped to `1.3.2-rc6` in both projects: `ESPGROWATT_VERSION` in
  `main/config.h`, `DISPLAY_VERSION` in `display/main/ui_common.h`,
  `display/ui/lcd_monitor_mockup.html` header, `README.md`,
  `display/README.md`, `display/ui/README.md`, `docs/README.md`,
  `docs/configuration.md`, `docs/web-ui.md`, `docs/jk-bms-ble.md`,
  `docs/mqtt.md`, `docs/ota.md`, `docs/architecture.md`,
  `ui/inverter_state_mockup.html`. Display functional code is unchanged
  aside from the version bump.
  `GET /version` in source now reports `ui: "1.3.2-rc6"`. Previous
  `1.3.2-rc5` entry below is historical.
- Later deployed to `.231` (`192.168.8.231`) via OTA for verification
  only. Pre-OTA, `.231` was still on `1.3.2-rc5`. After OTA,
  `GET /version` on `.231` returned `ui` `1.3.2-rc6`, `partition`
  `ota_0`, `boot_count` 2525, `health_ok` true. An extra reboot then
  raised `boot_count` to 2526. HTTP reset for a window after that
  OTA; HTTP later recovered. Last successful earlier `GET /version`
  succeeded: `ui` `1.3.2-rc6`, `partition` `ota_0`, `boot_count`
  2526, `rollback_count` 3, `ota_state` 2, `health_ok` true,
  `health_reason` `first successful poll + MQTT connected`,
  `last_panic_count` 0. Last successful earlier `GET /status.json`:
  `modbus_online` true, `poll_failures` 0, `status_text`
  `PV Charging + Discharge`, `mark_valid_done` true, `boot_count`
  2526. Last successful earlier `GET /jk_bms`: online, SOC 31,
  `battery_current` -0.37, `estimate_valid` true,
  `trend_sample_count` 16, `trend_slope_pct_per_h` 2.653,
  `time_to_full_h` 26.01, `time_to_empty_h` -1. The live homepage
  and `/app.js` then contained the rc6 web ETA code (`1.3.2-rc6` in
  HTML; provisional-hour JS present). The inverter reboot cause is not
  closed. `.232` was not updated and remains `1.3.0`, `boot_count`
  25. Not committed. At that inverter OTA the display was not
  flashed. Later display `1.3.2-rc7` OTA to `.230` is recorded in
  the rc7 entry. Do not claim final `1.3.2`. A later `GET /version`
  on `.231` then reset the connection; the recovered HTTP snapshot
  above was the last successful earlier reading at that time. HTTP
  later recovered on the same rc6 boot without a reboot; that
  recovery is recorded in the rc8 entry.

## 1.3.2-rc5 (RC — deployed to `.231` for verification; not committed; not sent to `.232`) — 2026-12-29

- RC increment only (no major/minor/patch bump until verified deployment).
  Inverter boot/panic diagnostics are replayed over syslog after
  the syslog worker is allowed to send. `boot_diag_init()` still runs
  before Wi-Fi and syslog, so it logs to serial only.
  `syslog_client_init()` still starts only after `settings_load` and
  `init_wifi`. `init_wifi()` does not wait for STA IP, and the worker
  gates sends while `!mqtt_client_wifi_ready()` or while polling/syslog
  is paused. The worker therefore calls `boot_diag_syslog_report()` once,
  on the first ungated loop (`mqtt_client_wifi_ready()` true and not
  paused; AP mode counts as ready), before draining later queued
  messages.
  `app_main()` no longer enqueues the report immediately after
  `syslog_client_init()`, so those lines are not sitting at the head of
  the 32-entry drop-oldest queue during the Wi-Fi wait. The report is
  not called while holding `s_queue_mux`.
- The replayed report includes a human-readable `esp_reset_reason()`
  (panic, interrupt watchdog, task watchdog, brownout, power-on,
  software reset, and the other IDF values), `boot_count`, stored NVS
  panic record if valid (reason, task, pc, uptime, heap), RAM panic
  record if valid, previous-boot RTC breadcrumb if valid, and current
  free internal heap / largest free block. Lines are kept short so the
  96-byte syslog MSG buffer does not drop the useful fields.
- Panic capture remains ISR/panic-safe: `__wrap_esp_panic_handler()` /
  `boot_diag_panic_ram_capture()` still write only the `.rtc_noinit`
  RAM record (no syslog, no locks, no heap, no NVS).
- New RTC `.rtc_noinit` breadcrumb (`boot_diag_breadcrumb_update()`)
  stores uptime, free internal heap, largest free block, and last
  action. The watchdog heartbeat refreshes uptime/heap; the polling
  loop records `polling` / `poll_off` / `modbus`. No NVS write on
  breadcrumb update. `boot_diag_init()` snapshots the previous boot's
  breadcrumb before resetting the live record.
- `GET /version` and `GET /status.json` panic fields are unchanged.
- Version bumped to `1.3.2-rc5` in both projects: `ESPGROWATT_VERSION` in
  `main/config.h`, `DISPLAY_VERSION` in `display/main/ui_common.h`,
  `display/ui/lcd_monitor_mockup.html` header, `README.md`,
  `display/README.md`, `display/ui/README.md`, `docs/README.md`,
  `docs/configuration.md`, `docs/web-ui.md`, `docs/ota.md`,
  `docs/architecture.md`. Display functional code is unchanged aside
  from the version bump. `GET /version` in source now reports
  `ui: "1.3.2-rc5"`. Previous `1.3.2-rc4` entry below is historical.
- Deployed to `.231` (`192.168.8.231`) via OTA for verification only.
  Pre-OTA, `.231` was `ui` `1.3.2-rc4`, `partition` `ota_0`,
  `boot_count` 2523. After OTA, `GET /version` on `.231` returned
  `ui` `1.3.2-rc5`, `partition` `ota_1`, `boot_count` 2524,
  `rollback_count` 3, `ota_state` 1, `health_ok` true,
  `health_reason` `"first successful poll + MQTT connected"`,
  `last_panic_count` 0. `ota_state` 1 is the boot snapshot
  (`ESP_OTA_IMG_PENDING_VERIFY`); that field is not refreshed after
  mark-valid. `GET /status.json` also reported `mark_valid_done` true
  and the same `health_ok` / `health_reason`; `polling_enabled` true,
  `modbus_online` true, `poll_failures` 0, Wi-Fi STA `192.168.8.231`,
  status `"PV Charging + Discharge"`. `GET /jk_bms`: connected/online,
  16 cells, SOC 30 then 29–30, ~53.4 V, `errors` 0,
  `settings_valid` true, `trend_sample_count` 6, `estimate_valid`
  false (expected so soon after reboot). `GET /syslog_status`:
  enabled, host `10.0.0.2:5514`, level 0, hostname `Home`. After
  boot, `sent` was growing (297 at PM recheck), `dropped` 9,
  `queue_drops` 8, `dropped_not_started` 11, `send_failed` 1,
  `gated` 58, `wifi_disconnects` 0. Device counters show syslog
  sending after boot; boot-time drops remain. The syslog collector
  content was not readable (HTTPS 404 / UDP 5514), so the
  `boot_diag` syslog lines were not observed on the collector. A
  60-second watch after health, and a later PM recheck, kept
  `boot_count` at 2524. This is still an RC (`1.3.2-rc5`); remaining
  verification continues from this `.231` boot. Do not claim the
  inverter reboot cause is closed (`last_panic_count` is still 0).
  Not committed. `.232` was not updated and remains `ui` `1.3.0`,
  `ota_0`, `boot_count` 25, `health_ok` true. The display was not
  flashed.

## 1.3.2-rc4 (RC — deployed to `.231` for verification; not committed; not sent to `.232`) — 2026-12-29

- RC increment only (no major/minor/patch bump until verified deployment).
  Dashboard JK-BMS section gains a dedicated **BMS ETA** metric card
  (`main/web_ui.c`, rendered by `renderDashBmsEta()` in `main/web/app.js`
  from the existing `GET /jk_bms` poll). The card shows time to full
  (`time_to_full_h`) and time to empty (`time_to_empty_h`) as `Xh Ym`
  when the BMS is `online` and `estimate_valid`; otherwise both values
  are `—`. The unused direction stays `-1` from the inverter and renders
  as `—`. The previous one-line ETA in the BMS current card subtitle is
  removed so the two hour values have their own block. The `/jk-bms`
  page ETA rows are unchanged.
- Version bumped to `1.3.2-rc4` in both projects: `ESPGROWATT_VERSION` in
  `main/config.h`, `DISPLAY_VERSION` in `display/main/ui_common.h`,
  `display/ui/lcd_monitor_mockup.html` header, `README.md`,
  `display/README.md`, `display/ui/README.md`, `docs/README.md`,
  `docs/configuration.md`, `docs/web-ui.md`. Display functional ETA UI
  is unchanged aside from the version bump. `GET /version` now returns
  `ui: "1.3.2-rc4"` in both projects. Previous `1.3.2-rc3` entry below
  is historical.
- Deployed to `.231` (`192.168.8.231`) via OTA for verification only.
  After OTA, `GET /version` on `.231` returned `ui` `1.3.2-rc4`,
  `partition` `ota_0`, `boot_count` 2522, `health_ok` true,
  `health_reason` `"first successful poll + MQTT connected"`.
  `GET /status.json`: `modbus_online` true, `poll_failures` 0.
  `GET /jk_bms`: `online` true; `estimate_valid` still false shortly
  after boot because the RAM trend buffer needs more samples. A
  60-second watch kept `boot_count` at 2522. This is still an RC
  (`1.3.2-rc4`); remaining verification continues from this `.231`
  snapshot. Not committed. `.232` was not updated and remains `1.3.0`.
  The display was not flashed; `DISPLAY_VERSION` in source is
  `1.3.2-rc4`, and the live display was not part of this deploy.

## 1.3.2-rc3 (RC, build only — not verified or deployed; no commit) — 2026-12-29

- RC increment only (no major/minor/patch bump until verified deployment).
  Stability fixes so the 1.3.2 trend-only SOC ETA can be kept without
  the reboot/instability risk found in review. Estimator behaviour is
  unchanged: 30 s interval, 10 samples, 300 s span,
  |slope| ≥ 0.1 %/h, 15 s freshness, RAM-only (no NVS), reset on reboot.
- `GET /jk_bms` (`jk_bms_handler` in `main/web_ui.c`): `last_update_ms`
  is an age in milliseconds computed as `unsigned long long` but was
  formatted with `%lu`. The format is now `%llu`. The rest of that
  format string still matches its arguments, including the rc1 ETA
  fields `time_to_full_h`, `time_to_empty_h`, `estimate_valid`,
  `trend_slope_pct_per_h`, and `trend_sample_count`.
- JK parse (`main/jk_bms_ble.c`): settings / cell / device frames no
  longer copy a full `jk_bms_state_t` onto the 8192-byte `jk_bms_ble`
  task stack. Parse mutates live state under the existing app-state
  lock. Cell-count clamping, CRC validation in notify reassembly, and
  parse staying off the 4 KB NimBLE host task are unchanged. Logging
  and `error_log_note_jk()` run after the lock is released.
- Trend ring: the 256-sample buffer (~4096 bytes) is allocated in PSRAM
  (`heap_caps_malloc(..., MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)`), with
  an internal-heap fallback if PSRAM is unavailable. Still no NVS
  persistence.
- MQTT still publishes `sensor/jk-bms_time_to_full/state` and
  `sensor/jk-bms_time_to_empty/state` only when fresh and `trend_valid`.
  The legacy `jk_bms` JSON topic is unchanged. Display ETA UI from rc1
  is unchanged aside from the version bump.
- Version bumped to `1.3.2-rc3` in both projects: `ESPGROWATT_VERSION` in
  `main/config.h`, `DISPLAY_VERSION` in `display/main/ui_common.h`,
  `display/ui/lcd_monitor_mockup.html` header, `README.md`,
  `display/README.md`, `display/ui/README.md`, `docs/README.md`,
  `docs/configuration.md`, `docs/web-ui.md`, `docs/mqtt.md`,
  `docs/jk-bms-ble.md`. `GET /version` now
  returns `ui: "1.3.2-rc3"` in both projects. Do not claim the feature
  is verified or deployed. Previous `1.3.2-rc2` entry below is historical.

## 1.3.2-rc2 (RC, build only — not verified or deployed; no commit) — 2026-12-29

- RC increment only (no major/minor/patch bump until verified deployment).
  Version stamping fix: the six `PAGE_*_HTML` header lines in `main/web_ui.c`
  hard-coded the literal `1.3.2-rc1` inside raw string literals; each is now
  split at the version point so the header uses `ESPGROWATT_VERSION` via
  string-literal concatenation (`)HTML" ESPGROWATT_VERSION R"HTML(`). No
  hard-coded `1.3.2-rc1` / `1.3.2-rc2` literal remains in `main/web_ui.c`.
  `main/web/app.js` already overwrites `.fw-version` from `GET /version`
  (`ui: ESPGROWATT_VERSION`), so the runtime display is unchanged. No other
  hard-coded version literal in `main/` (comments in `jk_bms_ble.c` / `.h`,
  `mqtt_client_app.c` are history, not version stamps).
- Version bumped to `1.3.2-rc2` in both projects: `ESPGROWATT_VERSION` in
  `main/config.h`, `DISPLAY_VERSION` in `display/main/ui_common.h`,
  `display/ui/lcd_monitor_mockup.html` header, `README.md`,
  `display/README.md`, `display/ui/README.md`, `docs/README.md`,
  `docs/configuration.md`, `docs/web-ui.md`. `docs/mqtt.md` and
  `docs/jk-bms-ble.md` keep their `1.3.2-rc1` feature attributions
  (the trend-only ETA feature was introduced in rc1). `GET /version` now
  returns `ui: "1.3.2-rc2"` in both projects. Do not claim the feature is
  verified or deployed. Previous `1.3.2-rc1` entry below is historical.

## 1.3.2-rc1 (RC, build only — not verified or deployed; no commit) — 2026-12-29

- RC increment only (no major/minor/patch bump until verified deployment).
  Trend-only SOC estimate, computed on the inverter from a RAM ring buffer
  of 256 `0x02` cell-info samples (≥30 s apart, least-squares SOC vs.
  time). Valid only with ≥10 samples, ≥300 s span, |slope| ≥ 0.1 %/h and
  fresh data (<15 s); `time_to_full_h = (100 − soc) / slope` when slope
  > 0, `time_to_empty_h = soc / |slope|` when slope < 0 (100%/0% → 0,
  still valid). RAM-only (no NVS); estimate resets on reboot. Exposed in
  `GET /jk_bms` as `time_to_full_h`, `time_to_empty_h`, `estimate_valid`,
  `trend_slope_pct_per_h`, `trend_sample_count` under the 15 s freshness
  gate, and as retained MQTT sensor topics
  `sensor/jk-bms_time_to_full/state` / `sensor/jk-bms_time_to_empty/state`
  (hours, only when fresh and `trend_valid`). The legacy `jk_bms` JSON
  topic is unchanged.
- Display: `model.c` parses the two MQTT topics into `device_live_t`
  (`time_to_full_h`, `time_to_empty_h`, `estimate_valid`, `estimate_ms`),
  freshness gated with `JK_FRESH_MS` (60 s); no remaining/nominal-capacity
  parsing. `logic.c` provides pure `battery_time_estimate_text()` —
  "ETA full 2h 15m" / "ETA empty 3h 40m" / "—" — with unit tests in
  `display/tests/logic_test.c`. `ui_home.c` shows the ETA in the `soc_sub`
  row, retaining the last good estimate (like `last_soc`) when stale.
  Mockup (`display/ui/lcd_monitor_mockup.html`) mirrors the new display.
- Web UI: the dashboard JK-BMS card now shows the trend estimate as
  `dash-bms-eta` (next to `dash-bms-flow` / `dash-bms-flow-w`) in
  `main/web_ui.c` / `main/web/app.js`, rendered from the existing
  `GET /jk_bms` poll as `ETA full Xh Ym` / `ETA empty Xh Ym` /
  `—` (rounded to the nearest minute; `0h 0m` when the corresponding
  hour is 0) when `estimate_valid` and `online`, otherwise `—`.
  Build-only, not verified or deployed.
- Web UI: the `/jk-bms` page now has its own JK-BMS ETA card (distinct
  from the dashboard `dash-bms-eta`), in `main/web_ui.c` (`jk-eta`,
  `jk-eta-slope`, `jk-eta-samples` next to `jk-summary-soc` /
  `jk-summary-power` / `jk-summary-avg`) and rendered by `renderJk()`
  in `main/web/app.js` from the existing `GET /jk_bms` poll via
  `state.jk` (no new fetch). When `estimate_valid` and `online`, it
  shows `ETA full Xh Ym` from `time_to_full_h` when charging
  (`battery_current > 0.2` A or `trend_slope_pct_per_h > 0`), `ETA empty
  Xh Ym` from `time_to_empty_h` when discharging, or `0h 0m` when the
  corresponding hour value is 0 (rounded to the nearest minute), plus
  the slope (`trend_slope_pct_per_h`) and sample count
  (`trend_sample_count`); otherwise `—` and slope/samples cleared.
  Build-only, not verified or deployed.
- `status_json_handler` fix (1.3.2-rc1, build only — not verified or
  deployed): the diagnostic tail now uses `%s` (not `%%s`) for
  `health_reason` / `last_panic_reason` / `last_panic_task` and passes
  `last_poll_ms` (poll age), `poll_successes`, `poll_failures`, and
  `last_poll_duration_ms` in format order. The pre-fix build emitted
  literal `%s` strings and shifted values between these fields.
- Version bumped to `1.3.2-rc1` in both projects: `ESPGROWATT_VERSION` in
  `main/config.h`, `DISPLAY_VERSION` in `display/main/ui_common.h`, six
  `main/web_ui.c` header strings, `display/ui/lcd_monitor_mockup.html`,
  `README.md`, `display/README.md`, `display/ui/README.md`, `docs/README.md`,
  `docs/configuration.md`, `docs/web-ui.md`, `docs/mqtt.md`,
  `docs/jk-bms-ble.md`. `GET /version` now returns `ui: "1.3.2-rc1"` in
  both projects. Do not claim the feature is verified or deployed.

## 1.3.1 (final — promoted from verified 1.3.1-rc10; no commit, no deployment yet) — 2026-12-28

- Final promotion only (no `-rcN` suffix, no major/minor/patch change
  beyond removing the RC suffix). The cleaned `1.3.1-rc10` was verified
  PASS via `ttyACM0` only on `.230` (360 s / 5-min stability): SHA256
  `9220e095a2a080795d6abd03517bfdb9432f1494ce25e79d144c9328eeeabafa`,
  1,698,176 bytes, 46% free, `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=4096`
  verified in `display/sdkconfig`, `git describe: v1.1.14-16-g2948714-dirty`,
  27 dirty files. The cleanup that produced this verified build pruned
  diagnostic-only logging (`ui_home`, `main` `log_boot_step`, `boot_diag`
  cache/entry logs, `mqtt_mon` `poll_diag`, `ota_http` handler timing,
  `syslog` lock_work/sendto logs, `wifi_app` `log_wifi_state`, `ui_setup`
  save logs) and fixed 3 stale docs (`CHANGELOG` rc10 pending→verified,
  `docs/ota.md` rc8→rc10, `docs/web-ui.md` rc9→rc10).
- Version bumped to `1.3.1` in both projects: `DISPLAY_VERSION` in
  `display/main/ui_common.h`, `ESPGROWATT_VERSION` in `main/config.h`,
  six `main/web_ui.c` header strings, `display/ui/lcd_monitor_mockup.html`,
  `README.md`, `display/README.md`, `display/ui/README.md`, `docs/README.md`,
  `docs/configuration.md`, `docs/web-ui.md`, `docs/ota.md`. `GET /version`
  now returns `ui: "1.3.1"` in both projects.
- Final build verification (display only, `cd display && idf.py build`,
  no flash/OTA/commit yet): SHA256
  `aadc766f89f5bef0302febf487351a71d93d7ef2c86247e36bf4d32f3e65fcd9`,
  size `0x19e970`, 1,698,160 bytes, 46% free (0x161690 of 0x300000
  partition). `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=4096` verified in
  `display/sdkconfig` and `display/build/config/sdkconfig.h`. Next step:
  Git expert commit, then `ttyACM0` flash to `.230` only, then verify
  5-min ping stability, `GET /version` + `GET /syslog_status`, MQTT
  `metrics received`, no ENOSPC storm, no panic, `free_internal` stable.
  No `.231` / `.232` deployment.

## 1.3.1-rc10 (verified 360 s PASS on `.230`; no commit, no deployment) — 2026-12-28

- RC increment only (no major/minor/patch bump until verified on `.230`).
  Display only fix for the reproducible `free_internal` collapse / ENOSPC
  on rc9 (3× `ttyACM0` flash, build SHA256
  `1f470003b8d1b1f6fd05414ad9adf7921359ed210bc3a5a5d62bde230204bdb1`,
  size `0x19fef0`, 1,703,664 bytes, 46% free, dirty 27 files). rc9 fixes
  (`buffer.size` 8192→1024, `WIFI_PS_NONE`) reduced `wifi:m f null` from
  60/31 to 1, but the collapse persisted: `MQTT starting ... free_internal=3167
  largest_free_internal=6144`; `MQTT start: free_internal=903
  largest_free_internal=6144` before `esp_mqtt_client_start()`; then
  `esp_mqtt_client_start OK: free_internal=547 largest_free_internal=336`,
  then immediately `ENOSPC: keeping socket for backoff, free_internal=15
  largest_free_internal=0`. No `MQTT connected`, no `metrics received`,
  `metrics_fresh=0` forever. Flash 3: `free_internal` cycles 43–155,
  `largest_free_internal` 16–128, ENOSPC 22 in combined logs,
  `sendto 10.0.0.2:5514 failed: 12`, all HTTP/ping polls failed
  (No route to host), 100% ping loss over 5 min, `wifi:m f null` 1
  occurrence each log. Watchdog feeding (15→30+), no panic/IWDT.
- Root causes and fixes:
  - Internal-heap fragmentation, not exhaustion: free internal is already
    ~3.5 k at boot after the LVGL pool (64 KiB BSS), task stacks
    (`ota_finalize` 16 KiB internal, `health_check` 4 KiB, watchdog 2 KiB,
    `tcpip` 4 KiB, MQTT worker 6,144 B internal, `device_ping` ping 4 KiB)
    and static BSS (`s_payload` 6144, `payload_buf` 6144, `ota_handler`
    buf 8192). Upstream `esp_mqtt_client_start()` creates the worker task
    via plain `xTaskCreate()` (no `MALLOC_CAP_SPIRAM` — see
    `display/patches/mqtt_client_psram.patch`, not applied) and
    `esp_mqtt_set_config()` allocates `in_buffer`/`out_buffer` via plain
    `malloc()` (upstream `mqtt_client.c:435`, `mqtt_msg.c:625`).
    `SPIRAM_MALLOC_ALWAYSINTERNAL=16384` made every `malloc()` ≤16 KiB
    prefer internal DRAM for the life of the client (TLS/lwIP buffers too),
    collapsing the free block within <1 s of MQTT start. ENOSPC is a
    symptom of the collapsed TX queue, not a syslog leak: syslog queue/
    work buffers are already PSRAM.
  - Fix: `SPIRAM_MALLOC_ALWAYSINTERNAL` 16384 → 4096 in
    `display/sdkconfig.defaults` (malloc() ≤4 KiB stays internal, >4 KiB
    prefers PSRAM; Wi-Fi DMA buffers use `MALLOC_CAP_DMA|INTERNAL`
    explicitly and are unaffected). Move static BSS to PSRAM
    (`heap_caps_malloc`, `MALLOC_CAP_SPIRAM|8BIT`): `mqtt_mon.c` `s_payload`
    (6144, allocated in `mqtt_mon_init()`), `model.c` `s_dev` (4×
    `device_live_t`), `topic_buf`/`payload_buf` (160/6144) and
    `model_process_queue` `msg` (allocated in `model_init()`),
    `ota_http.c` `buf` (8192, allocated in `ota_http_start()`).
    `main.c` `watchdog_heartbeat` (2 KiB) → PSRAM via `xTaskCreateWithCaps`
    (no cache-freeze / `esp_ota_*` calls in the heartbeat loop).
    `health_check` (4 KiB, must stay internal for
    `esp_ota_mark_app_valid_cancel_rollback()`) and `ota_finalize` (16 KiB,
    must stay internal for `esp_ota_end()`) unchanged; MQTT worker stack
    (6,144 B internal) unchanged (upstream `xTaskCreate()` has no caps).
  - Confirmed intact: rc9 MQTT `buffer.size` 1024 / `out_size` 512,
    `WIFI_PS_NONE` after `esp_wifi_start()`, MQTT defer
    `largest_free_internal() >= 6144`, 30 s network/reconnect timeouts,
    keepalive 30 s, 30 s disconnect backoff + `s_auto_reconnect_pending`,
    syslog 500 ms pacing / ENOSPC keep-socket / 30 s backoff,
    `CONFIG_LWIP_MAX_SOCKETS=20`, `tcpip` stack 4096, LVGL adapter 16 KiB
    PSRAM, `net_task` 16 KiB PSRAM, `device_ping` 16 KiB PSRAM.
- Version bumped to `1.3.1-rc10` in both projects (RC increment only):
  `DISPLAY_VERSION` in `display/main/ui_common.h`, `ESPGROWATT_VERSION`
  in `main/config.h`, six `main/web_ui.c` header strings,
  `display/ui/lcd_monitor_mockup.html`, `README.md`, `display/README.md`,
  `display/ui/README.md`, `docs/*.md`, `docs/README.md`. No commit, no
  deployment (build only, per PM). Next step: flash via `ttyACM0` to
  `.230` only after user approval, then verify 5-min ping stability,
  `GET /version` + `GET /syslog_status`, MQTT `metrics received`, no
  ENOSPC storm, no panic, `free_internal` stable.
- Final rc10 build verification: SHA256
  `fdf45398595a1154568cdf534594636baef0c9cc794fabb48a7a773c4880b94f`,
  size `0x1a02f0`, 1,704,688 bytes, 46% free. `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=4096`
  verified in `display/sdkconfig` / `display/build/config/sdkconfig.h`. The
  first rc10 build (SHA256 `028f7649d3882b202895b256f398a9db5ba9e798044b290d874007f9f43bb89c`)
  still had `16384` in the generated `sdkconfig`; `idf.py reconfigure`
  did not regenerate it, so deleting `display/sdkconfig` and rebuilding
  applied the 4096 threshold. Cleaned rc10 verification (diagnostic-only
  logging pruned, 3 stale docs fixed): PASS, 360 s / 5-min stability on
  `.230` via `ttyACM0` only, SHA256
  `9220e095a2a080795d6abd03517bfdb9432f1494ce25e79d144c9328eeeabafa`,
  1,698,176 bytes, 46% free, `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=4096`
  verified. Promoted to final `1.3.1` — see the entry above.

## 1.3.1-rc9 (build only — pending `.230` verification; no commit, no deployment) — 2026-12-28

- RC increment only (no major/minor/patch bump until verified on `.230`).
  Display only fix for the reproducible `free_internal` collapse /
  `wifi:m f null` / 49 s MQTT disconnect cycle on rc8 (3× `ttyACM0`
  flash, build SHA256 `2bbd85083cbdf40291fe214fb53b2f9f85333971c09884593454b8a973352331`,
  size `0x19fee0`, 1,703,648 bytes, 46% free, dirty 27 files, boots
  678/681/682). `Deferred mark valid: health_ok=1` exactly once at
  ~17,085 ms all 3, `STA IP 192.168.8.230`, `locked=1`, `httpd_start
  attempt 1/3 OK`, `MQTT connected` at ~17–18 s, `metrics_fresh 0 → 1`
  initially; then ping/HTTP dead — 1/3 replies at ~1 s, then 0/20
  (100% loss), `GET /version` / `GET /syslog_status` empty after ~16 s.
  Watchdog `feed_count` reached 300 / 90+ with no panic/IWDT, so the
  failure is not a watchdog defect. MQTT disconnected every ~49 s
  (6 in 300 s), `auto_reconnect_pending=1`, `next_retry_ms` ~30 s later;
  `metrics_fresh` `1 → 0` at 60 s stale (age=60014 ms) then permanently
  0. `wifi:m f null`: 60 (flash 2), 31 (flash 3), clustered 44–48 s and
  87–91 s. ENOSPC: 10 per 300 s capture, `free_internal` 3,535 → 83–139,
  `largest_free_internal` 112–48, `syslog sendto 10.0.0.2:5514 failed: 12`.
- Root causes and fixes:
  - Internal-heap fragmentation, not exhaustion: free internal is already
    ~3.5 k at boot after the LVGL pool (64 KiB BSS), task stacks
    (`ota_finalize` 16 KiB internal, `health_check` 4 KiB, watchdog 2 KiB,
    `tcpip` 4 KiB, MQTT worker 6,144 B internal, `device_ping` ping 4 KiB),
    static BSS (`s_payload` 6144, `payload_buf` 6144, `ota_handler` buf
    8192) and `SPIRAM_MALLOC_ALWAYSINTERNAL=16384`. rc8's
    `config.buffer.size=8192` in `display/main/mqtt_mon.c` is allocated by
    upstream `esp_mqtt_set_config()` via plain `malloc()` (upstream
    `mqtt_client.c:435`) and held for the life of the client, exceeding
    the post-health-check free block and leaving no contiguous internal
    block for Wi-Fi TX allocations. Fix: `buffer.size` 8192 → 1024
    (upstream default, `MQTT_BUFFER_SIZE_BYTE`), `buffer.out_size`
    1024 → 512. Upstream `mqtt_message_receive()` handles PUBLISH
    messages larger than the buffer by reading the header only, so 1024
    is safe; outbound publish is <80 bytes. The display's own 6144-byte
    `s_payload` accumulation is unaffected.
  - Wi-Fi power-save: rc8 set `WIFI_PS_MIN_MODEM` after `esp_wifi_start()`,
    but `wifi:m f null` clusters at 44–48 s and 87–91 s persisted —
    null-data allocation failures in the power-save state machine
    (upstream IDFGH-14817 / IDFGH-11615) when `largest_free_internal`
    fell below ~112. Fix: set `WIFI_PS_NONE` after `esp_wifi_start()`
    (the pre-start setting is reset by the driver). The display is
    mains-powered, so PS saving is irrelevant; NONE removes the
    null-data allocation path and the TX-queue buffering that caused
    ENOSPC / ping/HTTP starvation. Keep `esp_wifi_set_max_tx_power(80)`
    (20 dBm).
  - MQTT 49 s cycle: keepalive ping at 15 s (half of 30 s) aborts after
    30 s without PINGRESP when the Wi-Fi TX queue is saturated by the
    above heap fragmentation. With the buffer fix and PS_NONE, the
    30 s network/reconnect timeouts, keepalive 30 s, retransmit 5000 ms,
    30 s disconnect backoff + `s_auto_reconnect_pending` (no destroy on
    the 500 ms cadence) and the `largest_free_internal() >= 6144` defer
    are confirmed intact. ENOSPC is a symptom of TX-queue saturation,
    not a syslog leak: syslog queue (32×256 B) and work buffers are
    PSRAM, 500 ms pacing and keep-socket on ENOSPC already applied.
  - HTTP: handlers are lock-free (entry/exit logged in rc8); HTTP hang is
    downstream of Wi-Fi TX-queue starvation, not a handler lock. No
    handler change; `max_open_sockets=10`, `CONFIG_LWIP_MAX_SOCKETS=20`,
    `tcpip` stack 4096 confirmed intact.
- Confirmed intact: rc7 health-check internal-DRAM 4 KiB stack,
  rc6 BSSID-lock persist / `s_connecting` guard / `settings_clear_wifi_lock()`,
  MQTT defer + priority 4, `CONFIG_LWIP_MAX_SOCKETS=20`,
  `CONFIG_LWIP_TCPIP_TASK_STACK_SIZE=4096`, watchdog heartbeat
  (pri 11, 1 s feed, 15 s IWDT, 2 KiB internal), `ota_finalize` 16 KiB
  internal, `device_ping` 16 KiB PSRAM, LVGL adapter 16 KiB PSRAM.
- Version bumped to `1.3.1-rc9` in both projects (RC increment only):
  `DISPLAY_VERSION` in `display/main/ui_common.h`, `ESPGROWATT_VERSION`
  in `main/config.h`, six `main/web_ui.c` header strings,
  `display/ui/lcd_monitor_mockup.html`, `README.md`, `display/README.md`,
  `display/ui/README.md`, `docs/*.md`, `docs/README.md`. No commit, no
  deployment (build only, per PM). Next step: flash via `ttyACM0` to
  `.230` only after user approval, then verify 5-min ping stability,
  `GET /version` + `GET /syslog_status`, MQTT `metrics received`, no
  ENOSPC storm, no panic, `free_internal` stable.

## 1.3.1-rc8 (build only — pending `.230` verification; no commit, no deployment) — 2026-12-28

- RC increment only (no major/minor/patch bump until verified on `.230`).
  Display only fix for the long-uptime degradation on rc7.
- Watchdog/memory audit: no watchdog defect. `watchdog_init()` (15 s,
  idle cores 0/1, `trigger_panic=true`, heartbeat priority 11, stack
  2048 internal, only heartbeat feeds `esp_task_wdt_reset()` every 1 s)
  showed no panic/IWDT in the long capture. Memory is fragmentation,
  not exhaustion: internal stacks health_check 4 KiB, `ota_finalize`
  16 KiB, watchdog 2 KiB, `tcpip` 4 KiB, MQTT worker 6,144 B
  (`largest_free_internal() >= 6144` guard), `device_ping` ping 4 KiB;
  PSRAM LVGL adapter 16 KiB, `net_task` 16 KiB, `device_ping` 16 KiB,
  `syslog` 6,144 B, `httpd` 32,768 B; `CONFIG_LWIP_MAX_SOCKETS=20`,
  `CONFIG_LWIP_TCPIP_TASK_STACK_SIZE=4096`.
- Root causes and fixes:
  - Wi-Fi: `esp_wifi_set_ps(WIFI_PS_NONE)` pre-start (rc7) still triggers
    `wifi:m f null` (null-data allocation failure, upstream IDFGH-14817 /
    IDFGH-11615) under internal-heap fragmentation / TX-queue pressure.
    Fix: set `WIFI_PS_MIN_MODEM` after `esp_wifi_start()`, log effective
    mode, heap diagnostics on `STA disconnected`.
  - MQTT: `ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT (32774)` every ~25 s was
    15 s network timeout + 10 s reconnect, killed by poll() restarting
    the client after a 5 s backoff. Fix: network timeout 15 s -> 30 s,
    reconnect timeout 10 s -> 30 s, keepalive 120 s -> 30 s (ping every
    15 s), retransmit 1000 -> 5000 ms, disconnect backoff 5 s -> 30 s +
    `s_auto_reconnect_pending` (poll waits for auto-reconnect).
  - Syslog: ENOSPC (sendto errno 12, TX queue full) recurring every
    ~30 s was aggravated by immediate queue draining and socket
    close/recreate on ENOSPC. Fix: pace successful sends to one per
    500 ms, keep the socket on ENOSPC, 30 s backoff, heap diagnostics
    on ENOSPC (serial only).
  - Watchdog heartbeat: remove syslog call from the diagnostic path
    (sole watchdog feeder); add serial-only 30 s heap diagnostic.
- Confirmed intact: rc7 health-check internal-DRAM 4 KiB stack, rc6
  BSSID-lock persist / `s_connecting` guard / `settings_clear_wifi_lock()`,
  MQTT defer + priority 4, `CONFIG_LWIP_MAX_SOCKETS=20`,
  `CONFIG_LWIP_TCPIP_TASK_STACK_SIZE=4096`.
- Version bumped to `1.3.1-rc8` in both projects (RC increment only):
  `DISPLAY_VERSION` in `display/main/ui_common.h`, `ESPGROWATT_VERSION`
  in `main/config.h`, six `main/web_ui.c` header strings,
  `display/ui/lcd_monitor_mockup.html`, `README.md`, `display/README.md`,
  `display/ui/README.md`, `docs/*.md`, `docs/README.md`. No commit, no
  deployment (build only, per PM). Next step: flash via `ttyACM0` to
  `.230` only after user approval, then verify 5-min ping stability,
  `GET /version` + `GET /syslog_status`, MQTT `metrics received`, no
  ENOSPC storm, no panic.

## 1.3.1-rc7 (build only — pending `.230` verification; no commit, no deployment) — 2026-12-28

- RC increment only (no major/minor/patch bump until verified on `.230`).
  Display only fix for the deterministic panic loop on rc6.
- Root cause: rc6 moved `health_check` to a PSRAM stack (`xTaskCreateWithCaps`,
  `display/main/boot_diag.c`). At 15 s the task calls
  `boot_diag_mark_valid(true, ...)` → `esp_ota_mark_app_valid_cancel_rollback()`
  (and, on failure, `esp_ota_mark_app_invalid_rollback_and_reboot()`), which
  rewrite the OTA data partition via `esp_partition_erase_range` /
  `esp_partition_write` → `esp_mmu_map()` → `esp_cache_freeze_caches_disable_interrupts()`.
  That function asserts `s_task_stack_is_sane_when_cache_frozen()` — the
  current task's SP must be in internal DRAM (`esp_ptr_in_dram(sp)`,
  `esp_cache_utils.c:96`). The panic capture showed exactly this:
  `assert failed: esp_cache_freeze_caches_disable_interrupts
  esp_cache_utils.c:96 (s_task_stack_is_sane_when_cache_frozen())`,
  `core= 0 addr=0x40383560 exception= 4`, `sp=0x3c18e900` — a PSRAM stack
  (0x3c...), not a DRAM stack. 5 consecutive identical panics at ~16.5 s,
  `boot_count` 601→626, `health_ok: false`, no `Deferred mark valid` log.
  Same rule as `ota_finalize.c` (16 KiB internal-DRAM stack) and
  `ota_http.c` (PSRAM httpd delegates `esp_ota_begin`/`esp_ota_end` /
  `esp_ota_set_boot_partition` to the finalizer task).
- Fix: revert health_check to `xTaskCreate` (internal-DRAM 4 KiB stack,
  priority 8) — the rc5 configuration. The rc6 MQTT defer
  (`largest_free_internal() >= 6144`) still protects MQTT start, so the
  15 s internal allocation no longer starves the MQTT worker.
- Confirmed intact: rc6 BSSID-lock persist / `s_connecting` guard /
  `settings_clear_wifi_lock()`, MQTT defer + priority 4 + 15 s network
  timeout, syslog ENOSPC 12||28 / socket close / 30 s backoff,
  `CONFIG_LWIP_MAX_SOCKETS=20`, `CONFIG_LWIP_TCPIP_TASK_STACK_SIZE=4096`.
- Version bumped to `1.3.1-rc7` in both projects (RC increment only):
  `DISPLAY_VERSION` in `display/main/ui_common.h`, `ESPGROWATT_VERSION`
  in `main/config.h`, six `main/web_ui.c` header strings,
  `display/ui/lcd_monitor_mockup.html`, `README.md`, `display/README.md`,
  `display/ui/README.md`, `docs/*.md`, `docs/README.md`. No commit, no
  deployment (build only, per PM). Next step: flash via `ttyACM0` to `.230`
  only after user approval, then verify no panic at 16.5 s, `Deferred mark
  valid`, `GET /version` + `GET /syslog_status`, ping stability ~5 min.

## 1.3.1-rc6 (build only — pending `.230` verification; no commit, no deployment) — 2026-12-28

- RC increment only (no major/minor/patch bump until verified on `.230`).
  Display only fix for the intermittent ping/HTTP/MQTT failure on rc5.
- Root causes and fixes:
  - `wifi_app.c` / `settings.c`: rc5 BSSID lock was never persisted — `log_connected_ap_info()`
    updated only RAM + the settings struct without `settings_save()`, so every
    boot restored `locked=0` (both rc5 boots: `STA direct connect attempt 1 ...
    locked=0`, lock only re-created after `GOT_IP`). Fix: `settings_save()`
    after lock update; `settings_clear_wifi_lock()` bypasses the preserve-stored
    fallback and commits `wifi_bssid=""` / `wifi_channel=0`. Added `s_connecting`
    guard to prevent duplicate `do_connect()` calls (STA_START + direct connect,
    delayed timer while associating) causing `ESP_ERR_WIFI_STATE` set_config
    failures; cleared on `STA_CONNECTED` / `STA_DISCONNECTED` / `GOT_IP`.
  - `mqtt_mon.c`: upstream MQTT worker needs a contiguous 6144-byte internal
    block. rc5 logs showed `largest_free_internal=2816` (1024/704/576/272) while
    `free_internal` was ~3,200, so `esp_mqtt_client_start()` failed ESP_FAIL and
    backed off 5/10 s, succeeding only after a transient allocation freed
    (health_check deletion). Fix: defer `mqtt_mon_poll()` until
    `largest_free_internal() >= 6144` (log once, retry next 500 ms poll),
    move `health_check` task to PSRAM, set worker priority 4 and network
    timeout 15 s (default 10 s).
  - `syslog_client.c`: ENOSPC detection compared `saved_errno` to the lwip
    `ENOSPC` macro (28) while `sendto()` reports errno 12 — so `enospc=0` on
    every failure and the 30 s fast path never fired. Fix: check 12 and 28,
    close the socket on ENOSPC to get a fresh lwip TX queue.
  - `sdkconfig.defaults`: raise `CONFIG_LWIP_MAX_SOCKETS` 16→20 and TCP/IP
    task stack 3072→4096 for socket headroom under concurrent MQTT + httpd +
    syslog + device_ping + SNTP.
  - `ota_http.c`: no handler change (handlers already lock-free / cache-only;
    httpd priority 8 / max_open_sockets 10 / 120 s timeouts retained).
- Version bumped to `1.3.1-rc6` in both projects (RC increment only):
  `DISPLAY_VERSION` in `display/main/ui_common.h`, `ESPGROWATT_VERSION`
  in `main/config.h`, six `main/web_ui.c` header strings,
  `display/ui/lcd_monitor_mockup.html`, `README.md`, `display/README.md`,
  `display/ui/README.md`, `docs/*.md`, `docs/README.md`. No commit, no
  deployment (build only, per PM). Next step: flash via `ttyACM0` to `.230`
  only after user approval, then verify ping stability over ~5 min,
  `GET /version` + `GET /syslog_status`, MQTT `metrics received`, no ENOSPC storm.

## 1.3.1-rc5 (build only — pending `.230` verification; no commit, no deployment) — 2026-12-28

- RC increment only (no major/minor/patch bump until verified on `.230`).
  Display only fix for the Wi-Fi/HTTP instability on rc4.
- Root causes and fixes:
  - `wifi_app.c`: `reason=4` is `DISASSOC_DUE_TO_INACTIVITY` (marginal
    RSSI -69..-78 dBm), not auth failure. Two APs share SSID
    `NukeSolutions` on ch5 `98:03:8e:49:3b:66` (rssi ~-78) and ch10
    `9a:25:4a:ec:e0:90` (rssi ~-69); fast-scan picks the strongest at
    association then drops and roams, flapping the MAC/ARP and
    starving HTTP (`GET /version`/`GET /syslog_status` timeout 28
    alternating with refused 7, ping loss up to 100%, ARP
    `REACHABLE / DELAY / INCOMPLETE`). Fix: lock the last good BSSID
    (best RSSI seen on `GOT_IP`, persisted in NVS `wifi_bssid` /
    `wifi_channel`), restore it on boot, use `WIFI_ALL_CHANNEL_SCAN`
    + `failure_retry_cnt=3` + sort by signal + `threshold.rssi=-85`
    (password present) on every connect, and set
    `esp_wifi_set_max_tx_power(80)` (20 dBm) after `esp_wifi_start()`.
    Lock is cleared after 3× `NO_AP_FOUND` / RSSI threshold (201/212)
    or on `AUTH_FAIL` / `HANDSHAKE_TIMEOUT` (202/204), and on explicit
    `wifi_app_connect()`. Reason 4 keeps the lock. The rc4
    first-disconnect exemption / 2 s throttle / delayed-retry timer
    is preserved.
  - `ota_http.c`: `ota_http_start_if_needed()` (called from `GOT_IP`)
    restarts the HTTP server only if no listener is running and no OTA
    upload is in flight, recovering a lost listener without a reboot.
  - `settings.c` / `ui_setup.c`: `settings_save()` preserves the stored
    BSSID/channel when the snapshot is empty for the same SSID, and
    `join_wifi()` clears the lock only on a different SSID.
  - Verified in code (no hardware yet): `wifi_app.c` lock / reason
    handling / `build_sta_config` audited, `ota_http.c` upload guard
    audited, `settings.c` / `ui_setup.c` BSSID preservation audited,
    `syslog_client.c` ENOSPC backoff (30 s) confirmed intact,
    `mqtt_mon.c` backoff (5/10/30 s, 3 s Wi-Fi-stable defer) confirmed
    intact. Serial evidence from rc4 shows `refresh_home` running,
    no panic/IWDT, `httpd` started — HTTP hang is downstream of
    Wi-Fi flapping, not a handler block.
- Version bumped to `1.3.1-rc5` in both projects (RC increment only):
  `DISPLAY_VERSION` in `display/main/ui_common.h`, `ESPGROWATT_VERSION`
  in `main/config.h`, six `main/web_ui.c` header strings,
  `display/ui/lcd_monitor_mockup.html`, `README.md`, `display/README.md`,
  `display/ui/README.md`, `docs/*.md`, `docs/README.md`. No commit, no
  deployment (build only, per PM). Next step: flash via `ttyACM0` to
  `.230` only after user approval, then verify `STA connected` /
  `STA IP` / `GET /version` + `GET /syslog_status` + ping stability
  over ~5 min, MQTT/UI, no ENOSPC storm.

## 1.3.1-rc4 (build only — pending `.230` verification; no commit, no deployment) — 2026-12-28

- RC increment only (no major/minor/patch bump until verified on `.230`).
  Display only fix for the Wi-Fi reconnect deadlock on rc3, plus SSID /
  password saving hardening.
- Root causes and fixes:
  - `wifi_app.c`: `STA_START`'s `try_reconnect()` set `s_last_reconnect_ms`,
    so a `STA_DISCONNECTED` within 2 s (auth/assoc failure, reason 4,
    rssi -74, `NukeSolutions`) was throttled and never retried — no further
    `STA_START` / `STA_DISCONNECTED` events, `wifi_connected=0`, MQTT /
    syslog gated, ping 3/3 failed, HTTP refused. Fix: first disconnect
    since the last successful connection (`STA_CONNECTED` / `GOT_IP`) is
    exempt from the 2 s throttle; throttled disconnects arm a 2 s
    delayed-retry `esp_timer` instead of deadlocking. `wifi_app_start()`
    now calls `esp_wifi_connect()` directly after `esp_wifi_start()` (not
    only on `STA_START`), and reconnect logs include reason/RSSI/SSID/BSSID
    and throttle state. STA-only behaviour preserved (no AP fallback).
  - `settings.c` / `ui_setup.c`: `settings_save()` unconditionally wrote
    `wifi_ssid` / `wifi_pass`; `join_wifi()` overwrote the stored password
    with an empty UI value on reselect. Fix: `settings_save()` preserves
    a stored SSID/password when the snapshot is empty and logs the commit
    result; `join_wifi()` preserves the stored password for the same SSID
    when the UI did not supply one, with explicit NUL termination
    (`strncpy(..., sizeof(...) - 1)` + `dst[sizeof(dst) - 1] = '\0'`).
    The Wi-Fi setup page now restores both the stored SSID and password.
  - `ota_http.c` / `boot_diag.c`: rc3 httpd fix verified intact
    (`max_open_sockets=10`, `CONFIG_LWIP_MAX_SOCKETS=16`, retry +
    `register_all_handlers()`, cache-only panic) — no regression.
- Verified in code (no hardware yet): `wifi_app.c` throttle / delayed
  timer audited, `settings.c` / `ui_setup.c` save paths audited,
  `ota_http.c` / `boot_diag.c` cache / retry paths confirmed unchanged.
- Version bumped to `1.3.1-rc4` in both projects (RC increment only):
  `DISPLAY_VERSION` in `display/main/ui_common.h`, `ESPGROWATT_VERSION` in
  `main/config.h`, six `main/web_ui.c` header strings,
  `display/ui/lcd_monitor_mockup.html`, `README.md`, `display/README.md`,
  `display/ui/README.md`, `docs/*.md`, `docs/README.md`. No commit, no
  deployment (build only, per PM). Next step: flash via `ttyACM0` to `.230`
  only after user approval, then verify `STA connected` / `STA IP`,
  `GET /version`, and ping stability.

## 1.3.1-rc3 (in progress — build only, pending `.230` verification; no commit, no deployment) — 2026-12-28

- RC increment only (no major/minor/patch bump until verified on `.230`).
  Display only fix for HTTP not listening after rc2 on `.230` (verification
  FAILED: OTA upload completed ~45 s / 1,687,248 bytes, server returned
  `200 OK, Content-Length: 13` then hung 0 bytes / 60 s timeout; after
  reboot ping stable 3/3, 5/5, 3/3 (0% loss) but `GET /version` /
  `GET /syslog_status` repeatedly `Connection refused` — curl exit 7,
  4–23 ms; UI/MQTT alive, ENOSPC storm in the pre-check).
- Root causes and fixes:
  - `ota_http.c` / `sdkconfig.defaults`: rc2 raised `max_open_sockets`
    7 → 10 without raising `CONFIG_LWIP_MAX_SOCKETS` (default 10).
    `httpd_start()` rejects `max_open_sockets + 3 > CONFIG_LWIP_MAX_SOCKETS`
    with `ESP_ERR_INVALID_ARG`, so every attempt failed and no listener
    was ever started. Fixed: `CONFIG_LWIP_MAX_SOCKETS=16` (10 + 3 = 13 ≤ 16).
  - `ota_http.c`: a single `httpd_register_uri_handler` failure returned
    without stopping the server and left `s_server` non-NULL, so a retry
    was a no-op. Fixed: `register_all_handlers()` registers all four
    handlers or fails the whole start; on failure `httpd_stop()` and clear
    `s_server`, and retry the whole start up to 3 times (1 s delay). The
    partial-start guard now stops/clears any stale server before starting.
    `httpd_start` logging includes `largest_free_internal`.
  - `wifi_app.c`: the first `STA_START` / disconnect within 2 s of boot
    was throttled because `s_last_reconnect_ms` was initialised to 0.
    Fixed: `UINT64_MAX` sentinel exempts the first attempt from the 2 s
    throttle; subsequent reconnects remain throttled.
  - `ota_http.c`: `httpd_resp_send()` literal lengths now use `strlen()`
    (fixing truncated `"OTA OK, rebooting"`, 13 → 17, and other replies),
    and the success path delays 100 ms before `esp_restart()` to flush
    the response.
- Verified in code (no hardware yet): `httpd_start` / URI registration
  handling audited in `ota_http.c`, Wi-Fi throttle audited in `wifi_app.c`,
  `syslog_client` / `boot_diag` / `device_ping` / `ota_finalize` handlers
  audited for blocking (no NVS I/O or blocking mutex on the HTTP path
  after rc2; priority 8 httpd preempts `net_task` 5, LVGL adapter 6,
  `ota_finalize` 6, `device_ping` 6, below `watchdog_heartbeat` 11).
- Version bumped to `1.3.1-rc3` in both projects (RC increment only):
  `DISPLAY_VERSION` in `display/main/ui_common.h`, `ESPGROWATT_VERSION` in
  `main/config.h`, six `main/web_ui.c` header strings,
  `display/ui/lcd_monitor_mockup.html`, `README.md`, `display/README.md`,
  `display/ui/README.md`, `docs/*.md`, `docs/README.md`. No commit, no
  deployment (build only, per PM). Next step: deploy via OTA to `.230`
  only after user approval, then verify `GET /version`,
  `GET /syslog_status`, and ping stability.

## 1.3.1-rc2 (verification FAILED on `.230` — superseded by 1.3.1-rc3) — 2026-12-28

- RC increment only (no major/minor/patch bump until verified on `.230`).
  Display only fix for the remaining httpd handler hang on rc1
  (build `bc9941713e7a46f1547a97bd044ad208afb3acf4844782f7453d61a7c50ddfa8`,
  269-line serial diagnostic: 223 UI refreshes, 17 MQTT metrics, ping 3/3
  2.87/12.92/31.55 ms, but `GET /version` TCP accepted / 0 bytes in 12 s,
  `syslog_status` timeout, `sendto 10.0.0.2:5514 failed: errno 12` ENOSPC
  at `backoff_idx=2` / 30 s, no panic/IWDT/Guru, no `STA disconnected`).
- Root causes and fixes:
  - `syslog_client.c`: `syslog_client_log_v()` took `s_work_mutex` with
    `portMAX_DELAY` — a low-priority task (syslog_task 2, net_task 5)
    holding it while formatting starved httpd (8) indefinitely. Fixed
    with a bounded 100 ms timeout; on timeout the message is dropped
    (`dropped_no_work_buffers`) instead of blocking the caller.
  - `syslog_client_get_stats_ex()` / `syslog_client_get_stats()` took
    `s_queue_mux` in the handler path. Fixed with a lock-free snapshot:
    brief `s_stats_mux` copy + volatile `s_queue_count` read (no
    `s_queue_mux` lock). `syslog_client_get_config()` is a brief
    non-blocking `s_cfg_mux` copy. `esp_read_mac()` cached once in
    `syslog_proc_id()`; no `gethostbyname` / DNS on the hot path.
  - `boot_diag.c`: `boot_diag_get_last_panic()` had a lazy NVS fallback
    if the cache was not loaded. Fixed: handler serves only the boot
    cache (zeroed record if never loaded); `boot_diag_init()` is the
    only NVS load. `boot_diag_get_info()` is volatile-only.
  - `syslog_task`: ENOSPC (errno 12) now jumps straight to the 30 s
    backoff and drops the entry (was 5 s → 10 s → 30 s); `SO_SNDTIMEO`
    stays 100 ms; the worker releases `s_queue_mux` before `sendto()`.
  - `ota_http.c`: `max_open_sockets` 7 → 10, stack 32768 (PSRAM),
    priority 8, `recv_wait_timeout` / `send_wait_timeout` stay 120 s.
    `version_handler` / `syslog_status_handler` are lock-free, no NVS
    I/O, no blocking mutex, no LVGL access (`ui_set_ota_*` are flag-only).
  - `wifi_app.c`: verified `esp_wifi_connect()` from the event handler
    is async/non-blocking; 2 s `try_reconnect()` throttle kept, STA-only,
    no AP fallback, disconnect only reconnects if not already connected.
  - `main.c`: priority audit confirmed httpd 8 preempts `net_task` 5,
    LVGL adapter 6, `ota_finalize` 6, `device_ping` 6; `watchdog_heartbeat`
    11, one-shot `health_check` 8 (15 s mark only).
- Version bumped to `1.3.1-rc2` in both projects (RC increment only):
  `DISPLAY_VERSION` in `display/main/ui_common.h`, `ESPGROWATT_VERSION` in
  `main/config.h`, six `main/web_ui.c` header strings,
  `display/ui/lcd_monitor_mockup.html`, `README.md`, `display/README.md`,
  `display/ui/README.md`, `docs/*.md`, `docs/README.md`. No commit, no
  deployment (build only, per PM). Next step: deploy via OTA to `.230`
  only after user approval, then verify `GET /version`,
  `GET /syslog_status`, and ping stability.

## 1.3.1-rc1 (in progress — pending `.230` verification; no commit, no deployment) — 2026-12-28

- Display only fix for intermittent HTTP / Wi-Fi / syslog failures on `.230`
  (ping worked, `GET /version` / `GET /syslog_status` timed out, occasionally
  200 then offline for minutes). RC increment only: no major/minor/patch
  bump until verified on `.230`.
- Root causes and fixes:
  - `boot_diag.c`: cache last-panic snapshot once at boot (no NVS open per
    HTTP request); treat `count==0` records as stale/invalid and clear them
    on boot; `boot_diag_panic_ram_persist()` erases legacy
    `last_panic_task`/`uptime`/`heap`/`largest`/ota/wifi/mqtt/paused fields
    on a real panic. This fixes the stale `health_check` / `pc=1077425500`
    (0x4038355c) / `count=0` / `uptime=0` record masquerading as a panic.
    Health marking remains time-based (15 s) — `health_ok:true` does not
    prove HTTP is running.
  - `ota_http.c`: retry `httpd_start()` up to 3 times with a 1 s delay.
  - `wifi_app.c`: throttle STA reconnects to one attempt per 2 s
    (STA-only, no AP fallback, no SNTP change); log throttled/reconnect
    attempts.
  - `syslog_client.c`: format under a work mutex (interrupts enabled);
    queue lock only for insertion. `syslog_task` keeps 5 s → 10 s → 30 s
    backoff on send/resolve failure and gates on `wifi_app_connected()` /
    `mqtt_mon_is_paused()`.
  - `settings.c`: `settings_take_lock()` waits at most 2 s.
  - Verified priorities: httpd 8 (above `net_task` 5, LVGL adapter 6,
    below `watchdog_heartbeat` 11), `ota_finalize` 6, `device_ping` 6,
    `syslog_task` 2, `health_check` 8 (single 15 s mark, no lock).
- Version bumped to `1.3.1-rc1` in both projects (RC increment only):
  `DISPLAY_VERSION` in `display/main/ui_common.h`, `ESPGROWATT_VERSION` in
  `main/config.h`, six `main/web_ui.c` header strings, `display/ui/lcd_monitor_mockup.html`,
  `README.md`, `display/README.md`, `display/ui/README.md`, `docs/*.md`,
  `docs/README.md`. No commit, no deployment (build only, per PM). Next
  step: deploy via OTA to `.230` only after user approval, then verify
  `GET /version`, `GET /syslog_status`, and ping stability.

## 1.3.0 — 2026-12-28

- Final release (no `-rcN` suffix): `1.3.0-rc10` verified stable on
  `.231` (OTA partition swap `ota_1` → `ota_0`, `boot_count` 2485 → 2486,
  `rollback_count` unchanged at 3, `health_ok:true`, `last_panic_count:0`,
  `poll_successes` advancing 5191 → 5200, `modbus_online:true`,
  MQTT `connected:true`, JK-BMS connected) and promoted to final
  `1.3.0`. Version bumped from `1.3.0-rc10` to `1.3.0` in both projects
  (`ESPGROWATT_VERSION` in `main/config.h`, `DISPLAY_VERSION` in
  `display/main/ui_common.h`); all version strings in `main/web_ui.c`
  (six header versions), `display/ui/lcd_monitor_mockup.html`, `README.md`,
  `display/README.md`, `display/ui/README.md`, `docs/*.md`, and `docs/README.md`
  updated to `1.3.0`. No commit, no deployment yet in this change —
  final builds are then deployed to `.232` and the display via OTA.
- The `1.3.0-rc10` display OTA slowness fix (see below) is included.

## 1.3.0-rc10 (verified on `.231` — promoted to final `1.3.0`; final `1.3.0` pending deployment) — 2026-12-28

- Display OTA slowness investigation and fix (RC increment only; no
  major/minor/patch bump). The `1.3.0-rc9` display OTA took ~4 m 17 s
  to upload 1,683,568 bytes (~6.5 kB/s); the first attempt aborted at
  379,983 bytes in ~127 s at ~1.75 kB/s (`OTA receive ended early`)
  with ping RTT 1,081–1,400 ms and 33% loss to 192.168.8.230, and
  1,440-byte chunks every ~200–300 ms in the USB serial log. Root cause:
  weak Wi-Fi link starving `httpd_req_recv()` — 4 KiB buffer and
  httpd task priority 3 (below `net_task` at 5), while the 400 ms
  LVGL tick kept refreshing home/device screens under the OTA popup.
  `PS_NONE`, MQTT/syslog pause, and `device_ping` gating were already
  correct, so no competing Wi-Fi traffic was found during
  `ota_handler()`. Changes (display only):
  - `display/main/wifi_app.c`: log STA RSSI via
    `esp_wifi_sta_get_ap_info()` on `IP_EVENT_STA_GOT_IP` (the
    `WIFI_EVENT_STA_CONNECTED` event carries no RSSI) and
    `wifi_event_sta_disconnected_t.rssi` on disconnect, with SSID/BSSID/
    channel; expose `wifi_app_rssi()`. `display/main/ota_http.c`:
    raise `config.task_priority` from 3 to 8, enlarge the receive
    buffer from 4096 to 8192 bytes, keep `recv`/`send` timeouts at 120
    s; log `elapsed_ms`/`bps` after each `esp_ota_write()`, total
    `duration`/`avg_bps` at `OTA end OK`, and `wifi_connected`/`rssi`/
    `ip` at OTA start. `display/main/ui.c` / `ui_flow.c`: the 400 ms
    `on_tick` skips clock/home/device refreshes while the OTA popup is
    active (popup-only refresh) and the 40 ms `on_flow` timer is paused
    via a new `ui_ota_updating()` getter. `display/main/main.c`: fix
    the watchdog comment to httpd priority 8.
  - Version bumped to `1.3.0-rc10` in both projects (RC increment
    only; do not bump minor/patch). Inverter `main/web_ui.c` header
    strings bumped to `1.3.0-rc10`; docs (`README.md`, `docs/*.md`,
    `display/README.md`, `display/ui/README.md`, mockup) updated.
  - No commit, no deployment (builds only, per PM). The `1.3.0-rc9`
    display OTA itself verified successfully: partition swapped
    `ota_0` → `ota_1`, `boot_count` 575 → 576, `health_ok:true`,
    `last_panic_count:0`.

## 1.3.0-rc9 (in progress — pending `.231` verification; final `1.3.0` pending verification/deployment) — 2026-12-28

- Fix the remaining `1.3.0-rc8` reboot loop (health-check task abort, not
  polling/MQTT/IWDT). On `.231` (USB-only, no inverter), every ~61–62 s the
  `health_check_task()` in `main/boot_diag.c` called
  `boot_diag_mark_valid(false)`, failed to roll back (`esp_ota_mark_app_invalid_rollback_and_reboot()`
  returned `ESP_ERR_OTA_ROLLBACK_INVALID_STATE` / "Rollback is not possible"
  on `ota_0`), then returned from the task — FreeRTOS aborted it
  (`IllegalInstruction` pc `0x40383e8c`, panic capture `generation` advancing).
  The task never marks valid on a USB-only device because `poll_successes`
  never increases, so graceful poll timeouts (`Response timeout (raw=0 bytes)`,
  `failure_count` increasing, `modbus_online:false`) were treated as health
  failures. Fix in `main/boot_diag.c`:
  - `health_check_task()` never returns: it calls `vTaskDelete(NULL)` after
    `boot_diag_mark_valid()` (exactly once, guarded by `s_mark_valid_done`).
  - Graceful no-inverter health: mark valid when `poll_failures > 0` and
    `failure_count > 0` and MQTT is connected (or MQTT not enabled) and the
    RAM panic generation has not increased since health-check start
    (`boot_diag_panic_ram_get()` baseline). Do not mark valid if a panic was
    captured since boot — mark invalid instead.
  - `boot_diag_mark_valid(false)`: if rollback fails, log a warning, persist
    health, and leave the device running; only a successful rollback reboots.
    No reboot/abort on `ESP_ERR_OTA_ROLLBACK_INVALID_STATE` or any error.
- Display: `display/main/boot_diag.c` `health_check_task()` applies the same
  `vTaskDelete(NULL)` fix after `boot_diag_mark_valid(true)` (15 s time-based
  marking); `boot_diag_mark_valid(false)` uses the same rollback-failure
  handling as the inverter.
- Version bumped to `1.3.0-rc9` in both projects (RC increment only; do
  not bump minor/patch while fixing panics). Docs (`README.md`,
  `docs/*.md`, `display/README.md`, `display/ui/README.md`, mockup) updated.
  No commit, no deployment (builds only, per PM).

## 1.3.0-rc8 (in progress — pending `.231` verification; final `1.3.0` pending verification/deployment) — 2026-12-28

- Fix the `1.3.0-rc6` panic loop (28 `IllegalInstruction` panics in ~90 s,
  0 IWDT) on `.231` (USB-only, no inverter, no HTTP stabilisation). Root
  cause: `mqtt_client_service()` in `main/mqtt_client_app.c` acquired
  `mqtt_state_lock()` at line 1465 and never released it before the diag
  `ESP_LOGW` at 1491, the nested `mqtt_state_lock()` at 1499 inside the
  outer lock, and `mqtt_client_mark_start_pending()` at 1519 (which itself
  acquires `mqtt_state_lock()`). The nested `portENTER_CRITICAL` + `ESP_LOG`
  inside the held lock aborted in `lock_acquire_generic` via
  `esp_log_va`/`_vfprintf_r`. Fixed by unlocking before any log/syslog and
  before `mark_start_pending()`; diag/paused logs now snapshot state under
  a fresh lock and log after unlock. The `1.3.0-rc7` fix (missing
  `mqtt_state_unlock()` in `mqtt_client_service()`) is subsumed here.
- Full panic-flow review (not just the first panic):
  - `mqtt_client_init()`: topic/password warning logs moved after
    `mqtt_unlock()` (snapshot topics/password first); `mqtt_client_start()`:
    re-check log, init-failure and start-failure logs moved after
    `mqtt_unlock()` / after `mqtt_client_release()`; `mqtt_init_mutex()`
    failure log replaced with lock-free `ESP_EARLY_LOGE` inside
    `portENTER_CRITICAL`.
  - `mqtt_client_mark_start_pending()` / `mqtt_client_notify_wifi_ready()` /
    `mqtt_client_wifi_ready()`: already unlock before logging (verified).
  - `poll_once()` / `growatt_modbus.c`: no `ESP_LOG` / `portENTER_CRITICAL` /
    app-state lock held during UART I/O; bounded `modbus_flush_input_bounded()`
    (100 ms, 64-byte cap). `polling_task` delays the first `poll_once()` by
    2000 ms and feeds the TWDT.
  - `syslog_client.c` / `boot_diag.c` / `panic_capture.c` /
    `__wrap_esp_panic_handler()`: ISR-safe, RAM-only capture; no locks/heap/NVS/
    scheduler inside critical sections; `boot_diag_panic_ram_capture()` is
    ISR-safe, NVS persistence deferred to normal boot context.
  - `jk_bms_ble.c` critical sections (389, 463, 941): no logs inside.
    `ota_finalize.c` / `ota_http.c` / `ota_handler`: pause/resume of polling,
    MQTT, JK-BMS and syslog on every failure path; success path does not
    resume before `esp_restart()`.
  - Display audit: `syslog_client.c`, `model.c`, `settings.c`, `ota_http.c`,
    `boot_diag.c`, `panic_capture.c` — no log inside `portENTER_CRITICAL` /
    lock holds; `GET /version` unreachable on `.230` is an ARP-incomplete /
    network issue, not a panic loop (documented as such).
  - Remaining `portMAX_DELAY` semaphore takes are mutexes (`mqtt_lock`,
    `mqtt_state_lock`, `app_state_take_lock`, `write_lock`, `model_lock`,
    `settings_take_lock`, `error_log`, `wifi_scan`) whose holders are
    short-lived and never hold the lock while logging or blocking UART I/O;
    `ota_finalize` request semaphore is also short-lived. Bounded
    `uart_flush_input()` was replaced, not the mutexes.
- Version bumped to `1.3.0-rc8` in both projects (RC increment only; do
  not bump minor/patch while fixing panics). `1.3.0-rc7` is subsumed.
- Verified: both projects build (`ESPGrowatt.bin` 0x184940, 49% free,
  SHA256 `433cb757e0812d0d5bb2ad61c5b53615a7134519193d42b32825a2faa410fcd6`;
  `ESPGrowattDisplay.bin` 0x19af90, 46% free, SHA256
  `6e7933f13ea4ea624174143da79cf1092e570e71513af713c36f73704185f236`);
  `CONFIG_ESP_INT_WDT_TIMEOUT_MS=3000` in both `build/config/sdkconfig.h`.
  No commit, no deployment (`.231` only, USB-only; `.232` and display
  OTA not attempted on the unstable `rc6` build).

## 1.3.0-rc6 (in progress — pending `.231` verification; final `1.3.0` pending verification/deployment) — 2026-12-28

- Fix IWDT panic loop: `CONFIG_ESP_INT_WDT_TIMEOUT_MS` was 800 ms
  (SPIRAM default) — shorter than a legit Modbus poll (900 ms gap +
  1000 ms response timeout). 34 `Interrupt wdt timeout on CPU0`
  panics in ~70 s on first poll after `polling_uart_begin` in
  `xQueueSemaphoreTake` / `uart_read_bytes` / `read_header_scan`.
  Set `CONFIG_ESP_INT_WDT_TIMEOUT_MS=3000` and
  `CONFIG_ESP_INT_WDT_CHECK_CPU1=y` in both `sdkconfig.defaults`
  (verify in build config); IWDT kept enabled as a safety net.
- Replace blocking `uart_flush_input()` (`xSemaphoreTake(rx_mux,
  portMAX_DELAY)`, RX IRQ disable) with `modbus_flush_input_bounded()`:
  100 ms deadline, 64-byte cap, `uart_get_buffered_data_len()` +
  `uart_read_bytes(..., 0)` + `vTaskDelay(10/1)`. Applied in
  `modbus_transaction()`, `modbus_write_single_register()`, and
  `modbus_raw_capture_ex()`; `modbus_write_holding_register()` uses
  the single-register path, so it inherits the fix.
- All Modbus reads poll `uart_get_buffered_data_len()` before
  `uart_read_bytes(..., 0)` via `modbus_read_one_byte()` and yield
  `vTaskDelay(1)` between every byte, even on success. No tight
  loop without a delay/deadline check in `read_header_scan()`,
  `read_exact()`, `read_write_response_scan()`,
  `modbus_raw_capture_ex()`.
- `polling_task()` delays the first `poll_once()` by 2 s (logged),
  feeds the TWDT at loop start and after each chunk
  (`esp_task_wdt_reset()` in `poll_chunk_diag()` and after
  `poll_once()`). TWDT feeding does not reset IWDT — the IWDT
  timeout raise is the fix.
- Display: no UART/Modbus, so only the IWDT bump (no flush fix).
  No display panic was found in available logs (rc2 monitor);
  `GET /version` reachability on rc6 is pending deployment.
- Verified: `Last panic (RAM)` worked in rc5 (generations 5→38,
  persisted). Not regressed in rc6.
- Version bumped to `1.3.0-rc6` in both projects (RC increment only).

## 1.3.0-rc5 (in progress — pending `.231` verification; final `1.3.0` pending verification/deployment) — 2026-12-28

- Fix `read_header_scan()` / `read_exact()` / `read_write_response_scan()` /
  `modbus_raw_capture_ex()` blocking in `uart_read_bytes(..., 100 ms)`.
  The rc4 loop (22 panics in ~90 s, ~400 ms after `polling_uart_begin`,
  in `vListInsert` / `vTaskPlaceOnEventList` / `xRingbufferReceiveUpTo` /
  `uart_read_bytes` / `read_header_scan` / `modbus_transaction` / `poll_once`)
  was the blocking UART read itself, starving the TWDT idle task.
  Now non-blocking: `uart_read_bytes(..., 0)` + `vTaskDelay(10)` +
  `deadline_expired()` after each poll. A missing inverter times out
  after `MODBUS_RESPONSE_TIMEOUT_MS` (1000 ms), returns `-1` / partial
  count, `modbus_transaction()` returns `MB_ERR_TIMEOUT` / `MB_ERR_BAD_RESPONSE`,
  `poll_once()` calls `poll_chunk_failed()` (`modbus_online=false`,
  `failure_count++`) and continues — no panic, no hang, HTTP stays
  reachable. "No inverter attached" is a recoverable timeout, not a panic.
- `polling_task` now subscribes to the TWDT (`esp_task_wdt_add(NULL)`)
  and feeds it on every loop iteration (`esp_task_wdt_reset()` before
  `poll_once()` and after `polling_uart_end()`). `idle_core_mask`
  remains `0x3` (both cores monitored) and `trigger_panic=true` remains.
- Per-chunk diagnostics in `poll_once()` (1.3.0-rc5): `poll_chunk_diag()`
  logs result, duration, `last_raw_count` and `last_error` after each
  transaction completes, outside any blocking UART I/O.
- Panic RAM persistence fix: the rc4 RAM record was in normal `.bss`,
  cleared on reboot, so `Last panic (RAM)` never appeared. In 1.3.0-rc5
  it is in `.rtc_noinit` (`RTC_NOINIT_ATTR`) with a magic guard;
  `boot_diag_init()` logs it if `generation>0` and persists it via
  `boot_diag_panic_ram_persist()` (generation dedup).
- Version bumped to `1.3.0-rc5` in both projects (RC increment only).

## 1.3.0-rc4 (in progress — pending `.231` verification; final `1.3.0` pending verification/deployment) — 2026-12-28

- Panic handler rewritten to be ISR-safe / RAM-only. The rc3 handler
  called `xTaskGetCurrentTaskHandle()`, `pcTaskGetName()`,
  `esp_timer_get_time()`, `esp_get_free_internal_heap_size()`,
  `heap_caps_get_largest_free_block()`, `polling_is_paused()/enabled()`,
  `ota_finalize_ready()`, `g_state` access, `mqtt_panic_connected()`,
  `boot_diag_get_last_panic()` (NVS read + locks) and
  `boot_diag_save_panic_record()` (NVS open/set/commit, locks, retry).
  All block in panic context (interrupts disabled, scheduler stopped)
  and themselves triggered "Interrupt wdt timeout on CPU0" panics in a
  loop (2 panics in ~90 s, first frame `__wrap_esp_panic_handler`).
  Now `__wrap_esp_panic_handler()` reads only `panic_info_t` fields
  (`reason`, `description`, `core`, `addr`, `frame`, `exception`) via
  `panic_print_str` only and stores the record in a volatile static
  RAM structure (`boot_diag_panic_ram_capture()`). No locks, no heap,
  no scheduler, no NVS, no g_state/mqtt/polling calls in panic context.
- NVS persistence deferred to next boot: `boot_diag_init()` reads the
  volatile RAM record and persists it via `boot_diag_panic_ram_persist()`
  (normal task context, proper error handling, generation-based dedup
  via `last_panic_generation`). RAM is not cleared until the next
  panic overwrites it. `boot_diag_save_panic_record()` removed from both
  projects.
- `boot_count=1099` / `ota_state=VALID(2)` / `last_mark_valid=0` explained:
  `boot_diag_init()` increments `boot_count` on every boot (load+1);
  `ota_state=VALID` means a previous boot's health check marked the
  image valid; `last_mark_valid=0` is the flag loaded from the previous
  boot (init resets it to `false` after loading once, to consume it).
  It is not evidence of an invalid image.
- Polling watchdog audit: `modbus_wait_for_gap()` / `read_header_scan()`
  / `read_exact()` contain no `portENTER_CRITICAL` and no `ESP_LOG`;
  worst-case `poll_once()` is ~9.5 s (5 chunks × (900 ms gap + 1000 ms
  timeout)). No `app_state_lock` / `mqtt_lock` is held during blocking
  UART I/O; `polling_uart_begin()` / `polling_uart_end()` are flag-only.
  The rc3 panic loop was the panic handler itself, not polling starvation.
- Version bumped to `1.3.0-rc4` in both projects (RC increment only).

## 1.3.0-rc3 (in progress — pending `.231` verification; final `1.3.0` pending verification/deployment) — 2026-12-28

- Fix `.231` panic loop (`IllegalInstruction` in `modbus_transaction` at
  `growatt_modbus.c:232`, `lock_acquire_generic` in `_vfprintf_r` ->
  `esp_log_va`): removed **all** `ESP_LOG*` calls from `growatt_modbus.c`
  (19 calls in `modbus_transaction()`, `read_header_scan()`,
  `read_write_response_scan()`, `modbus_write_single_register()`,
  `modbus_raw_capture_ex()`, `modbus_set_baud()`). `read_header_scan()`,
  `read_exact()`, `modbus_wait_for_gap()`, `poll_once()` and
  `polling_task()` had no `portENTER_CRITICAL` / ISR / cache-frozen
  `ESP_LOG` calls; poll_once/polling_task logs are outside `app_state_lock`.
  Root cause: ESP-IDF log mutex contention (ESP-IDF issue #4412) — `ESP_LOG`
  in the polling loop starved the watchdog heartbeat before
  `esp_ota_mark_app_valid_cancel_rollback()`, so the bootloader rolled back.
- Panic persistence hardened: `boot_diag_save_panic_record()` now returns
  `esp_err_t`, checks `nvs_open`/`nvs_set`/`nvs_commit` and reports
  failures via `panic_print_str()` only (no `ESP_LOG`/locks in panic
  context), retrying `nvs_open` once. `boot_diag_init()` still does not
  clear the record and logs `PENDING_VERIFY` explicitly before health
  marking. `panic_capture` prints the save result. Previous `rc2` silent
  failures left `last_panic_count:0` / `reason:"(none)"`.
- OTA health marking: `boot_diag_mark_valid(false, ...)` now calls
  `esp_ota_mark_app_invalid_rollback_and_reboot()` instead of marking
  valid; `boot_diag_mark_valid(true, ...)` alone marks valid. Inverter
  health check marks on first successful poll + MQTT connect (1 s poll,
  30 s MQTT fallback, 60 s overall). Display: 15 s time-based check.
- Inverter OTA now pauses MQTT and JK-BMS BLE: `mqtt_client_pause_polling()`
  / `mqtt_client_resume_polling()` release the handle via
  `mqtt_client_release()`, clear `s_mqtt_start_pending`/`s_mqtt_started`/
  `s_reconnect_pending`, set `s_mqtt_ota_paused` (service/start/publish
  no-op, reconnect scheduling refused). `polling_task` no longer calls
  `mqtt_client_service()` during OTA. `jk_bms_ble_pause_ota()` defers BLE
  scan/handshake. `GET /mqtt_status` exposes `ota_paused`,
  `last_ota_pause_ms`, `last_ota_resume_ms`, `publish_attempts_during_ota`.
  Display already paused MQTT via `mqtt_mon_pause_polling()` / `syslog_client_pause(true)`.
- Watchdog decision: `trigger_panic=true` retained. The panic is no longer
  treated as heartbeat starvation — it was log-mutex contention in
  `modbus_transaction`; after removing those logs the watchdog still
  needs to panic on starvation of idle cores. ISR remains flag-only.
- Version bumped to `1.3.0-rc3` in both projects (RC increment only).

## 1.3.0-rc2 (in progress — pending `.231` verification; final `1.3.0` pending verification/deployment) — 2026-12-28

- Panic logging: `__wrap_esp_panic_handler()` in `main/panic_capture.c` and
  `display/main/panic_capture.c` (linker wrap `-Wl,--wrap=esp_panic_handler`)
  runs before the original `esp_panic_handler()`, captures reason,
  description, current task, core, pc/sp, exception, uptime, heap, and
  OTA/Wi-Fi/MQTT/polling flags, prints a summary via `panic_print_str()`
  (no `ESP_LOG`, no locks in panic context), and persists the record to
  NVS `settings` / `lcdmon` as `last_panic_*`. On next boot
  `boot_diag_init()` logs it via `ESP_LOGE` + `syslog_client_error()` as
  `Last panic: ... (count=N, ...)`. `GET /version` and `GET /status.json`
  (inverter) and `GET /version` / `GET /syslog_status` (display) expose
  `last_panic_*`. The watchdog ISR handler sets a deferred flag only
  (re-entering `esp_task_wdt_print_triggered_tasks()` in ISR context is
  unsafe); `trigger_panic=true` remains the last resort.
- Deferred OTA health marking: `boot_diag_start_health_check()` marks
  the running image valid only after the first successful poll + MQTT
  connect (inverter, 60 s fallback) or 15 s after startup (display);
  `app_main()` no longer calls `esp_ota_mark_app_valid_cancel_rollback()`
  immediately. `boot_diag_init()` logs running/next partition, `ota_state`,
  `boot_count`, `rollback_count` (detected when the running partition
  changes without `mark_valid`), and the persisted `last_panic`. OTA
  finalizer logging clarifies that `esp_ota_end()` frees the handle on
  success and failure (no `esp_ota_abort()` after `end()`) and logs
  `esp_ota_end` / `esp_ota_set_boot_partition` failures.
- MQTT crash-loop fixes: publish helpers hold `mqtt_lock` through
  `esp_mqtt_client_publish()`; `mqtt_client_start()` re-checks the
  already-connected guard under `mqtt_lock` before release/init; service
  skips the start call when Wi-Fi is not ready (keeps `start_pending`).
- Version bumped to `1.3.0-rc2` in both projects (RC increment only);
  docs (`docs/ota.md`, `docs/architecture.md`, `docs/configuration.md`,
  `docs/web-ui.md`, `docs/mqtt.md`) and UI headers updated.

## 1.3.0-rc1 (in progress — pending `.231` verification; final `1.3.0` pending verification/deployment) — 2026-12-28

- Watchdog diagnostics: `watchdog_heartbeat_task` now measures reset delta,
  logs reset errors immediately, and logs a throttled (10 s / delta > 1100 ms)
  diagnostic line with uptime, reset count, last delta, free heap, largest
  free internal block, and `esp_task_wdt_status()`. `watchdog_init` logs
  the config (timeout, `idle_core_mask`, `trigger_panic`) and heartbeat
  creation success/failure with stack size. The weak
  `esp_task_wdt_isr_user_handler()` is a deliberate no-op: the IDF ISR
  already calls `esp_task_wdt_print_triggered_tasks()`, and re-entering it
  in ISR context (no ESP_LOG, no locks) is unsafe. `trigger_panic=true`
  remains the last resort.
- Polling diagnostics: `poll_once()` logs per-chunk duration and result,
  `poll_chunk_failed()` logs start/duration, and a summary log records
  failed-chunk counts. `poll_successes`, `poll_failures`, and
  `last_poll_duration_ms` are exposed via `GET /status.json`. `polling_task`
  logs loop duration, `mqtt_client_service()` duration, and
  `polling_uart_begin`/`polling_uart_end` transitions.
- Wi-Fi recovery logs: `wifi_event_handler` logs disconnect reason, RSSI,
  SSID/BSSID, IP state, and `got_ip`/`attempted`/`fallback` flags with
  first-3-then-10 s-summary throttling. `wifi_monitor_task` logs
  `esp_wifi_connect()` return values, retry counts/max, AP-fallback
  reasons, and AP-retry reboot reasons. `mqtt_client_wifi_ready()` logs
  readiness transitions only (not every poll).
- MQTT recovery / transmission: `mqtt_client_service()` logs a deferred
  start when polling is paused (OTA), clears stuck `s_mqtt_started`
  while disconnected, logs reconnect attempts and `mqtt_client_start()`
  return values, and runs even when polling is disabled. Publish helpers
  return `esp_err_t` (`ESP_OK` / `ESP_ERR_INVALID_STATE` / `ESP_FAIL`);
  counters (`publish_attempts`, `publish_success`, `publish_failed`,
  `publish_dropped_disconnected`, `reconnect_attempts`, `disconnects`,
  `errors`, `last_connect_ms`, `last_disconnect_ms`, `last_publish_ms`)
  are exposed via `GET /mqtt_status`, with throttled failure logs
  (5 s) and event-handler logging of `event_id` / `error_handle` details.
- Syslog diagnostics: hostname is `g_state->device_id` (lock copy,
  UTF-8) on the inverter, falling back to MAC-hex with warn-once, and
  `GRWDisplay` unconditionally on the display. `syslog_client` counters
  (`resolve_failed`, `send_failed`, `queue_drops`, `dropped_*`,
  `gated`, plus `poll_failures` / `wifi_disconnects` / `mqtt_disconnects`
  forwarded via syslog) are exposed via `GET /syslog_status` (both
  projects, no new endpoints). Gated/backoff/socket-retry logging is
  throttled; `syslog task started` / `syslog config updated` logs include
  the hostname. Socket() failures retry forever with throttled logging.
- Bump both `DISPLAY_VERSION` (`display/main/ui_common.h`) and
  `ESPGROWATT_VERSION` (`main/config.h`) to `1.3.0-rc1` (RC suffix;
  do not use bare `1.3.0` or `1.2.17`), and the six `main/web_ui.c`
  header versions and the mockup header. Final `1.3.0` is pending
  `.231` verification (`.232` must not receive RC builds).

## 1.2.16 — 2026-12-27

- Display: replace the MQTT header icon with `LV_SYMBOL_LOOP` (0xF079).
  In `display/main/ui.c` `make_header()` (home only), `g_ui.mqtt_icon`
  now renders `LV_SYMBOL_LOOP` instead of the v1.2.15
  `LV_SYMBOL_ENVELOPE` (0xF0E0) — the circular/loop symbol, better
  suited to MQTT's publish/subscribe loop. The Wi-Fi icon
  (`LV_SYMBOL_WIFI`, 0xF1EB), 24×24 sizing, non-clickable handling, and
  the `refresh_home()` colour logic (`COL_OK` green when
  `mqtt_mon_connected()`, `COL_BAD` red when down, no text) are unchanged.
  Mockup (`display/ui/lcd_monitor_mockup.html`): the MQTT envelope SVG is
  replaced with a circular-arrows loop SVG, keeping the green (`ok`) /
  red (`bad`) status states. The mockup header now shows v1.2.16.
- Bump both `DISPLAY_VERSION` (`display/main/ui_common.h`) and
  `ESPGROWATT_VERSION` (`main/config.h`) to `1.2.16`, and the six
  `main/web_ui.c` header versions and the mockup header.

## 1.2.15 — 2026-12-27

- Display: replace the Wi-Fi / MQTT text pills in the home header with
  icon-only status indicators. In `display/main/ui.c` `make_header()`
  (home only), the two `label()` calls are replaced by `LV_SYMBOL_WIFI`
  (0xF1EB) and `LV_SYMBOL_ENVELOPE` (0xF0E0 — the only messaging symbol
  in the LVGL symbol font, standing in for MQTT), each rendered with
  `&lv_font_montserrat_16`, sized 24×24, centred, and non-clickable.
  `refresh_home()` in `display/main/ui_home.c` now sets only the icon
  colour (no text): `COL_OK` (green) when `wifi_app_connected()` /
  `mqtt_mon_connected()`, `COL_BAD` (red) when down — the same green/red
  states as the former pills. The handles are renamed
  `g_ui.wifi_pill` / `g_ui.mqtt_pill` to `g_ui.wifi_icon` /
  `g_ui.mqtt_icon` in `ui_state.h` / `ui_state.c`. Mockup
  (`display/ui/lcd_monitor_mockup.html`): `headerHome()` replaces the
  `.pill` text spans with `.hdr-icon` SVG glyphs (Wi-Fi arcs / envelope),
  green (`ok`) when connected, red (`bad`) when down. Clock, brand/version,
  device dots, and the Settings button are unchanged. The mockup header now
  shows v1.2.15.
- Bump both `DISPLAY_VERSION` (`display/main/ui_common.h`) and
  `ESPGROWATT_VERSION` (`main/config.h`) to `1.2.15`, and the six
  `main/web_ui.c` header versions and the mockup header.

## 1.2.14 — 2026-12-27

- Display: make the Controls-tab Ping and Restart buttons look and behave
  like the other six command buttons. In `display/main/ui_device.c`
  `build_controls()`, extend the 2-column LVGL grid (`LV_LAYOUT_GRID`,
  `LV_GRID_FR(1)` x 2) from 3 to 4 rows, add Ping at row 3 column 0 and
  Restart at row 3 column 1, both with `LV_GRID_ALIGN_STRETCH` via the
  same `button()` helper and `COL_TEXT` foreground. Ping uses `COL_CARD2`
  (same as Start/Stop/Poll); Restart uses the dark red `0x3a1b1b` (same as
  Output off / Reboot inverter ESP), not the bright red `COL_BAD`. Remove
  the separate `action_row()` call and the `lv_obj_set_size()` calls
  (120×44 / 140×44) for Ping/Restart. Keep the `ctrl_ping_btn` /
  `ctrl_restart_btn` assignments, the `ask_ping` / `ask_restart` handlers,
  the dialog behaviour, the info panel / status line, and the grid's
  `flex_grow(1)` layout. Mockup (`display/ui/lcd_monitor_mockup.html`):
  merge the separate Ping/Restart `.ctrl` div into the same 2-column
  grid as the six command buttons (4th row), with the status line moved
  below the grid.
- Bump both `DISPLAY_VERSION` (`display/main/ui_common.h`) and
  `ESPGROWATT_VERSION` (`main/config.h`) to `1.2.14`, and the six
  `main/web_ui.c` header versions and the mockup header. Mockup
  (`display/ui/lcd_monitor_mockup.html`) now shows v1.2.14.

## 1.2.13 — 2026-12-27

- Display: fix Settings page overflow/stretch seen in v1.2.12 (cards
  rendered full-height instead of 110 px). Root cause in
  `display/main/ui_setup.c`: `settings_card()` set `lv_obj_set_height(card,
  110)` and a 36 px button, but the parent `grid` (row-wrap) and `body`
  (column) used default flex alignment, so LVGL stretched flex items to
  the row/container height, overriding the 110 px. Fix: in
  `build_settings_main()` set grid height explicitly to `226` (2 rows ×
  110 + 6 pad_row), set `lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_START,
  LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START)` and the same on `body`;
  in `settings_card()` add `lv_obj_set_flex_grow(card, 0)` and START
  flex_align on the card (and its 36 px button) — the full-width
  Devices card inherits these via `settings_card()`. In `field_btn()`
  and the Edit-device grid, set flex_align START and flex_grow(0),
  and replace the flex_grow(1) auto-size with an explicit grid height
  of `204`
  (3 rows × 64 + 2×6) so the 64 px field height is respected. The
  MQTT / Syslog field grids and the Syslog `level_grid` (78 px)
  get the same START / no-grow discipline. No behaviour, navigation
  targets, text, or font sizes changed.
- Bump both `DISPLAY_VERSION` (`display/main/ui_common.h`) and
  `ESPGROWATT_VERSION` (`main/config.h`) to `1.2.13`, and the six
  `main/web_ui.c` header versions and the mockup header. Mockup
  (`display/ui/lcd_monitor_mockup.html`) now shows v1.2.13.

## 1.2.12 — 2026-12-27

- Display: redesign the Settings landing page (`build_settings_main()` in
  `display/main/ui_setup.c`) so all five sections fit in `BODY_H` (428 px)
  with no overflow or scroll. The page is now a 2-column row-wrap grid of
  compact 110 px cards (Montserrat 14 title + single-line status,
  dot-truncated, + 36 px button, pad 6 / pad_row 6): Wi-Fi + MQTT Broker
  side by side, Syslog + Home display side by side, Devices full-width
  below. Total: 3 rows × 110 + 2 × 6 pad_row + 2 × 6 pad_all = 354 px.
  All navigation targets preserved (`setup_nav` to
  `SETUP_WIFI`/`SETUP_MQTT`/`SETUP_SYSLOG`/`SETUP_HOME_COUNT`/`SETUP_DEVICES`).
- Display: Edit-device page — removed the fixed 160 px grid height that
  clipped 5 `field_btn()` calls (3 rows). The grid is now flex-grow /
  auto-sized to 3 rows of 64 px fields (204 px total), with the toggle
  (44 px) and `ACTION_H` (52 px) row fitting within 336 px ≤ 428 px.
  `field_btn()` height reduced 72 → 64 px (44 px touch target preserved).
  No field removed: Name, Growatt prefix, JK-BMS prefix, Command PIN,
  IP address, plus the enabled toggle and Delete/Save/Cancel actions.
- Display: `SETUP_SYSLOG` — level selector is now a 2-column grid of
  36 px buttons (2 rows × 36 + 6 pad_row = 78 px) instead of four
  full-width 44 px buttons. Total: 160 + 8 + 44 + 8 + 78 + 8 + 52 + 20
  = 376 px ≤ 428 px. Behaviour unchanged (`toggle_syslog_enabled`,
  `set_syslog_level`, `save_syslog`).
- Bump both `DISPLAY_VERSION` (`display/main/ui_common.h`) and
  `ESPGROWATT_VERSION` (`main/config.h`) to `1.2.12`, and the six
  `main/web_ui.c` header versions and the mockup header. Mockup
  (`display/ui/lcd_monitor_mockup.html`) now shows the 2-column
  Settings cards, the 64 px Edit-device grid, and a 2-column
  Syslog level selector.

## 1.2.11 — 2026-12-27

- Display: ping and restart of devices from the display. New
  `display/main/device_ping.c` / `.h` worker task (PSRAM stack, 16 KiB,
  priority 6, `MALLOC_CAP_SPIRAM`) queues requests from the LVGL task and
  never blocks `net_task` or `mqtt_mon_poll()`. Ping uses the lwIP
  `esp_ping_new_session` internal thread (ICMP Echo, `SOCK_RAW`,
  4 s timeout, `count=1`) and reports reachable / RTT / loss.
  Restart connects TCP to `<ip>:1234`, sends `PIN <stored pin>`, waits
  for `PIN accepted`, sends `RESET`, waits for `Resetting...`, then
  closes. Handles no IP, invalid IP, no PIN, Wi-Fi not connected,
  OTA/paused, and already-busy. Results publish via
  `device_ping_poll_result()` on the 400 ms LVGL tick.
- Display: new `ip` field (`DISPLAY_IP_LEN` 16) on
  `display_device_cfg_t`, persisted in NVS `lcdmon` as `d%d_ip`, validated
  as IPv4 dotted-quad (empty allowed) in `settings_valid_ip()`, exposed
  as `FIELD_DEVICE_IP` in the Edit-device UI. Invalid stored IPs are
  cleared on load. Controls tab gains Ping and Restart buttons and an
  IP/status line; Restart uses a red confirmation dialog (reusing
  `dialog_ok()`).
- Inverter: enable PSRAM (`CONFIG_SPIRAM=y`, OCT, 80 MHz, `USE_MALLOC`,
  `XIP_FROM_PSRAM`) in `sdkconfig.defaults` so `syslog_client_init()`
  allocations (queue, work buffers, 6 KiB task stack) succeed — the
  syslog task previously failed deterministically and `GET /syslog_status`
  reported `sent=0`. `main/syslog_client.c` now logs
  `largest_free_internal` / `largest_free_psram` on allocation failures
  to distinguish SPIRAM-disabled from fragmentation.
- Bump both `DISPLAY_VERSION` (`display/main/ui_common.h`) and
  `ESPGROWATT_VERSION` (`main/config.h`) to `1.2.11`, and the six
  `main/web_ui.c` header versions and the mockup header. Mockup adds the
  IP field and Ping/Restart buttons in Controls.

## 1.2.10 — 2026-12-27

- Fix display MQTT intermittent failure in `display/main/mqtt_mon.c` only:
  `MQTT_EVENT_DISCONNECTED` now reuses the existing `s_next_retry_ms`
  backoff mechanism with a fixed 5 s disconnect backoff (no
  `s_start_failures` increment), so `mqtt_mon_poll()` does not retry
  `start_client()` immediately while Wi-Fi is still reconnecting
  (`esp_wifi_connect()` on disconnect is immediate by design).
  `mqtt_mon_poll()` also defers `start_client()` until Wi-Fi has been
  connected for 3 s (`WIFI_STABLE_MS`, tracked from the first poll that
  sees `wifi_app_connected()`), and `reset_start_backoff()` clears both
  backoff and Wi-Fi stability tracking on successful start, pause, or
  apply. `record_start_failure()` and the `start_client()` logs now
  include `heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)`
  (`largest_free_internal`) alongside `free_internal`/`free_heap`, so
  future captures show whether the largest contiguous internal block,
  not total free, constrains the upstream 6,144-byte MQTT worker task.
  No change to `buffer.size` (8192), `s_payload[6144]`, or the upstream
  task stack, and no change to the inverter MQTT client. The
  `display/patches/mqtt_client_psram.patch` is still not applied (no
  clean component override in ESP-IDF 5.5.6); documented only.
  Bump both `DISPLAY_VERSION` (`display/main/ui_common.h`) and
  `ESPGROWATT_VERSION` (`main/config.h`) to `1.2.10`, and the six
  `main/web_ui.c` header versions and the mockup header.

## 1.2.9 — 2026-12-27

- Replace the home header `"n / pages"` indicator with one 16×16 circular
  dot per enabled device (config order, `enabled && growatt[0]`), keyed by
  device slot index in `home_state.device_dots`. Dots are filled by
  `state_color(model_view_state())` — green `LIVE`, amber `STALE`, red
  `FAULT` / `OFFLINE` — and get a 2 px `COL_TEXT` border when their device
  is on the current home page; `refresh_home()` updates fill and border
  every 400 ms tick. Tapping a dot jumps to the page containing that device
  (`enabled_index / settings_home_count()`) without opening the card.
  No `"n / pages"` label remains; dots are shown even on single pages.
  Bump both `DISPLAY_VERSION` (`display/main/ui_common.h`) and
  `ESPGROWATT_VERSION` (`main/config.h`) to `1.2.9`, and the six
  `main/web_ui.c` header versions and the mockup header.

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
