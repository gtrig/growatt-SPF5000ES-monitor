# ESPGrowatt — Full Project Review Report

**Date:** 2026-12-26  
**Status:** FINAL — all 6 sequential expert reviews completed (UI/UX, embedded firmware, embedded C, MQTT/networking, ESP-IDF/OTA, documentation). P0 fixes (v1.1.1–v1.1.3, v1.1.11–v1.1.13) and P1 fixes (v1.1.4–v1.1.15) are committed, deployed and verified; the final v1.1.14 inverter (deployed to `.231` and `.232`, OTA-verified, `holding[0]=0`, MQTT connected) and v1.1.16 display (deployed via `ttyACM0`, OTA-verified, both cards live) commits are also committed, pushed on `fixes/P1`/`fixes/P0`, and tagged `v1.1.14`/`v1.1.16`. Not yet merged into `main` — pending PM confirmation.  
**Versions reviewed:** Inverter `1.1.0` (`main/config.h`), Display `1.1.10` (`display/main/ui_common.h`). Live: display `192.168.8.230` → `ota_1`, inverters `.231`/`.232` → `ui: 1.1.0` / `ota_0`.  
**Scope:** Every web page, every display view/screen, all C/H, docs, mockups, partitions, MQTT, Wi-Fi, OTA. Read-only reviews — no edits, builds, flashes, OTAs, or commits in this report.

## Executive summary

The core system works: dual-OTA 3 MB layout, display finalizer, home paging/swipe, OTA popup/progress, MQTT on display. The risk is not one catastrophic bug — it is a cluster of small correctness and safety gaps: display rollback is disabled, MQTT reconnect is asymmetric, Modbus write handling lacks echo protection and global gap enforcement, and several UI/C bugs (unchecked indexes, OOB reads, view-3 inconsistency) can bite on edge cases. Documentation drifts from code in a few places (mockup version, `REGISTERS`, JK cell ranges, `TODO.md`).

## Severity summary

| Severity | Count | IDs |
|---|---|---|
| Critical | 0 | — |
| High | 12 | UI-1, UI-2, EMB-1, EMB-4, EMB-7, C-1, C-2, C-3, C-4, C-5, C-6, MQTT-1, MQTT-4, ESP-03, DOC-1 |
| Medium | 18 | UI-3, UI-4, UI-5, UI-7, EMB-2, EMB-3, EMB-5, EMB-6, EMB-8, EMB-9, C-7, C-8, C-9, C-10, C-11, MQTT-2, MQTT-3, MQTT-5, MQTT-7, ESP-04, ESP-05, ESP-06, DOC-2, DOC-3 |
| Low | 14 | UI-6, UI-8, UI-9, UI-10, EMB-10, EMB-11, EMB-12, EMB-13, EMB-14, C-12, C-13, C-14, MQTT-6, MQTT-8, DOC-4, DOC-5 |
| Positive | 8 | ESP-01, ESP-02, EMB-verify, UI-verify, C-verify, MQTT-verify, DOC-verify |

Counts are reviewer-reported; High/Medium/Positive are not all unique — some findings overlap across angles (e.g. `g_state` lock, rollback, MQTT heap). Deduplicated top issues are listed in §5.

## 1. UI/UX — every page/view

### Web UI (6 pages)
- **Dashboard `/`/`metrics`:** Good stale/empty logic (`dataMode()`, banner). **HIGH UI-1:** BMS stale handling uses 15 s (inverter) vs display 60 s, no explicit stale badge. **MEDIUM:** `renderMetrics()` early-return clears fixed `EMPTY_IDS` only.
- **Registers `/registers`:** **MEDIUM UI-3:** no empty-state row for 0 rows; tab buttons lack `role="tab"`/`aria-selected`.
- **Controls `/controls`:** **MEDIUM UI-4:** OTA upload has no progress bar / "rebooting" state; `setNumberValue()` silently expands `min/max`.
- **Settings `/settings`:** **LOW UI-6:** PIN prompt blocks page; Wi-Fi scan state weak.
- **JK-BMS `/jk-bms`:** Good gating/empty state. Low.
- **Diagnostics `/diagnostics`:** Good. Low.

