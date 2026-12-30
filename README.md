# ESPGrowatt — ESP32-S3 Modbus Test for Growatt SPF5000ES

ESP-IDF firmware that monitors a Growatt SPF3500/5000 ES over Modbus RTU
via the HW-027 (MAX3232) RS-232 <-> TTL module, and publishes the live
readings on the LAN, MQTT, and the JK-BMS over BLE. Current source
version: `1.3.5` (`ESPGROWATT_VERSION` in `main/config.h`).
`1.3.5` release candidates were hardware-tested on `.231`, and final
`1.3.5` is deployed to `.231` and `.232`. It combines Controls,
JK-BMS and Settings into one [Settings page](docs/web-ui.md#settings-page)
with a Favorites tab, and moves Registers into a Diagnostics page that
stays out of the menu until enabled.
The dashboard and the BMS settings tab show live balancer activity and signed
amps. [High/low cells are estimates](docs/jk-bms-ble.md#live-balancing-get-jk_bms),
not IDs reported by the BMS.
`1.3.4` adds [reset and memory diagnostics](docs/web-ui.md#boot-diagnostics),
bounds browser polling, moves syslog record formatting to the worker,
prefers PSRAM for larger allocations and
[bounds MQTT publishing](docs/mqtt.md#publishing-and-locking) in the
polling task. It also adds an MQTT
[charger priority command](docs/mqtt.md#commands-subscribe) and
[source-priority dropdowns](display/README.md#what-it-does) on the
display's Inverter tab. Final `1.3.4` was OTA'd to `.231`, `.232`, and
display `.230` with brief post-OTA HTTP checks (a longer soak was
skipped at the user's direction; display touch dropdowns remain a user
visual check). See the [device snapshot](docs/README.md#current-status)
for installed versions and the earlier RC test results.

Previous final release (`1.3.3`): web UI English/Greek, dashboard layout, Greek
inverter wording, and dashboard BMS ETA showing only Full while
charging or Empty while discharging.
The cause of historical interrupt-watchdog resets is still unproven.
A zero panic count does not rule out a watchdog reset.

## Screenshots

### Inverter Web UI

| Dashboard (Desktop) | Dashboard (Mobile) |
|---|---|
| ![Dashboard Desktop](screenshots/web/01-dashboard-desktop.png) | ![Dashboard Mobile](screenshots/web/02-dashboard-mobile.png) |

| Mobile Menu | Settings — Favorites |
|---|---|
| ![Mobile Menu](screenshots/web/03-mobile-menu.png) | ![Settings Favorites](screenshots/web/04-settings-favorites.png) |

| Settings — Inverter | Settings — JK-BMS |
|---|---|
| ![Settings Inverter](screenshots/web/05-settings-inverter.png) | ![Settings JK-BMS](screenshots/web/06-settings-bms.png) |

| Settings — General | Diagnostics |
|---|---|
| ![Settings General](screenshots/web/07-settings-general.png) | ![Diagnostics](screenshots/web/08-diagnostics.png) |

### LCD Monitor Display (800×480)

| Home (1 Device) | Home (2 Devices) |
|---|---|
| ![Home 1 Device](screenshots/display/01-home-1-device.png) | ![Home 2 Devices](screenshots/display/02-home-2-devices.png) |

| Home (4 Devices) | Device Overview |
|---|---|
| ![Home 4 Devices](screenshots/display/03-home-4-devices.png) | ![Device Overview](screenshots/display/05-device-overview.png) |

| Device — Inverter | Inverter Priority Dropdown |
|---|---|
| ![Device Inverter](screenshots/display/06-device-inverter.png) | ![Inverter Dropdown](screenshots/display/07-device-inverter-dropdown-open.png) |

| Device — Battery | Device — Controls |
|---|---|
| ![Device Battery](screenshots/display/08-device-battery.png) | ![Device Controls](screenshots/display/09-device-controls.png) |

<details>
<summary>More display screenshots (19 images: dialogs, fault/offline states, welcome, settings, OTA)</summary>

| Home (No Devices) | Welcome |
|---|---|
| ![Home No Devices](screenshots/display/04-home-no-devices.png) | ![Welcome](screenshots/display/18-welcome.png) |

| Confirm Priority | Confirm Output Off |
|---|---|
| ![Confirm Priority](screenshots/display/10-confirm-priority.png) | ![Confirm Output Off](screenshots/display/11-confirm-output-off.png) |

| Confirm Restart | Device Overview (Fault) |
|---|---|
| ![Confirm Restart](screenshots/display/12-confirm-restart.png) | ![Device Overview Fault](screenshots/display/13-device-overview-fault.png) |

| Device Inverter (Fault) | Device Overview (Offline) |
|---|---|
| ![Device Inverter Fault](screenshots/display/14-device-inverter-fault.png) | ![Device Overview Offline](screenshots/display/15-device-overview-offline.png) |

| Device Inverter (Offline) | Device Battery (No BMS) |
|---|---|
| ![Device Inverter Offline](screenshots/display/16-device-inverter-offline.png) | ![Device Battery No BMS](screenshots/display/17-device-battery-no-bms.png) |

| Settings | Settings — Wi-Fi |
|---|---|
| ![Settings](screenshots/display/19-settings.png) | ![Settings Wi-Fi](screenshots/display/20-settings-wifi.png) |

| Settings — MQTT | Settings — Syslog |
|---|---|
| ![Settings MQTT](screenshots/display/21-settings-mqtt.png) | ![Settings Syslog](screenshots/display/22-settings-syslog.png) |

| Settings — Home Display | Settings — Device List |
|---|---|
| ![Settings Home Display](screenshots/display/23-settings-home-display.png) | ![Settings Device List](screenshots/display/24-settings-device-list.png) |

| Settings — Edit Device | Settings — On-Screen Keyboard |
|---|---|
| ![Settings Edit Device](screenshots/display/25-settings-device-edit.png) | ![Settings Keyboard](screenshots/display/26-settings-keyboard.png) |

| OTA Update | |
|---|---|
| ![OTA Update](screenshots/display/27-ota-update.png) | |

</details>

## What it does

- Joins the configured home Wi-Fi as a station. If that join fails after
  retries (8 attempts, 2 s apart), starts the recovery SoftAP
  `ESPGrowatt-Test` / `test1234` at **192.168.4.1** (channel 1). After AP
  fallback the device reboots after 5 minutes to try the configured Wi-Fi
  again; intentional AP mode with no STA config does not reboot.
- Polls input registers 0-97 and holding registers 0-112 in 45-word
  chunks. Polling can be started/stopped via HTTP `POST /poll_start` /
  `POST /poll_stop` (or buttons on the dashboard); stopping halts
  UART/Modbus activity, e.g. during OTA.
- Shows raw request/response hex, decoded values, and a log in the browser.
  The web UI is English or Greek. The header language select has no
  visible Language label and stores cookie `espgrowatt_lang` so the
  choice persists across page loads. Greek UI strings keep the
  English word inverter.
  The dashboard shows the Inverter power flow graph first after the
  header; the connection banner sits under that card; the three
  summary cards sit at the bottom of the flow card.
- State-changing HTTP, MQTT, and TCP commands require the device PIN.
  The first PIN is set with `POST /pin`. Later mutations send
  `X-ESPGrowatt-Pin`. Until a PIN is set, other mutations return 401.
  Set or change the PIN under Settings > General Settings. The UI keeps it in
  `sessionStorage` for later mutations. The Inverter settings tab writes
  holding registers while polling is enabled.
- Sends RFC 5424 UDP syslog to `10.0.0.2:5514` by default (level INFO,
  tag `ESPGrowatt`). Configure via `POST /syslog_config` / `GET /syslog_status`.
  1.3.2-rc5: the syslog worker replays a boot diagnostic report over
  syslog on the first loop where it is allowed to send
  (`mqtt_client_wifi_ready()` true and not paused; AP mode counts as
  ready), before draining later queued messages. The report includes
  human-readable reset reason, `boot_count`, stored/RAM panic records if
  valid, previous-boot RTC breadcrumb, and current heap.
  `boot_diag_init()` still runs before syslog and logs those facts to
  serial only. The report skips the Wi-Fi wait, but delivery remains
  best-effort through the [32-entry queue](docs/configuration.md#syslog). Other early
  `syslog_client_*` calls (watchdog init, CRC, Wi-Fi join) still happen
  before syslog start and can increment `dropped_not_started`. After
  the `.231` OTA of `1.3.2-rc5`, `GET /syslog_status` showed syslog
  sending after boot (`sent` growing, 297 at recheck) with boot-time
  drops still present (`dropped_not_started` 11, `queue_drops` 8).
  Collector content was not readable, so the boot_diag syslog lines
  were not observed on the collector. RC — deployed to `.231` for
  verification; not committed; not sent to `.232`.
- Estimates battery time to full or empty from pack size
  (nominal Ah × cells × 3.2 V), signed power averaged over 60 s, and SOC.
  There is no estimate while average power is within ±15 W. The result is
  in `GET /jk_bms`, on MQTT, and in the web UI, which shows only Full
  while charging or Empty while discharging. See
  [the calculation](docs/jk-bms-ble.md#time-to-full--empty).

## Wiring (HW-027)

| HW-027 | ESP32-S3 |
|---|---|
| TTL VCC | 3.3V |
| TTL GND | GND |
| TTL TXD | RX GPIO 18 (UART1) |
| TTL RXD | TX GPIO 17 (UART1) |
| RS232 VCC | 3.3V (shared) |
| RS232 GND | GND |
| RS232 TXD | Inverter RX (USB-A pin 3) |
| RS232 RXD | Inverter TX (USB-A pin 2) |

Use a separate 5V supply for the ESP32-S3 and the HW-027. The
inverter's USB-A port is RS-232 only — do not power the ESP from it.

Baud: 9600, 8N1, slave ID 1, CRC-16 Modbus. Minimum 900 ms between
commands. `MODBUS_SWAP_TX_RX=1` is software compensation for the HW-027
wiring — do not swap the RS-232 wires and software at the same time.

## Build

```bash
source /home/gtrig/esp/esp-idf/export.sh
cd /home/gtrig/Projects/Personal/Arduino/ESPGrowatt
idf.py build
```

The Waveshare 800×480 MQTT monitor is a separate project in `display/`.
Build and flash it from that folder. See [display/README.md](display/README.md).

**Panic-flow audit (1.3.0-rc9):** the `1.3.0-rc6` panic loop (28
`IllegalInstruction` panics in ~90 s on `.231`, 0 IWDT) was caused by a
lock-held `ESP_LOG` in `mqtt_client_service()`; rc8 unlocks before every
log/syslog in `mqtt_client_service()`, `mqtt_client_init()` and
`mqtt_client_start()` and removes nested `mqtt_state_lock()` calls.
rc9 fixes the remaining rc8 reboot loop: the `health_check_task()` in
`boot_diag.c` returned after marking (FreeRTOS abort, `IllegalInstruction`
pc `0x40383e8c` every ~61 s on a USB-only device with no inverter) — rc9
deletes the task with `vTaskDelete(NULL)` after marking exactly once,
treats graceful no-inverter poll timeouts (`poll_failures > 0`, MQTT
connected, no panic since boot) as health, and leaves the device running
when rollback fails instead of rebooting/aborting.
See [docs/mqtt.md](docs/mqtt.md) and [docs/configuration.md](docs/configuration.md).

## Flash / update

The production inverters `.231` and `.232` are updated via OTA only
(`POST /ota` with the device PIN — see [docs/ota.md](docs/ota.md)).
Do not flash the root build to `/dev/ttyACM0` — that port belongs to the
separate Waveshare display project in `display/`.

If home Wi-Fi is configured, open the device on that network. If the
recovery AP is up, join `ESPGrowatt-Test` and browse to
http://192.168.4.1

## Verify

- `Online: YES` and `Polls` increasing = Modbus working
- `Online: NO` + `Response timeout` = wiring, TX/RX swap, or power issue
- Raw `RX:` frames should start with `01 04` / `01 03` and end with a
  valid CRC
- CRC self-test at boot prints `CRC self-test OK: 0x0a84`

## Debug over TCP (no serial cable, no browser)

Connect to the debug server on the device's current IP, port **1234**.
On the recovery AP that address is **192.168.4.1:1234**.
This bypasses the HTTP server entirely.

```bash
nc -v 192.168.4.1 1234
```

Commands (one per line):

- `PING` — `PONG`
- `STATUS` — online / polls / failures / last_poll / free_heap / last_error
- `REGISTERS` — dump input 0-44 and holding 0-112
- `LOG` — dump the log ring (newest first)
- `HEAP` — free heap size
- `UPTIME` — uptime in ms
- `POLLING` — report polling enabled state
- `PIN <pin>` — unlock `START`, `STOP`, `POLL`, `RAW`, and `RESET`
- `POLL` — request one poll cycle (PIN required)
- `START` — enable Modbus polling (PIN required)
- `STOP` — disable Modbus polling, UART idle (PIN required)
- `RAW` — capture RX bytes (PIN required)
- `RESET` — restart the ESP32 (PIN required)
- `HELP` — list all commands

Live log lines (`Input poll ...`, `Holding poll ...`, `TX: ...`, `RX: ...`)
are also streamed to any connected TCP client as they happen.
1.3.2-rc8: each accepted client sets `SO_RCVTIMEO` to 60 s and an
idle or stuck debug client is closed. The command set is unchanged.
