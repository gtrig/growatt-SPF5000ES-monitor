# ESPGrowatt — ESP32-S3 Modbus Test for Growatt SPF5000ES

ESP-IDF firmware that monitors a Growatt SPF3500/5000 ES over Modbus RTU
via the HW-027 (MAX3232) RS-232 <-> TTL module, and publishes the live
readings on the LAN, MQTT, and the JK-BMS over BLE. Current version: `1.3.1`
(`ESPGROWATT_VERSION` in `main/config.h`).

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
- State-changing HTTP, MQTT, and TCP commands require the device PIN.
  The first PIN is set with `POST /pin`. Later mutations send
  `X-ESPGrowatt-Pin`. Until a PIN is set, other mutations return 401.
  Set or change the PIN on the Settings page. The UI keeps it in
  `sessionStorage` for later mutations. The Controls page writes
  holding registers while polling is enabled.
- Sends RFC 5424 UDP syslog to `10.0.0.2:5514` by default (level INFO,
  tag `ESPGrowatt`). Configure via `POST /syslog_config` / `GET /syslog_status`.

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