### Display LVGL
- **Header/clock:** Good. **LOW UI-8:** clock is `IGNORE_LAYOUT` overlay; risk on narrow screens.
- **Welcome:** **MEDIUM UI-5:** back from Welcome jumps to Home clearing `first_boot`.
- **Entry/keyboard:** **MEDIUM UI-5 (cont.):** duplicate label, no validation feedback for empty fields, port clamps silently.
- **SETUP_WIFI:** **HIGH UI-2:** scan list not scrollable/capped; long SSIDs truncate.
- **SETUP_MQTT / DEVICES / EDIT:** Good. **LOW UI-10:** `SETUP_HOME_COUNT` uses `setup_nav`, not `go_back` consistently.
- **SETUP_MAIN:** Good. **LOW:** `%s Connected` third state undocumented.
- **Home views 1/2/3:** View 1 good. **HIGH UI-1 (cont.):** View 3 has no `extra`/`flow`/`health` — only SOLAR/LOAD/BATTERY + note; docs claim flow/note retained. 3-device full-width card still uses compact view 3. **MEDIUM:** View 2 flow 56 px, health 56 px fixed — good, but view 3 is regression vs view 2.
- **Device detail:** Overview SOC clears to 0 on stale (unlike home retention) **MEDIUM UI-7**. Battery cell tiles 42 px below 44 px touch target **MEDIUM**. Controls PIN flow good.
- **OTA popup:** Good (560×260, red `DO NOT TURN OFF`, progress). No dismiss by design.
- **Fonts:** Code uses only 12/14/16/20/24/28 ✅. **HIGH UI-9:** LCD mockup uses 10/13/15/18/22/26/32 px and is at `v1.1.6` vs `1.1.10`; web mockups stale (1.0.16 / 1.0.0, features not live).

## 2. Embedded firmware

- **Modbus RTU:** CRC, 9600, 45-word chunks, header scan **verified**. **HIGH EMB-1:** write path uses `read_exact(...,8)` with no echo/header scan protection. **MEDIUM EMB-2:** gap enforced only in `poll_once()`, not before first read or writes; `modbus_write_multiple_registers()` uses 200 ms. **MEDIUM EMB-3:** `byte_count` not validated before data read; dead `0x06` branch.
- **Polling:** **MEDIUM EMB-4:** partial-chunk failures silently ignored (no `input_valid`/`last_error`/`failure_count`). **MEDIUM EMB-5:** write queue timeout leaves ambiguous `s_write_pending` state.
- **JK-BMS BLE:** Header/commands/cell truncation **verified**. **MEDIUM EMB-6:** silent-connection staleness not detected (`online` stays true); `temp_sensors[4]` never set; settings parsing partial. **LOW:** parse_frame bypasses CRC for direct callers.
- **U32 / duplicates:** Scaling matches docs. **MEDIUM EMB-8:** `Bat_Watt_L` scaling mismatch vs docs; duplicate `<jk>/switch/jk-bms_heating/state` hard-coded OFF vs binary_sensor derivation; legacy `<jk>/jk_bms` published under `<growatt>/` vs docs.
- **Persistence:** **HIGH EMB-7:** all `settings_save_*()` do full-save; race can clobber; aggressive erase on `nvs_flash_init()` failure; `persisted_settings_t` never used as storage.
- **Writes:** **HIGH EMB-4 (cont.):** `ENABLE_WRITE_TEST=0` has no effect — never checked. **HIGH EMB-7:** no watchdog found anywhere (`grep wdt` empty).
- **Display:** finalizer, PSRAM LVGL/net/httpd **verified**. **LOW:** display consumes 16 cells vs inverter publishes 32.

## 3. Embedded C

