# ESPGrowatt

**Local monitoring and control for Growatt SPF 5000 ES off-grid inverters and JK-BMS batteries.**

ESPGrowatt is ESP-IDF firmware for an ESP32-S3 that talks to a Growatt
SPF 3500/5000 ES inverter over RS-232 Modbus RTU and to a JK-BMS over
Bluetooth Low Energy. It serves a web UI on your LAN and publishes to
MQTT. An optional 800×480 touchscreen monitor, included in this repo,
shows and controls up to four inverters from the same broker.

| At a glance | |
|---|---|
| Version | `1.3.5` (both projects) |
| Framework | ESP-IDF 5.5.6 |
| Inverter firmware | Repo root: ESP32-S3, 8 MB flash, PSRAM |
| Display firmware | [`display/`](display/README.md): Waveshare ESP32-S3-Touch-LCD-7, LVGL 9 |
| Interfaces | Web UI, HTTP/JSON, MQTT, TCP debug, UDP syslog |

[Features](#key-features) · [Screenshots](#screenshots) · [Hardware](#hardware--wiring) · [Quick start](#quick-start) · [Documentation](#documentation)

## System overview

```text
 Growatt SPF 5000 ES               JK-BMS
         │                            │
  RS-232 │ Modbus RTU                 │ Bluetooth LE
  HW-027 │ (MAX3232)                  │
         └─────────────┬──────────────┘
                       │
            ┌──────────┴──────────┐
            │  ESP32-S3 inverter  │
            │      firmware       │
            └──────────┬──────────┘
                       │ Wi-Fi
         ┌─────────────┴──────────────┐
         │                            │
  Web UI / HTTP API              MQTT broker
  (phone, desktop)                    │
                         ┌────────────┴────────────┐
                         │                         │
                 800×480 LCD monitor      Home Assistant, Grafana,
                 (optional, display/)     other MQTT clients
```

The two firmware projects build and update independently. The inverter
firmware works without the display. The display gets its data over MQTT,
so it needs a broker.

## Key features

### Inverter monitoring and control

- Reads input registers 0–97 and holding registers 0–112 over Modbus RTU.
- Shows solar, grid, load, battery, energy totals, temperatures, and named faults and warnings.
- Offers 42 inverter settings in the web UI, including output and charger source priority.
- Wi-Fi failsafe: if the Wi-Fi connection fails while the output is off, the firmware turns the output back on. See [the exact conditions](docs/configuration.md#wi-fi-failsafe-and-ap-retry).

### JK-BMS and battery ETA

- Connects wirelessly over BLE, with scanning and pairing by MAC address from the web UI.
- Reads cell voltages and resistances, temperatures, MOSFET state, balancer activity, and errors.
- Changes BMS settings, including charge, discharge, and balancer switches and protection limits.
- Estimates time to full or empty from pack capacity (kWh), SOC, and power averaged over 60 seconds. See [the calculation](docs/jk-bms-ble.md#time-to-full--empty).

### Responsive web UI

- Live power-flow diagram with battery ETA, plus inverter and BMS cards, for phone and desktop.
- One Settings page with Favorites, Inverter, BMS, and General Settings tabs. Star any inverter or BMS control to add it to Favorites.
- English and Greek.
- Optional Diagnostics page with a register browser, CSV export, raw capture, and logs.
- Changes require a device PIN.

### 800×480 LCD monitor

- Home layouts for one, two, or four devices per page, with swipe paging.
- Overview, Inverter, Battery, and Controls tabs for each device.
- Source priority, output, polling, and BMS switches, with confirmation prompts.
- On-screen setup for Wi-Fi, MQTT, syslog, and devices.
- Firmware updates over the LAN with on-screen progress.

### MQTT, Home Assistant and reliability

- Configurable topic prefixes for multiple devices, optional TLS, and PIN-protected commands.
- Retained JK-BMS state topics in a Home Assistant-friendly layout. MQTT auto-discovery is not included, so [add the entities manually](docs/mqtt.md#jk-bms-topics-ha-style-retained).
- HTTP OTA with two app partitions and rollback when the new image fails its startup health check.
- Settings stored in NVS, so they survive reboots and power loss.
- Recovery access point when home Wi-Fi is unavailable (inverter firmware only).
- TCP debug server on port 1234 and configurable RFC 5424 UDP syslog.

## Screenshots

### Web UI

| Dashboard (desktop) | Dashboard (mobile) |
|---|---|
| ![Web dashboard on desktop](screenshots/web/01-dashboard-desktop.png) | ![Web dashboard on mobile](screenshots/web/02-dashboard-mobile.png) |

| Mobile menu | Settings: Favorites |
|---|---|
| ![Mobile navigation menu](screenshots/web/03-mobile-menu.png) | ![Favorites settings tab](screenshots/web/04-settings-favorites.png) |

| Settings: Inverter | Settings: BMS |
|---|---|
| ![Inverter settings tab](screenshots/web/05-settings-inverter.png) | ![BMS settings tab](screenshots/web/06-settings-bms.png) |

| Settings: General | Diagnostics |
|---|---|
| ![General settings tab](screenshots/web/07-settings-general.png) | ![Diagnostics page](screenshots/web/08-diagnostics.png) |

### LCD monitor

| Home: one device | Home: two devices |
|---|---|
| ![Display home with one device](screenshots/display/01-home-1-device.png) | ![Display home with two devices](screenshots/display/02-home-2-devices.png) |

| Home: four devices | Device: Overview |
|---|---|
| ![Display home with four devices](screenshots/display/03-home-4-devices.png) | ![Device overview tab](screenshots/display/05-device-overview.png) |

| Device: Inverter | Source priority dropdown |
|---|---|
| ![Device inverter tab](screenshots/display/06-device-inverter.png) | ![Open source priority dropdown](screenshots/display/07-device-inverter-dropdown-open.png) |

| Device: Battery | Device: Controls |
|---|---|
| ![Device battery tab](screenshots/display/08-device-battery.png) | ![Device controls tab](screenshots/display/09-device-controls.png) |

<details>
<summary>More LCD screenshots (19): setup, confirmations, fault and offline states, OTA</summary>

| Home: no devices | Welcome |
|---|---|
| ![Display home with no devices](screenshots/display/04-home-no-devices.png) | ![Welcome screen](screenshots/display/18-welcome.png) |

| Confirm priority | Confirm output off |
|---|---|
| ![Priority change confirmation](screenshots/display/10-confirm-priority.png) | ![Output off confirmation](screenshots/display/11-confirm-output-off.png) |

| Confirm restart | Overview: fault |
|---|---|
| ![Restart confirmation](screenshots/display/12-confirm-restart.png) | ![Device overview with a fault](screenshots/display/13-device-overview-fault.png) |

| Inverter: fault | Overview: offline |
|---|---|
| ![Inverter tab with a fault](screenshots/display/14-device-inverter-fault.png) | ![Device overview while offline](screenshots/display/15-device-overview-offline.png) |

| Inverter: offline | Battery: no BMS |
|---|---|
| ![Inverter tab while offline](screenshots/display/16-device-inverter-offline.png) | ![Battery tab without a BMS](screenshots/display/17-device-battery-no-bms.png) |

| Settings | Settings: Wi-Fi |
|---|---|
| ![Display settings](screenshots/display/19-settings.png) | ![Display Wi-Fi settings](screenshots/display/20-settings-wifi.png) |

| Settings: MQTT | Settings: Syslog |
|---|---|
| ![Display MQTT settings](screenshots/display/21-settings-mqtt.png) | ![Display syslog settings](screenshots/display/22-settings-syslog.png) |

| Settings: Home display | Settings: Device list |
|---|---|
| ![Home display settings](screenshots/display/23-settings-home-display.png) | ![Device list settings](screenshots/display/24-settings-device-list.png) |

| Settings: Edit device | On-screen keyboard |
|---|---|
| ![Edit device form](screenshots/display/25-settings-device-edit.png) | ![On-screen keyboard](screenshots/display/26-settings-keyboard.png) |

| OTA update | |
|---|---|
| ![OTA update progress](screenshots/display/27-ota-update.png) | |

</details>

## Hardware & wiring

**Inverter node**

- ESP32-S3 board with 8 MB flash and octal PSRAM
- HW-027 (MAX3232) RS-232 to TTL module
- Growatt SPF 3500/5000 ES
- JK-BMS with Bluetooth (optional)

| HW-027 | Connects to |
|---|---|
| TTL VCC / GND | ESP32-S3 3.3 V / GND |
| TTL TXD | ESP32-S3 GPIO 18 |
| TTL RXD | ESP32-S3 GPIO 17 |
| RS-232 TXD | Inverter USB-A pin 3 (inverter RX) |
| RS-232 RXD | Inverter USB-A pin 2 (inverter TX) |
| RS-232 GND | Inverter GND |

The link uses UART1 at 9600 baud, 8N1, slave ID 1. `main/config.h`
defines TX as GPIO 17 and RX as GPIO 18, and `MODBUS_SWAP_TX_RX=1` swaps
them in software to match the HW-027 (the UART then transmits on GPIO 18
and receives on GPIO 17). Do not also swap the RS-232 wires.

> [!WARNING]
> The inverter's USB-A port carries RS-232 here. Do not power the ESP32-S3
> from it or plug it into a computer. Use a separate 5 V supply.

**LCD monitor (optional):** Waveshare ESP32-S3-Touch-LCD-7, 800×480 with
GT911 touch. It needs no wiring to the inverter.

More detail: [Modbus and wiring](docs/modbus.md) · [LCD monitor](display/README.md)

## Quick start

> [!IMPORTANT]
> The root project is for the inverter node and `display/` is for the
> Waveshare panel. Do not flash or OTA one project's image to the other
> device. Check the serial port before flashing.

Load ESP-IDF 5.5.6 first, adjusting the path to your installation:

```bash
source ~/esp/esp-idf/export.sh
```

### Inverter firmware

Build and flash over USB from the repo root:

```bash
idf.py build
idf.py -p <inverter-port> flash
```

1. Join the `ESPGrowatt-Test` network (password `test1234`) and open <http://192.168.4.1>.
2. In **Settings > General Settings**, set a device PIN, then your home Wi-Fi. The device restarts and joins your network.
3. Open its new IP address and set up MQTT and the JK-BMS if you use them.

Later updates can go over the network:

```bash
curl -X POST -H "X-ESPGrowatt-Pin: <pin>" \
  --data-binary @build/ESPGrowatt.bin http://<inverter-ip>/ota
```

### LCD monitor firmware

Build and flash over USB, then finish setup on the touchscreen:

```bash
cd display
idf.py build
idf.py -p <display-port> flash
```

Later updates, from the `display/` folder:

```bash
curl -X POST --data-binary @build/ESPGrowattDisplay.bin http://<display-ip>/ota
```

### Check an update

```bash
curl http://<device-ip>/version
```

`ui` should show the new version and `partition` should have switched
between `ota_0` and `ota_1`. The connection may drop as the device
restarts. See [OTA](docs/ota.md) for rollback and troubleshooting.

### Security

Keep both devices on a trusted LAN. Web pages and status endpoints are
readable without a PIN, and the display accepts OTA uploads without one.
`test1234` is also the default MQTT password, so set your own.

## Documentation

| Document | Covers |
|---|---|
| [Documentation index](docs/README.md) | Overview and current device status |
| [Architecture](docs/architecture.md) | Tasks, modules, shared state, boot sequence |
| [Configuration](docs/configuration.md) | Build options, partitions, Wi-Fi, syslog, watchdogs |
| [Modbus](docs/modbus.md) | Wiring, polling, register map |
| [JK-BMS BLE](docs/jk-bms-ble.md) | Protocol, balancing, settings, ETA |
| [MQTT](docs/mqtt.md) | Topics, payloads, commands |
| [Web UI](docs/web-ui.md) | Pages, HTTP endpoints, PIN |
| [OTA](docs/ota.md) | Updates, health checks, rollback |
| [Persistence](docs/persistence.md) | NVS keys and defaults |
| [TCP debug](docs/tcp-debug.md) | Port 1234 commands |
| [LCD monitor](display/README.md) | Display features, setup, build and flash |
| [LCD mockup notes](display/ui/README.md) | Display layout, with an [HTML mockup](display/ui/lcd_monitor_mockup.html) |
| [Web UI mockups](ui/) | [Dashboard and settings](ui/inverter_state_mockup.html), [original design](ui/dashboard_design.html) |
| [Changelog](CHANGELOG.md) | Version history |
