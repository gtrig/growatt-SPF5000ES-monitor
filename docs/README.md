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
| [tcp-debug.md](tcp-debug.md) | TCP debug server on port 1234, PIN-locked commands |
| [ota.md](ota.md) | Dual `ota_0`/`ota_1`, POST `/ota`, GET `/version` |
| [configuration.md](configuration.md) | `config.h`, `sdkconfig.defaults`, partitions, build/flash |
| [../display/README.md](../display/README.md) | Waveshare 800×480 MQTT monitor, setup, and flash |

## Current status (2026-12-26, uncommitted display changes included, display v1.1.3)

- Inverter firmware: `ESPGROWATT_VERSION` `1.1.0` (`main/config.h`).
  Build: `idf.py build` on 8 MB flash (`ota_0`/`ota_1` `0x300000`).
  Production devices `.231` and `.232` are updated via OTA only — do not
  flash the root build to `ttyACM0` (that device is the display). See
  [ota.md](ota.md).
- Display firmware: `DISPLAY_VERSION` `1.1.3`
  (`display/main/ui_common.h`), first install from `display/` to
  `ttyACM0`, subsequent updates via OTA (`POST /ota`, `GET /version`).
  Home views are 1 (single), 2 (dual), and 3 (grid for three
  or four devices) selected by the number of cards on the current page;
  in v1.1.0 the `home_count` setting (1, 2, or 4, default 4) slices
  enabled devices into `ceil(configured / count)` pages, with left/right
  swipe paging and a header "n / pages" indicator. In v1.1.1 the card
  disables gesture bubbling and press/release tracking pages only on a
  dominant-horizontal movement beyond 40 px, distinguishing a swipe from
  a tap. In v1.1.2 the swipe direction was reversed (left swipe -> next
  page, right swipe -> previous page) and `home_page_step()` animates
  the rebuilt home body sliding in from +/-160 px to x=0 over 300 ms
  ease-out. In v1.1.3 home paging is circular: `home_page_step()` applies
  `delta` modulo `pages` via `home_next_page()` in `logic.c`, wrapping
  last -> first and first -> last, while preserving the swipe animation
  direction, `swipe_suppress_click`, and the "n / pages" indicator.
  View 1 lost its
  flow-story / bottom-status lines in v1.0.7 and in v1.0.8 reserves
  explicit height for the detail row's sub-labels and the info/more rows
  so they no longer clip at the card bottom. Post-setup Settings open the
  `SETUP_MAIN` landing page, which shows the home display count and the
  assigned STA IP (`wifi_app_ip()`) as `Wi-Fi: <SSID> - <IP>`
  (plain ASCII hyphen; the em dash U+2014 is not in the Montserrat 14
  glyph range) when connected, `No IP` when not. The display treats Growatt and JK
  data as stale after 60 s (the inverter's JK-BMS `online` flag still
  uses 15 s). See [../display/README.md](../display/README.md) and
  [ota.md](ota.md).
- Polling reads input 0-97 and holding 0-112. Live writes go through
  `POST /write` behind the device PIN. See [modbus.md](modbus.md) and
  [web-ui.md](web-ui.md).
- MQTT: publishes `growatt/status` + `growatt/metrics` (replicating legacy
  octal-ip payload) and JK-BMS HA-style state topics under configurable
  `growatt` / `jk-bms` prefixes. See [mqtt.md](mqtt.md).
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