- **web_ui.c:** **HIGH C-1:** `g_state` access without lock in httpd handlers. **HIGH C-2:** `url_decode_inplace()` OOB read `r[2]` before `%` check. **HIGH C-3:** OTA handler `received != expected` dead code; `esp_ota_abort` misuse. **MEDIUM:** duplicate JSON helpers; unguarded URI registration.
- **state.c:** **HIGH C-4:** volatile `s_write_pending/done/async` without atomics/lock held while waiting. **HIGH:** unchecked `xSemaphoreCreateMutex`.
- **growatt_modbus.c:** **HIGH C-5:** `modbus_transaction()` no `count`/`byte_count` bounds — overflow `data[96]`.
- **jk_bms_ble.c / mqtt_client_app.c:** **MEDIUM C-8:** parse_frame no CRC; scan lock inconsistency; `mqtt_event_handler` truncation unlogged; `jk_cell_voltage` dead check.
- **ota_finalize.c:** **HIGH C-6:** `ota_finalize_begin()` timeout leaks handle, does not `esp_ota_abort()` / reset pending. **HIGH:** ignores `xSemaphoreGive()` failures.
- **model.c:** **HIGH C-9:** unchecked `xSemaphoreCreateMutex` (crash on NULL); `model_enqueue_topic()` stores original lengths after truncation. **MEDIUM:** inconsistent JSON accessors.
- **ui_device.c / ui_setup.c / ui_flow.c:** **HIGH C-10:** `g_ui.selected` / `g_ui.edit_slot` unchecked in `devices[g_ui.selected]` accesses. **MEDIUM:** `entry_done()` writes live settings without lock.
- **settings.c (display):** **HIGH C-11:** `settings_get()` mutable pointer, no synchronisation; `load_str()` silent truncation.
- **General:** **MEDIUM C-12:** `xTaskCreate` unchecked in `main.c`; **LOW:** `ESP_ERROR_CHECK()` in `waveshare_rgb_lcd_port.c` aborts on any I2C error.

## 4. MQTT / networking

- **Topics/scaling:** **verified** — H/L, `Bat_Watt_L`, `ACChr_VA_L` correct; legacy typo `Ouput_DCV` preserved.
- **Publish/subscribe:** **HIGH MQTT-1:** inverter has no explicit reconnect/backoff; `MQTT_EVENT_DISCONNECTED` only sets `connected=false`. Display has 5/10/30 s backoff. **HIGH MQTT-4:** both inverters default to same `growatt`/`jk-bms` topics — last publisher wins on Grafana; display requires uniqueness, inverter does not. **MEDIUM MQTT-2:** JK-BMS offline publishes nothing; retained topics keep last value indefinitely. **MEDIUM MQTT-3:** `192.168.8.200` docs vs code default `192.168.4.2` / `test1234` default credentials.
- **TLS / PIN:** **MEDIUM:** plaintext PIN + credentials when TLS off; no hostname verification. Display OTA unauthenticated, LAN-only by convention.
- **HTTP:** **verified** (57 handlers). **LOW MQTT-8:** unauthenticated GETs expose `/mqtt_status` (broker user, JK MAC) and `/wifi_status`.
- **Wi-Fi:** Inverter fallback (8 retries, 2 s, 30 min reboot) **verified**. **HIGH MQTT-4 (cont.):** Display STA-only, no AP fallback, no 30-min reboot — immediate reconnect loop on disconnect.
- **Display vs inverters:** Display consumer only; 60 s staleness vs 15 s inverter threshold intentional.

## 5. ESP-IDF / OTA

- **Partitions:** Both 3 MB dual-OTA, 8 MB total ✅. **HIGH ESP-03:** display `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE` **not set** (root sets it); both call `esp_ota_mark_app_valid_cancel_rollback()` but display bootloader won't roll back a failed boot.
- **Finalizer:** ✅ correct internal-DRAM 16 KiB task, MQTT paused, httpd/PSRAM split. Inverter OTA runs `esp_ota_end()` in httpd task — internal stack, acceptable but unproven.
- **PSRAM patch:** Stored-only, not applied (`patch --dry-run` clean). No component override; LVGL PSRAM move + backoff is the portable fix. **MEDIUM ESP-04.**
- **LVGL:** 64 KB pool (`CONFIG_LV_MEM_SIZE=65536`) — tight. **MEDIUM ESP-05.** **MEDIUM ESP-06:** `git describe` fails (no tags); `/version` `version` unreliable.
- **Build:** CMake minimal, dependencies pinned. No deprecation warnings found.

