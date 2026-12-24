# ESPGrowatt Documentation

Index of documentation for the ESP32-S3 ESP-IDF firmware that replaces the
octal-ip WiFi-F dongle for a Growatt SPF5000ES (RS-232 via HW-027).

| Doc | What it covers |
|---|---|
| [architecture.md](architecture.md) | Tasks, modules, state, boot sequence |
| [modbus.md](modbus.md) | UART1/Modbus RTU protocol, register map, polling, CRC, TX/RX swap |
| [jk-bms-ble.md](jk-bms-ble.md) | NimBLE JK-BMS BLE only, frames, GATT, parsing |
| [mqtt.md](mqtt.md) | MQTT replication of 192.168.8.200:1883, topics, configurable prefixes, payloads |
| [persistence.md](persistence.md) | NVS `settings` namespace, defaults, save/load points |
| [web-ui.md](web-ui.md) | HTTP handlers, dashboard, config endpoints |
| [tcp-debug.md](tcp-debug.md) | TCP debug server 192.168.4.1:1234 |
| [ota.md](ota.md) | Dual `ota_0`/`ota_1`, POST `/ota`, GET `/version` |
| [configuration.md](configuration.md) | `config.h`, `sdkconfig.defaults`, partitions, build/flash |

## Current status (2026-12-24)

- Build: `idf.py build` — clean on 8 MB flash (`ota_0`/`ota_1` `0x180000`,
  binary `0x12fe80`, 21% free). Fixed `nvs_open` arity, Wi-Fi SSID/password
  array types, MQTT `snprintf` format/arg mismatches, and the H/L pair
  argument count (BatOverCharge).
- Live-verified baseline: `modbus_online: true`, polling input 0-44,
  `status_text: "PV & Grid Charging + Bypass"`. Input poll extended to
  0-97 in 45-word chunks (see [modbus.md](modbus.md)).
- MQTT: publishes `growatt/status` + `growatt/metrics` (replicating legacy
  octal-ip payload) and JK-BMS HA-style state topics under configurable
  `growatt` / `jk-bms` prefixes. See [mqtt.md](mqtt.md).
- Persistence: `settings_load()` in `app_state_init()`, saved on
  polling/MQTT/Wi-Fi/JK-BMS changes. See [persistence.md](persistence.md).
- UI mockup: `ui/dashboard_design.html` (recreation in progress by UI/UX
  subagent, approval gate, not live firmware).
