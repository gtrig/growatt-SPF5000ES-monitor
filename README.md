# ESPGrowatt — ESP32-S3 Modbus Test for Growatt SPF5000ES

ESP-IDF test firmware that opens a Wi-Fi AP and verifies Modbus RTU
communication with a Growatt SPF3500/5000 ES via the HW-027
(MAX3232) RS-232 <-> TTL module.

## What it does

* Starts a SoftAP: `ESPGrowatt-Test` / `test1234` at **192.168.4.1**
* Polls input registers 0-44 and holding registers 0-44 every 5 seconds
  (45 words each, the protocol maximum). Polling can be started/stopped
  via HTTP `POST /poll_start` / `POST /poll_stop` (or buttons on the
  dashboard); stopping halts UART/Modbus activity, e.g. during OTA.
* Shows raw request/response hex, decoded values, and a log in the browser
* Read-only by default. Set `ENABLE_WRITE_TEST` in `main/config.h` to 1
  to allow a web toggle of holding register 0 (0x0000 enable / 0x0100 disable)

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

```bash
source /home/gtrig/esp/esp-idf/export.sh
cd /home/gtrig/Projects/Personal/Arduino/ESPGrowatt
idf.py build
```

## Flash

```bash
idf.py flash -p /dev/ttyACM0
```

After flashing, disconnect the USB cable and join the AP from any
phone/tablet/laptop, then browse to http://192.168.4.1

## Verify

* `Online: YES` and `Polls` increasing = Modbus working
* `Online: NO` + `Response timeout` = wiring, TX/RX swap, or power issue
* Raw `RX:` frames should start with `01 04` / `01 03` and end with a
  valid CRC
* CRC self-test at boot prints `CRC self-test OK: 0x0a84`

## Debug over TCP (no serial cable, no browser)

Join the AP, then connect to the debug server on **192.168.4.1:1234**.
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
* `REGISTERS` — dump input 0-44 and holding 0-44
* `LOG` — dump the log ring (newest first)
* `HEAP` — free heap size
* `UPTIME` — uptime in ms
* `POLL` — request one poll cycle
* `START` — enable Modbus polling
* `STOP` — disable Modbus polling (UART idle)
* `POLLING` — report polling enabled state
* `RESET` — restart the ESP32
* `HELP` — list all commands

Live log lines (`Input poll ...`, `Holding poll ...`, `TX: ...`, `RX: ...`)
are also streamed to any connected TCP client as they happen.