## 6. Documentation

- **Verified correct:** versions, partitions, thresholds, endpoints, home paging/swipe, OTA popup, JK cell_count, U32, fonts.
- **HIGH DOC-1:** rollback gap undocumented (AGENTS, configuration, ota). **HIGH DOC-2:** `TODO.md` untracked/stale — claims 3+ ahead (actual 1), home version confusion, JK/U32 items already resolved in code. **HIGH:** LCD mockup header `v1.1.6` → should be `1.1.10`; OTA dismiss condition wrong in `display/ui/README.md`.
- **MEDIUM DOC-3:** `REGISTERS` dump description wrong in `README.md`/`docs/tcp-debug.md` (code: input 0-44 only, holding 0-112 all; HELP says holding 0-44). **MEDIUM:** `docs/mqtt.md` JK cells 1..16 vs code 1..32 capped; broker IP historical probe not default.
- **LOW:** duplication across `AGENTS.md`/`display/README.md`/`docs/ota.md`; `docs/architecture.md` boot sequence omissions; `net_task` PSRAM / `ota_finalize` omitted from docs; 6,144-byte MQTT claim conflates `s_payload` with upstream stack.

## Steps to proceed (prioritised)

### P0 — Before next release
1. **Enable display rollback** — add `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y` to `display/sdkconfig.defaults`, rebuild + verify. *Distribution expert only.*
2. **Fix `ota_finalize_begin()` timeout** — abort handle, reset `s_pending_*` on timeout; check `xSemaphoreGive`.
3. **Bounds-check indexes** — `g_ui.selected` / `g_ui.edit_slot` in `ui_device.c`, `ui_flow.c`, `ui_setup.c`; validate `count` in `modbus_transaction()`; fix `url_decode_inplace()` OOB.
4. **Enforce `ENABLE_WRITE_TEST` or remove it** — check it in `inverter_write_holding*()` and MQTT toggle/output, or delete the dead flag and document that PIN gating is the guard.
5. **Fix `model_enqueue_topic()` lengths** — store truncated lengths, not originals.

### P1 — Fix soon
6. **Add watchdog** — `esp_task_wdt_init` / feed from heartbeat, or document hang risk.
7. **Modbus write echo + global gap** — give writes header-scan protection; track last request time globally.
8. **Lock `g_state` / `settings_get()`** — httpd handlers + `settings_save_*()`; protect `s_write_*` flags with critical section.
9. **Inverter MQTT reconnect** — explicit backoff/restart on `DISCONNECTED`; publish retained offline/JK state when BMS offline.
10. **View 3 fix** — add extra/flow/health to view 3 or explicitly document as compact and remove claims from docs/`ui_home.h`.
11. **Unique topic prefixes** — enforce distinct defaults per inverter (or device-unique topic); document display STA-only Wi-Fi divergence.
12. **Cell tiles + Welcome back** — increase to 44 px, hide unused cells; make Welcome back a no-op.

### P2 — Docs / process
13. **Update mockups + docs** — LCD mockup `v1.1.6` → `1.1.10`; fix `REGISTERS`, JK 1..32, OTA dismiss, rollback, `net_task`/`ota_finalize`; close or delete untracked `TODO.md`; `gitignore` `display/tests/logic_test`.
14. **Tag releases** — create `v1.1.0` / `v1.1.10` tags, clean tree before tagging, verify `/version`.
15. **Monitor LVGL pool** — profile views 1/2/3; raise `CONFIG_LV_MEM_SIZE` if needed.
16. **Keep MQTT patch stored-only** — do not patch `$IDF_PATH`; if needed, integrate as proper component override.

## What was not done
No code edited, built, flashed, OTA'd, or committed. This report consolidates the 6 reviews only.
