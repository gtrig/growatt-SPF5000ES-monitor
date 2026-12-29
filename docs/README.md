# ESPGrowatt Documentation

Index / summary only. Do not duplicate long OTA, MQTT, or home-paging
paragraphs here: OTA detail is in [ota.md](ota.md), MQTT detail in
[mqtt.md](mqtt.md), and display home/setup detail in
[../display/README.md](../display/README.md). Update those single sources
first, then keep this summary in sync.

| Doc | What it covers |
|---|---|
| [architecture.md](architecture.md) | Tasks, modules, state, boot sequence |
| [modbus.md](modbus.md) | UART1/Modbus RTU protocol, register map, polling, CRC, TX/RX swap |
| [jk-bms-ble.md](jk-bms-ble.md) | NimBLE JK-BMS BLE only, frames, GATT, parsing |
| [mqtt.md](mqtt.md) | MQTT topics, configurable prefixes, payloads |
| [persistence.md](persistence.md) | NVS `settings` namespace, defaults, save/load points |
| [web-ui.md](web-ui.md) | HTTP handlers, dashboard, config endpoints |
| [tcp-debug.md](tcp-debug.md) | TCP debug server on port 1234, PIN-locked commands |
| [ota.md](ota.md) | Dual `ota_0`/`ota_1`, POST `/ota`, GET `/version` |
| [configuration.md](configuration.md) | `config.h`, `sdkconfig.defaults`, partitions, build/flash |
| [../display/README.md](../display/README.md) | Waveshare 800×480 MQTT monitor, setup, and flash |

## Current status

- Inverter firmware: `ESPGROWATT_VERSION` `1.3.3-rc5` (`main/config.h`).
  RC for web UI English/Greek and cookie `espgrowatt_lang`, Greek
  strings that keep the English word inverter, a header language
  select with no visible Language label, dashboard
  layout that puts the power-flow graph first with the connection
  banner under that card, and dashboard metric
  cards in two columns on mobile.
  Source `1.3.3-rc5` is built locally and remains undeployed.
  Live `.231` `GET /version` (2026-12-29 ~14:54): `version`
  `v1.1.14-19-gbc2a293-dirty`, `ui` `1.3.3-rc4`,
  `partition` `ota_1`, `boot_count` 2546, `rollback_count` 3,
  `ota_state` 2, `health_ok` true, `health_reason`
  `first successful poll + MQTT connected`,
  `last_panic_count` 0. After the rc4 OTA the first rc4 boot
  was 2544; during a 120 s hold `boot_count` rose to 2545.
  As of 14:50 it was still 2545 and healthy. A later recheck
  found `boot_count` 2546 at 14:53 and it held through 14:54.
  The extra reboot 2545 → 2546 is unexplained here. The `.231`
  dashboard HTML is rc4 and still shows a visible Language
  label. Historical IWDT reboots remain a known open issue;
  the stuck path is not proven.
  `.232` currently runs `ui` `1.3.2`, `partition` `ota_1`,
  `boot_count` 30, `health_ok` true, `version`
  `v1.1.14-17-g2eddae7-dirty`.
  Build: `idf.py build` on 8 MB flash (`ota_0`/`ota_1` `0x300000`).
  Production devices `.231` and `.232` are updated via OTA only — do not
  flash the root build to `ttyACM0` (that device is the display).
  See [ota.md](ota.md). Syslog queue: 32 × 256 B (`SYSLOG_QUEUE_LEN 256`),
  heap-allocated work buffers, no `record[2048]` on the main-task stack.
  Current source still has the 1.3.2-rc5 syslog worker replay of
  boot/panic diagnostics on the first ungated send loop
  (`mqtt_client_wifi_ready()` true and not paused; AP mode counts as
  ready), not immediately after `syslog_client_init()`. After the
  `.231` rc5 boot, `GET /syslog_status`
  showed syslog sending (`sent` growing, 297 at recheck) with boot-time
  drops remaining (`dropped_not_started` 11, `queue_drops` 8).
  Collector content was not readable, so the boot_diag syslog lines
  were not observed on the collector.
