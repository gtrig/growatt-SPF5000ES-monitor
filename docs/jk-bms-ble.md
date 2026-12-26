# JK-BMS — Bluetooth only

JK-BMS is managed over BLE only. No Modbus RTU or CAN for JK-BMS.

## Protocol (syssi/esphome-jk-bms)

- BLE service `0xFFE0`, characteristic `0xFFE1` (write handle `0x03`,
  notify handle `0x05`).
- Command header: `AA 55 90 EB`, response header: `55 AA EB 90`.
- 20-byte commands, 300-byte response frames.
- CRC = sum8 of all bytes except the CRC byte.
- Commands: `0x96` settings, `0x97` device info. After both, cell info (`0x02`) streams on its own.
- The BMS beeps when it accepts a command write. A stable session beeps for the startup requests, then stays quiet.

## Implementation

`main/jk_bms_ble.c/.h`:

- `jk_bms_host_task()` — runs `nimble_port_run()` (registered via
  `nimble_port_freertos_init`).
- `jk_bms_ble_task()` — scan / re-request every 5 s if connected but stale.
  **v1.1.9 (P1-9):** if connected but notify/GATT discovery never
  completes (`!s_notify_ready`, e.g. CCCD `0x2902` not found or notify
  write failed), the task now terminates after `JK_NOTIFY_TIMEOUT_MS`
  (10 s, from `s_connected_at_ms` on `BLE_GAP_EVENT_CONNECT`) instead of
  looping forever connected and never sending the `0x96`/`0x97`
  handshake. Discovery failures are logged in the service / character-
  istic / descriptor / CCCD callbacks, handshake attempts are logged
  (`Handshake attempt N: sending 0x96 + 0x97`), and frame CRC mismatches
  are logged with computed/expected values. Handshake retries go up to
  `JK_HANDSHAKE_MAX_TRIES` (5) every `JK_HANDSHAKE_RETRY_MS` (15 s),
  giving up after `JK_HANDSHAKE_GIVE_UP_MS` (60 s), instead of the old
  2 tries / 20 s give-up.
- Scan: `ble_gap_disc` with `BLE_HS_FOREVER`, passive, filter duplicates;
  on `BLE_GAP_EVENT_DISC`, connect only when the advertised MAC matches
  the configured MAC. The first `0xFFE0` advertiser is not auto-bound,
  and the GAP callback does not write NVS.
- On connect: `ble_gattc_disc_svc_by_uuid(0xFFE0)` ->
  `ble_gattc_disc_all_chrs` -> `ble_gattc_disc_all_dscs` (CCCD `0x2902`)
  -> enable notify, then request `0x96` + `0x97` once.
- Notify (`BLE_GAP_EVENT_NOTIFY_RX`): reassemble the 300-byte frame
  across notifications; validate header + CRC, then parse:
  - `0x01` settings: charge/discharge/balancer/heating switches, cell
    count, capacity, current limits, and the JK02_32S voltage limits
  - `0x02` cell info: cell voltages (0.001 V, offsets 6-69), avg/delta,
    0-based min/max cell numbers, cell resistances, mos temp, battery
    voltage/current, temperature sensors, errors, balance current,
    balancing, SOC, remaining/nominal capacity, cycle count, SOH,
    total runtime, charge/discharge MOSFETs. Cell parsing is limited to
    `cell_count` from the `0x96` settings frame; trailing slots in the
    32-cell array are zeroed and `GET /jk_bms` and the JK-BMS page only
    emit/show the reported count, so unused cells (0.000 V) never win MIN.
  - `0x03` device info: 16-byte name, HW, SW version
  Settings and device-info frames are kept in an 8-frame queue even when
  cell frames arrive faster than the parser task.

JK02_32S settings offsets follow the syssi protocol notes: UVP at byte
10, charge switch at 118, capacity at 130, balance start at 138,
controls bitmask at bytes 282-283, heating temperatures at 284-285, and
discharge undertemperature at 296-297. Request charge/float times and
emergency duration come from the device info frame. Writes use the same
20-byte command frame as `0x96`, with the register at byte 4, length 1
or 4, and the value little-endian at byte 6. Configuration writes are
accepted for software 11 and newer.

## Configuration

- MAC persisted in NVS `settings` (`jk_bms_mac`, `jk_bms_enabled`).
  `jk_bms_ble_connect_by_mac()` parses `AA:BB:CC:DD:EE:FF`, persists,
  and connects.
- HTTP: `POST /jk_bms_connect?mac=AA:BB:CC:DD:EE:FF` enables monitoring and
  connects. `POST /jk_bms_disconnect` drops the BLE link, persists
  `jk_bms_enabled=0`, and stops automatic reconnect until the next connect.
  `GET /jk_bms` JSON: enabled, connected, online, mac, name, hw, sw,
  cell_count, soc, battery voltage/current/power, remaining capacity,
  min/max cell numbers, avg/delta, mos_temp, errors, charge/discharge
  MOSFETs, cell voltages, grouped settings and controls, supported
  command mask, voltage/current/temperature limits, nominal capacity,
  last_update_ms. `online` is true only while the last update is under
  15 seconds (inverter-side threshold; the display treats JK data as
  stale after 60 s). The dashboard reads this JSON for the BMS section.
  The dashboard and JK-BMS page decode the `errors` mask into JK02 names
  and still show the hex value. MQTT publishes the same names on
  `<jk>/sensor/jk-bms_errors/state`, or `None` when the mask is 0.
  A change to a non-zero mask is appended to the device error log.
- `POST /jk_bms_config?key=&value=` writes one JK02_32S setting register and
  requests the settings frame again. The `/jk-bms` page edits those values.

## Config

`CONFIG_BT_ENABLED=y`, `CONFIG_BTDM_CTRL_MODE_BLE_ONLY=y`,
`CONFIG_BT_BLUEDROID_ENABLED=n`, `CONFIG_BT_NIMBLE_ENABLED=y` in
`sdkconfig.defaults`. `REQUIRES bt mqtt` in `main/CMakeLists.txt`.
