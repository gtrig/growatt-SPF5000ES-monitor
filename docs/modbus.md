# Modbus RTU

## Physical layer

- UART1, TX GPIO 17, RX GPIO 18 (`config.h`: `MODBUS_TX_GPIO`, `MODBUS_RX_GPIO`).
- HW-027 MAX3232: TTL side 3.3V, RS-232 side 5V. TTL TXD -> ESP RX (GPIO 18),
  TTL RXD -> ESP TX (GPIO 17); RS-232 TXD -> inverter RX (USB-A pin 3),
  RS-232 RXD -> inverter TX (USB-A pin 2).
- 9600 8N1, slave ID 1, CRC-16 (poly 0xA001, init 0xFFFF).
- Minimum 900 ms between commands (`MIN_COMMAND_GAP_MS`).
- Max 45 words per request (input 0-44, 45-89, and 90-97; holding 0-44, 45-89, and 90-112).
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
5. Holding 45-89 (45 words)
6. Holding 90-112 (23 words)

`polling_task` runs every `g_state->poll_interval_ms` (persisted, default
5000 ms, clamped to 2000-60000) and only while `s_polling_enabled`.

Every request waits for the global 900 ms `MIN_COMMAND_GAP_MS` gap via
`modbus_wait_for_gap()` in `main/growatt_modbus.c`, tracked in
`modbus_client_t.last_request_tick` on every TX (reads, writes, and raw
captures). This covers the first read, reads after a write, and writes
after a read; `poll_once()` no longer keeps a local `last_request_ms`.
Writes use the same header-scan / TX-echo discard protection as reads:
`modbus_write_single_register()` scans byte-by-byte, discards stray bytes
and the first matching TX-echo frame, then validates the real response
(slave, function, address, value, CRC). `modbus_write_multiple_registers()`
no longer delays 200 ms between sequential single writes — each single
write enforces the 900 ms gap itself.

Holding 0-44 stays valid if the later holding reads fail. `holding_ext_valid`
is true only after holding 45-112 succeeds. On any chunk failure, `poll_once()`
marks the relevant validity flag (`input_valid` or `holding_valid`) false,
records `last_error`, and increments `failure_count` — for input 45-89, input
90-97, holding 0-44, holding 45-89, and holding 90-112, not just the first
chunk.

The Controls page writes the SPF 5000 ES settings listed below through
`POST /write?addr=&value=` while polling is enabled. Writes require the
device PIN. Battery type, output voltage, and output frequency can be
changed only in standby. Maximum charging current cannot be changed
while the battery type is Lithium. Communication protocol 0 is allowed
as not set. `POST /toggle` also requires the PIN. `ENABLE_WRITE_TEST`
is enforced (v1.1.2, P0-4): holding writes are blocked unless
`ENABLE_WRITE_TEST=1`. `inverter_write_holding()` /
`inverter_write_holding_async()` in `main/state.c`, the MQTT
`command/toggle` / `command/output` paths in `main/mqtt_client_app.c`,
and `modbus_write_*()` / `modbus_set_*()` helpers in `main/growatt_modbus.c`
check `ENABLE_WRITE_TEST` and block / return `MB_ERR_INVALID_PARAMS` with a
clear log when it is 0. When 1, writes are allowed (PIN still required for
HTTP, PIN token still required for MQTT).

## Register map (verified subset only)

The tables below are **not** a complete or exhaustive register map.
Input 0-44 is the live-verified subset (polled first, and the only
range `TCP REGISTERS` dumps). Input 45-97 and holding 0-112 are
polled, but their meanings are inferred from the SPF 3500/5000 ES
manual / protocol notes, not all live-verified on hardware. Indices
not listed are undecoded in the code; do not infer a meaning for them.
Use this section to document the verified subset, not to claim every
index in 0-112 is understood.

## Register map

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
| 40 | Fault code. 0 means no fault. Names follow the SPF 3500/5000 ES manual | 1 |
| 41 | Warning bit, low word. Each set bit is a warning | 1 |
| 42 | Warning bit high. Each set bit is a warning, including BMS warnings | 1 |
| 43 | Warning value. The protocol gives no decode | 1 |
| 44 | DTC | 1 |
| 47 | Constant power OK flag | 1 |

### Input 45-97 (energy counters, inferred subset)

Only the indices listed below are decoded; the rest of 45-97 is
polled but not decoded. The Registers page decodes the energy high
words as kWh with `((high << 8) | low) * 0.1`.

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

### Holding (0-112, inferred subset)

Only the indices listed below are decoded / named. Names follow the
SPF 3500/5000 ES user manual. Register numbers follow the OffGrid
SPF5000 protocol.

| Index | Manual name |
|---|---|
| 0 | AC output (`0x0000` enabled, `0x0100` disabled) |
| 1 | Output source priority (0 Solar battery utility / SBU, 1 Solar first, 2 Utility first, 3 Solar utility battery / SUB) |
| 2 | Charger source priority (0 Solar first, 1 Solar and utility, 2 Only solar) |
| 3-4 | AC output time, start and end hour. 00 and 00 means all day |
| 5-6 | Utility charging time, start and end hour. 00 and 00 means all day |
| 7 | PV input mode (0 Independent, 1 Parallel) |
| 8 | AC input voltage range (0 Appliance, 1 UPS, 2 Generator) |
| 15 | LCD language (1 English) |
| 18 | Output voltage (0 208 V, 1 230 V, 2 240 V, 3 220 V), standby only |
| 19 | Output frequency (0 50 Hz, 1 60 Hz), standby only |
| 20 | Auto restart when overload occurs (0 enable, 1 disable, 2 switch to utility) |
| 21 | Auto restart when over temperature occurs (0 enable, 1 disable) |
| 22 | Alarm control (1 on, 0 off) |
| 30 | Address setting |
| 34 | Maximum charging current (A). The manual says this cannot be changed when battery type is Lithium |
| 35 | C.V. charging voltage (decivolts) |
| 36 | Floating charging voltage (decivolts) |
| 37 | Back to utility source (decivolts, or % when Lithium) |
| 38 | Maximum utility charging current (A) |
| 39 | Battery type (0 AGM, 1 Flooded, 2 User-Defined, 3 Lithium, 4 User-Defined 2), standby only |
| 45-50 | Year, month, date, hour, minute, second. These SPF 5000 ES units report and keep the four-digit year |
| 72 | Weekday |
| 81 | Number of series batteries |
| 82 | Low DC cut-off (decivolts, or % when Lithium) |
| 95 | Back to battery mode (decivolts, or % when Lithium) |
| 96 | Overload bypass (1 enable, 0 disable) |
| 97 | Power saving mode (1 enable, 0 disable) |
| 104 | Backlight control (1 on, 0 off) |
| 106 | Communication protocol (0 not set, 1-50 RS485 L01-L50, 51-99 CAN L51-L99) |
| 107 | Beeps while primary source is interrupted (1 on, 0 off) |
| 108-112 | Battery equalization enable, voltage, equalized time, timeout, interval |

See [mqtt.md](mqtt.md) for the pair handling used in the legacy
`growatt/metrics` payload. Power uses the 32-bit pair. Energy keeps the
previous `((high << 8) | low)` combine.

## Diagnostics

- `POST /raw`, `POST /raw_all`, `POST /raw_baud_all` — raw RX capture.
- `GET /status.json` — input 0-97 and holding 0-112 arrays, status text, log. Returns 500 if the JSON would truncate.
- TCP `REGISTERS`, `LOG`, `HEAP`, `UPTIME` — see [tcp-debug.md](tcp-debug.md).
