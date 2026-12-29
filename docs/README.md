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

Device snapshot (2026-12-29): final `1.3.4` is deployed via OTA to
inverter `.231` (`ota_0`, `boot_count` 2563, `health_ok` true,
`minimum_free` 36,492 B), inverter `.232` (`ota_1`, `boot_count` 48,
`health_ok` true, `minimum_free` 32,128 B), and display `.230` (`ota_0`,
`boot_count` 710, `health_ok` true). Brief post-OTA checks passed on
all three devices (0 HTTP timeouts, 0 resets, 0 MQTT failures; Modbus
and JK-BMS online on `.231` and `.232`). A longer soak was intentionally
skipped at the user's direction, and display touch dropdowns were not
verified remotely (HTTP endpoints only; on-screen visual check remains).

Longer stability baseline from RC testing, both on `.231` (2026-12-29):

| | `1.3.4-rc2` | `1.3.4-rc3` |
|---|---|---|
| Result | Three task watchdog resets, at about 251 s, 419 s and 821 s uptime | Passed a 15-minute test: 0 resets, 0 new panics |
| HTTP | Timeouts before the first reset | 421 requests OK, 0 timeouts |
| MQTT publish failures | Not recorded | 0 |
| Internal heap, minimum ever | 8,316 bytes just after a boot; 144 bytes before the first reset | 29,948 bytes |

The `1.3.4-rc3` 15-minute run remains the longer stability baseline; it
passed all three rc2 failure points, the last by about 150 s. Compare
`reset_reason`, `prev_breadcrumb` and `heap_internal_8bit` from
`GET /version` against this baseline. The cause of earlier interrupt
watchdog resets remains unproven.

- Inverter firmware: `ESPGROWATT_VERSION` `1.3.4` (`main/config.h`).
  The [JK-BMS web UI](web-ui.md#balancer-on-the-dashboard-and-jk-bms)
  reports live balancing, signed amps and estimated high/low cells.
  [Boot diagnostics](web-ui.md#boot-diagnostics) distinguish reset
  cause from saved panic history and expose memory and stack headroom.
  Build: `idf.py build` on 8 MB flash (`ota_0`/`ota_1` `0x300000`).
  Production devices `.231` and `.232` are updated via OTA only — do not
  flash the root build to `ttyACM0` (that device is the display).
  RC testing is limited to `.231`. See [ota.md](ota.md).
  The [syslog worker](configuration.md#syslog) drains 32 structured
  entries and formats each record outside the lock in a 256-byte buffer.
- Display firmware: `DISPLAY_VERSION` `1.3.4`
  (`display/main/ui_common.h`). The Inverter tab sets output and charger
  source priority from two
  [dropdowns](../display/README.md#what-it-does).
  View 1 shows load % under CONSUMPTION and an
  ETA FULL / ETA EMPTY / ETA block in place of LOAD%. Display ETA
  consumes the inverter MQTT ETA topics. The inverter
  publishes those topics whenever JK is fresh (< 15 s), including
  provisional hours with `|slope| >= 0.1` %/h; `trend_valid` is not
  the MQTT publish gate. Display source rejects absurd MQTT hours.
  First install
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
  results. See
  [mqtt.md](mqtt.md) and [jk-bms-ble.md](jk-bms-ble.md).
  Telemetry is queued at QoS 1 within a per-cycle time budget.
  PIN-protected [commands](mqtt.md#commands-subscribe) include output
  (holding 1) and charger (holding 2) source priority.
  Reconnect/backoff: 5 s → 10 s → 30 s. See [mqtt.md](mqtt.md#publishing-and-locking).
- Persistence: `settings_load()` in `app_state_init()`, saved on
  polling/MQTT/Wi-Fi/JK-BMS/PIN changes. See [persistence.md](persistence.md).
- Device PIN: GET stays open. Until a PIN is set, mutations return 401.
  After that, mutations require `X-ESPGrowatt-Pin`. See [web-ui.md](web-ui.md).
- UI mockup: `ui/dashboard_design.html` is an approval-gate mockup, not
  live firmware. The live pages are served from `main/web_ui.c`.
- LCD monitor: `display/` is a separate ESP-IDF project for the Waveshare
  ESP32-S3-Touch-LCD-7. It reads the same MQTT topics and sends PIN
  commands. See [display/README.md](../display/README.md).