- Display firmware: `DISPLAY_VERSION` `1.3.3-rc5`
  (`display/main/ui_common.h`). Version bump only; LCD behaviour
  unchanged. Live display `.230` currently
  reports `ui` `1.3.2`, `ota_0`, `boot_count` 707,
  `health_ok` true, `version` `v1.1.14-17-g2eddae7`.
  The display was not updated in this deploy. Pre-OTA it was
  `1.3.2-rc7` boot 706. LCD layout was not visually confirmed.
  View 1 shows load % under CONSUMPTION and an
  ETA FULL / ETA EMPTY / ETA block in place of LOAD%. Display ETA
  consumes the inverter MQTT ETA topics. Source inverter `1.3.3-rc5`
  publishes those topics whenever JK is fresh (< 15 s), including
  provisional hours with `|slope| >= 0.1` %/h; `trend_valid` is not
  the MQTT publish gate. Display source rejects absurd MQTT hours.
  Live inverter `.231` currently runs `1.3.3-rc4`. First install
  from `display/` to `ttyACM0`, subsequent updates via OTA
  (`POST /ota`, `GET /version`).
  The home header shows one circular dot per enabled device (coloured by
  state, bordered when on the current page); tapping a dot jumps to that
  device's page. There is no `"n / pages"` indicator anymore. The
  Wi-Fi/MQTT text pills in the home header are now icon-only
  (`LV_SYMBOL_WIFI` / `LV_SYMBOL_LOOP`), green when connected and
  red when down. The
  Controls tab adds Ping and Restart via a stored device `ip` (NVS
  `lcdmon` `dN_ip`), running in a PSRAM `device_ping` worker task. In
  v1.2.14 Ping and Restart join the same 2-column grid as the six command
  buttons (4th row) instead of a separate `action_row()`: Ping is `COL_CARD2`,
  Restart is the dark red `0x3a1b1b`. The
  `SETUP_MAIN` Settings page (v1.2.13) is a 2-column grid of 110 px
  cards (354 px total, no scroll) with an explicit 226 px grid and
  flex_align START / flex_grow(0), so cards stay 110 px;
  the Edit-device grid is an explicit 204 px grid of 64 px fields
  (336 px total) and the Syslog level selector is a 2-column grid of
  36 px buttons.
- Polling reads input 0-97 and holding 0-112. Live writes go through
  `POST /write` behind the device PIN and are enabled (`ENABLE_WRITE_TEST=1`).
  See [modbus.md](modbus.md) and [web-ui.md](web-ui.md).
- MQTT: publishes `growatt/status` + `growatt/metrics` and JK-BMS HA-style
  state topics under configurable `growatt` / `jk-bms` prefixes. 1.3.2-rc1
  adds trend-only ETA sensor topics `sensor/jk-bms_time_to_full/state` and
  `sensor/jk-bms_time_to_empty/state` (hours, retained). 1.3.2-rc6 fills
  provisional hour fields for `GET /jk_bms` and the web UI as soon as
  a slope exists. 1.3.2-rc9: MQTT publishes those same hour fields
  whenever JK is fresh, including provisional hours and `-1` / `-1`
  when there is no estimate; `trend_valid` remains the strict
  confidence flag and is not the MQTT publish gate. 1.3.2-rc10:
  provisional hours require `|slope| >= 0.1` %/h and reject absurd
  results. Current source is `1.3.3-rc5`. Live `.231`
  currently runs `1.3.3-rc4`. Live `.232` currently runs
  `1.3.2`. See
  [mqtt.md](mqtt.md) and [jk-bms-ble.md](jk-bms-ble.md).
  Reconnect/backoff: 5 s → 10 s → 30 s. See [mqtt.md](mqtt.md).
- Persistence: `settings_load()` in `app_state_init()`, saved on
  polling/MQTT/Wi-Fi/JK-BMS/PIN changes. See [persistence.md](persistence.md).
- Device PIN: GET stays open. Until a PIN is set, mutations return 401.
  After that, mutations require `X-ESPGrowatt-Pin`. See [web-ui.md](web-ui.md).
- UI mockup: `ui/dashboard_design.html` is an approval-gate mockup, not
  live firmware. The live pages are served from `main/web_ui.c`.
- LCD monitor: `display/` is a separate ESP-IDF project for the Waveshare
  ESP32-S3-Touch-LCD-7. It reads the same MQTT topics and sends PIN
  commands. See [display/README.md](../display/README.md).
