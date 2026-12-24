# Modbus RTU

## Physical layer

- UART1, TX GPIO 17, RX GPIO 18 (`config.h`: `MODBUS_TX_GPIO`, `MODBUS_RX_GPIO`).
- HW-027 MAX3232: TTL side 3.3V, RS-232 side 5V. TTL TXD -> ESP RX (GPIO 18),
  TTL RXD -> ESP TX (GPIO 17); RS-232 TXD -> inverter RX (USB-A pin 3),
  RS-232 RXD -> inverter TX (USB-A pin 2).
- 9600 8N1, slave ID 1, CRC-16 (poly 0xA001, init 0xFFFF).
- Minimum 900 ms between commands (`MIN_COMMAND_GAP_MS`).
- Max 45 words per request (input/holding 0-44, plus 45-89 and 90-97 chunks).
- `MODBUS_SWAP_TX_RX=1` swaps TX/RX in software (TTL side only). Do NOT
  swap software and RS-232 wires together — verified live: swap + flag
  gives `modbus_online: true`, `RAW: 01 04 02 00 08 b8 f6`.
- Direct TTL (no HW-027) gives 0 bytes at 9600 and 115200 — the port is
  RS-232, not TTL.

## Polling

`poll_once()` (main.c):
1. Input 0-44 (45 words, FC04)
2. Input 45-89 (45 words)
3. Input 90-97 (8 words)
4. Holding 0-44 (45 words, FC03)

`polling_task` runs every `g_state->poll_interval_ms` (persisted, default
5000 ms) and only while `s_polling_enabled`.

Holding 0-44 is read-only by default (`ENABLE_WRITE_TEST=0` in `config.h`).
Writes go through `modbus_write_holding_register()` / `modbus_set_*()` in
`growatt_modbus.c`; HTTP `POST /write?addr=&value=` and `POST /toggle`
require polling enabled (and `ENABLE_WRITE_TEST` for toggle).

## Register map (verified / inferred)

### Input (0-44, live-verified subset)

| Index | Meaning | Scale |
|---|---|---|
| 0 | System status | 1 (0 Standby, 1 PV&Grid, 2 Discharging, 3 Fault, 4 Flash, 5 PV Charge, 6 Grid Charge, 7 PV&Grid Charge, 8 +Bypass, 9 PV+Bypass, 10 Grid+Bypass, 11 Bypass, 12 PV Charge+Discharge) |
| 1 | PV1 voltage | 0.1 V |
| 2 | PV2 voltage | 0.1 V |
| 3 | PV1 power high | 0.1 W (pair, see H/L note) |
| 4 | PV1 power low | 0.1 W |
| 5 | PV2 power high | 0.1 W |
| 6 | PV2 power low | 0.1 W |
| 7 | PV1 current | 0.1 A |
| 8 | PV2 current | 0.1 A |
| 9 | Load power high | 0.1 W |
| 10 | Load power low | 0.1 W |
| 11 | Output VA high | 0.1 VA |
| 12 | Output VA low | 0.1 VA |
| 13 | AC charge power high | 0.1 W |
| 14 | AC charge power low | 0.1 W |
| 17 | Battery voltage | 0.01 V |
| 18 | Battery SOC | 1 % |
| 19 | Bus voltage | 0.1 V |
| 20 | Grid voltage | 0.1 V |
| 21 | Grid frequency | 0.01 Hz |
| 22 | Output voltage | 0.1 V |
| 23 | Output frequency | 0.01 Hz |
| 24 | Output DC voltage | 0.1 V |
| 25 | Inverter temp | 0.1 °C |
| 26 | DC-DC temp | 0.1 °C |
| 27 | Load percent | 0.1 % |
| 30 | Time total high | 1 (0.5 s) |
| 31 | Time total low | 1 |
| 32 | Buck1 temp | 0.1 °C |
| 33 | Buck2 temp | 0.1 °C |
| 34 | AC output current | 0.1 A |
| 35 | Inverter current | 0.1 A |
| 36 | AC input power high | 0.1 W |
| 37 | AC input power low | 0.1 W |
| 40 | Fault bit | 1 |
| 41 | Warning bit | 1 |
| 42 | Fault value | 1 |
| 43 | Warning value | 1 |
| 44 | DTC | 1 |
| 47 | Constant power OK flag | 1 |

### Input 45-97 (energy counters, polled but H/L unverified)

| Index | Meaning |
|---|---|
| 48-49 | Epv1 today (H/L) |
| 50-51 | Epv1 total (H/L) |
| 56-57 | Eac_chr today (H/L) |
| 58-59 | Eac_chr total (H/L) |
| 60-61 | Ebat_dischr today (H/L) |
| 62-63 | Ebat_dischr total (H/L) |
| 64-65 | Eac_dischr today (H/L) |
| 66-67 | Eac_dischr total (H/L) |
| 68 | AC charge current |
| 69-70 | AC discharge power (H/L) |
| 77-78 | Battery power (H/L, signed) |
| 81 | MPPT fan speed |
| 82 | Inverter fan speed |
| 85-88 | Op discharge energy (H/L) |
| 92-95 | Generator discharge energy (H/L) |

### Holding (0-44)

| Index | Meaning |
|---|---|
| 0 | On/Off (`0x0000` enable, `0x0100` disable) |
| 1 | Output config (0 Battery First, 1 PV First, 2 Utility First, 3 PV&Utility First) |
| 2 | Charge config (0 PV First, 1 PV&Utility, 2 PV Only) |
| 3-6 | Time windows (start/end hours, 0-23) — unverified, do not write |
| 34 | Max charge current (A) |
| 35 | Bulk charge voltage (decivolts) |
| 36 | Float charge voltage (decivolts) |
| 37 | Bat low to utility (decivolts / %) |
| 38 | AC charge current (A) |
| 39 | Battery type (0 AGM, 1 Flooded, 2 User-defined, 3 Lithium, 4 User-defined 2) |
| 18/19 | Output voltage / frequency — unverified |

See [mqtt.md](mqtt.md) for the pair handling used in the legacy
`growatt/metrics` payload. Power uses the 32-bit pair. Energy keeps the
previous `((high << 8) | low)` combine.

## Diagnostics

- `POST /raw`, `POST /raw_all`, `POST /raw_baud_all` — raw RX capture.
- `GET /status.json` — input/holding arrays, status text, log.
- TCP `REGISTERS`, `LOG`, `HEAP`, `UPTIME` — see [tcp-debug.md](tcp-debug.md).
