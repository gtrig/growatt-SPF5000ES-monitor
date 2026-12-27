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

- Inverter firmware: `ESPGROWATT_VERSION` `1.2.8` (`main/config.h`).
  Build: `idf.py build` on 8 MB flash (`ota_0`/`ota_1` `0x300000`).
  Production devices `.231` and `.232` are updated via OTA only — do not
  flash the root build to `ttyACM0` (that device is the display).
  See [ota.md](ota.md). Syslog queue: 32 × 256 B (`SYSLOG_QUEUE_LEN 256`),
  heap-allocated work buffers, no `record[2048]` on the main-task stack.
- Display firmware: `DISPLAY_VERSION` `1.2.8`
  (`display/main/ui_common.h`), first install from `display/` to
  `ttyACM0`, subsequent updates via OTA (`POST /ota`, `GET /version`).
- Polling reads input 0-97 and holding 0-112. Live writes go through
  `POST /write` behind the device PIN and are enabled (`ENABLE_WRITE_TEST=1`).
  See [modbus.md](modbus.md) and [web-ui.md](web-ui.md).
- MQTT: publishes `growatt/status` + `growatt/metrics` and JK-BMS HA-style
  state topics under configurable `growatt` / `jk-bms` prefixes.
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
