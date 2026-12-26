# ESPGrowatt — ESP32-S3 Modbus Test for Growatt SPF5000ES

ESP-IDF firmware that monitors a Growatt SPF3500/5000 ES over Modbus RTU
via the HW-027 (MAX3232) RS-232 <-> TTL module, and publishes the live
readings on the LAN, MQTT, and the JK-BMS over BLE.

## What it does

* Joins the configured home Wi-Fi as a station. If that join fails after
  retries, starts the recovery SoftAP `ESPGrowatt-Test` / `test1234` at
  **192.168.4.1**
* Polls input registers 0-97 and holding registers 0-112 in 45-word
  chunks. Polling can be started/stopped via HTTP `POST /poll_start` /
  `POST /poll_stop` (or buttons on the dashboard); stopping halts
  UART/Modbus activity, e.g. during OTA.
* Shows raw request/response hex, decoded values, and a log in the browser
* State-changing HTTP, MQTT, and TCP commands require the device PIN.
  The first PIN is set with `POST /pin`. Later mutations send
  `X-ESPGrowatt-Pin`. Until a PIN is set, other mutations return 401.
  Set or change the PIN on the Settings page. The UI keeps it in
  `sessionStorage` for later mutations. The Controls page writes
  holding registers while polling is enabled.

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
commands.

## Build

Current inverter version: `ESPGROWATT_VERSION` `1.1.7` in `main/config.h`
(shown in the web page footers and returned as `ui` by `GET /version`).
v1.1.7 (P1-5) validates MQTT topic prefixes on `POST /mqtt_config`
(rejects empty/colliding growatt/jk prefixes, warns on bare defaults) and
adds warning/suggestion fields to `GET /mqtt_status`, flagging the
insecure default MQTT/AP password `test1234` (change on first setup).
v1.1.6 (P1-3) adds explicit MQTT reconnect/backoff and retained offline JK
state. v1.1.5 (P1-2) locks `g_state` in httpd handlers and snapshots it in
`settings_save_*()` under `app_state_lock()`, and protects
`s_write_pending`/`done`/`async` with a single `s_write_mutex` in
`main/state.c`. v1.1.3 (P0-5) adds a 15 s task watchdog fed only by a dedicated
high-priority heartbeat task (never from polling or the httpd task).
v1.1.4 (P1-1) adds header-scan / TX-echo discard protection to `modbus_write_single_register()`, enforces a global 900 ms `MIN_COMMAND_GAP_MS` gap in the Modbus layer (first read, writes after reads, reads after writes), and marks partial-chunk failures stale in `poll_once()`.
v1.1.2 (P0-4) enforces `ENABLE_WRITE_TEST`: holding writes via
`inverter_write_holding*()`, MQTT `command/toggle` / `command/output`, and
`modbus_write_*()` / `modbus_set_*()` helpers are blocked unless
`ENABLE_WRITE_TEST=1` — PIN gating still applies when enabled.
v1.1.1 (P0-3) bounds-checks `modbus_transaction()` (count 1..48,
`byte_count == count*2`), fixes `url_decode_inplace()` OOB reads, and
removes a dead OTA `received != expected` check — inverter only, no
display changes.

```bash
source /home/gtrig/esp/esp-idf/export.sh
cd /home/gtrig/Projects/Personal/Arduino/ESPGrowatt
idf.py build
```

The Waveshare 800×480 MQTT monitor is a separate project in `display/`.
Build and flash it from that folder. See [display/README.md](display/README.md).

## Flash / update

The production inverters `.231` and `.232` are updated via OTA only
(`POST /ota` with the device PIN — see [docs/ota.md](docs/ota.md) and
[AGENTS.md](AGENTS.md)). Do not flash the root build to `/dev/ttyACM0` —
that port belongs to the separate Waveshare display project in
`display/` (see [display/README.md](display/README.md)).

If home Wi-Fi is configured, open the device on that network. If the
recovery AP is up, join `ESPGrowatt-Test` and browse to
http://192.168.4.1

## Verify

* `Online: YES` and `Polls` increasing = Modbus working
* `Online: NO` + `Response timeout` = wiring, TX/RX swap, or power issue
* Raw `RX:` frames should start with `01 04` / `01 03` and end with a
  valid CRC
* CRC self-test at boot prints `CRC self-test OK: 0x0a84`

## Debug over TCP (no serial cable, no browser)

Connect to the debug server on the device's current IP, port **1234**.
On the recovery AP that address is **192.168.4.1:1234**.
This bypasses the HTTP server entirely — if the web page crashes, you can
still see live poll logs, state, and register dumps here.

```bash
# Linux / macOS
nc -v 192.168.4.1 1234
# or
python3 -c "import socket; s=socket.socket(); s.connect(('192.168.4.1',1234)); s.sendall(b'PING\n'); print(s.recv(1024))"
```

Commands (one per line):

* `PING` — `PONG`
* `STATUS` — online / polls / failures / last_poll / free_heap / last_error
* `REGISTERS` — dump input 0-44 and holding 0-112
* `LOG` — dump the log ring (newest first)
* `HEAP` — free heap size
* `UPTIME` — uptime in ms
* `POLLING` — report polling enabled state
* `PIN <pin>` — unlock `START`, `STOP`, `POLL`, `RAW`, and `RESET`
* `POLL` — request one poll cycle (PIN required)
* `START` — enable Modbus polling (PIN required)
* `STOP` — disable Modbus polling, UART idle (PIN required)
* `RAW` — capture RX bytes (PIN required)
* `RESET` — restart the ESP32 (PIN required)
* `HELP` — list all commands

Live log lines (`Input poll ...`, `Holding poll ...`, `TX: ...`, `RX: ...`)
are also streamed to any connected TCP client as they happen.
