# JK-BMS — Bluetooth only

JK-BMS is managed over BLE only. No Modbus RTU or CAN for JK-BMS.

## Protocol (syssi/esphome-jk-bms)

- BLE service `0xFFE0`, characteristic `0xFFE1` (write handle `0x03`,
  notify handle `0x05`).
- Command header: `AA 55 90 EB`, response header: `55 AA EB 90`.
- 20-byte commands, 300-byte response frames.
- CRC = sum8 of all bytes except the CRC byte.
- Commands: `0x96` settings, `0x97` device info. After both, cell info
  (`0x02`) streams on its own.
- The BMS beeps when it accepts a command write. A stable session beeps
  for the startup requests, then stays quiet.

## Implementation

`main/jk_bms_ble.c/.h`:

- `jk_bms_host_task()` — runs `nimble_port_run()` (registered via
  `nimble_port_freertos_init`).
- `jk_bms_ble_task()` — scan / re-request every 5 s if connected but
  stale. If connected but notify/GATT discovery never completes
  (`!s_notify_ready`, e.g. CCCD `0x2902` not found or notify write
  failed), the task terminates after `JK_NOTIFY_TIMEOUT_MS` (10 s, from
  `s_connected_at_ms` on `BLE_GAP_EVENT_CONNECT`) instead of looping
  forever connected and never sending the `0x96`/`0x97` handshake.
  Discovery failures are logged in the service / characteristic /
  descriptor / CCCD callbacks, handshake attempts are logged
  (`Handshake attempt N: sending 0x96 + 0x97`), and frame CRC mismatches
  are logged with computed/expected values. Handshake retries go up
  to `JK_HANDSHAKE_MAX_TRIES` (5) every `JK_HANDSHAKE_RETRY_MS` (15 s),
  giving up after `JK_HANDSHAKE_GIVE_UP_MS` (60 s).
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
    32-cell array are zeroed and `GET /jk_bms` and the BMS settings tab only
    emit/show the reported count, so unused cells (0.000 V) never win MIN.
  - `0x03` device info: 16-byte name, HW, SW version
  Settings and device-info frames are kept in an 8-frame queue even when
  cell frames arrive faster than the parser task. Frame parse runs on
  `jk_bms_ble_task` (8192-byte stack), not on the 4 KB NimBLE host task.
  Notify reassembly validates the 300-byte header and sum8 CRC before a
  frame is queued. 1.3.2-rc3: settings / cell / device parse mutates
  live `jk_bms_state_t` under the app-state lock and does not copy a
  full BMS struct onto the parser task stack. Cell parsing remains
  limited to `cell_count` (clamped to `JK_BMS_MAX_CELLS`).

JK02_32S settings offsets follow the syssi protocol notes: UVP at byte
10, charge switch at 118, capacity at 130, balance start at 138,
controls bitmask at bytes 282-283, heating temperatures at 284-285, and
discharge undertemperature at 296-297. Request charge/float times and
emergency duration come from the device info frame. Writes use the same
20-byte command frame as `0x96`, with the register at byte 4, length 1
or 4, and the value little-endian at byte 6. Configuration writes are
accepted for software 11 and newer.

## Live balancing (`GET /jk_bms`)

JK02_32S cell info supplies signed little-endian mA at offsets 170–171
and the balancing action at 172. `balancing_action` is 0 (idle), 1
(charge balancing) or 2 (discharge balancing). `balancing_active` is
true for 1/2, independent of `balancer_enabled` (the configuration
switch), pack current and `max_balance_current` (the configured limit).
`balance_current_a` is the measured signed current in A to three decimals.

`cell_age_ms` measures time since receipt of the CRC-checked `0x02` frame,
not the last settings or device-info update. The four fields above are
`null` when monitoring is disabled, disconnected or offline, before a
cell frame on this connection, at age ≥15 s or for an unknown action.

JK02_32S does **not** identify balancing cells; bytes 218–219 are the
emergency countdown. While active, `estimated_high_cell` and
`estimated_low_cell` are the **one-based** indices of the unique highest
and lowest voltages, not confirmed transfer endpoints. Both are `null`
when inactive, either extreme is tied, the configured count is missing
or outside 2–32, or any configured voltage is missing, non-finite or
outside 1–5 V. The estimate ignores the raw min/max bytes and unused
array slots. MQTT and LCD behaviour are unchanged.

## Configuration

- MAC persisted in NVS `settings` (`jk_bms_mac`, `jk_bms_enabled`).
  `jk_bms_ble_connect_by_mac()` parses `AA:BB:CC:DD:EE:FF`, persists,
  and connects.
- HTTP: `POST /jk_bms_connect?mac=AA:BB:CC:DD:EE:FF` enables monitoring
  and connects. `POST /jk_bms_disconnect` drops the BLE link, persists
  `jk_bms_enabled=0`, and stops automatic reconnect until the next connect.
  `GET /jk_bms` JSON: enabled, connected, online, mac, name, hw, sw,
  cell_count, soc, battery voltage/current/power, remaining capacity,
  min/max cell numbers, avg/delta, mos_temp, errors, charge/discharge
  MOSFETs, cell voltages, grouped settings and controls, supported
  command mask, voltage/current/temperature limits, nominal capacity,
  last_update_ms (age in milliseconds since the last BLE update).
  `online` is true only while the last update is under
  15 seconds (inverter-side threshold; the display treats JK data as
  stale after 60 s). The dashboard reads this JSON for the BMS section.
  1.3.2-rc3: `GET /jk_bms` formats `last_update_ms` with `%llu`.
  See [time to full / empty](#time-to-full--empty) for the ETA fields.
  The dashboard and BMS settings tab decode the `errors` mask into JK02 names
  and still show the hex value. MQTT publishes the same names on
  `<jk>/sensor/jk-bms_errors/state`, or `None` when the mask is 0.
  A change to a non-zero mask is appended to the device error log. The
  display (1.3.2-rc1) parses the retained MQTT topics
  `sensor/jk-bms_time_to_full/state` and `sensor/jk-bms_time_to_empty/state`
  into `device_live_t` and formats them as "ETA full / ETA empty" via
  `battery_time_estimate_text()` (freshness `JK_FRESH_MS` = 60 s); it does
  not parse remaining/nominal capacity for the estimate. Home views 1 and 2 show
  the same estimate as an ETA FULL / ETA EMPTY / ETA block via
  `battery_eta_block()`; view 3 shows no ETA.
  The inverter publishes those MQTT topics whenever JK is fresh, with
  `-1` for a direction that has no estimate.
- `POST /jk_bms_config?key=&value=` writes one JK02_32S setting register
  and requests the settings frame again. The BMS tab (`/settings#bms`) edits those
  values.

## Time to full / empty

`jk_bms_trend_update()` in `main/jk_bms_ble.c` recalculates the ETA on
every `0x02` cell-info frame from pack size, average power and SOC:

- **Pack size:** `full_wh = nominal_capacity_ah × cell_count × 3.2`
  (LiFePO4 nominal 3.2 V per cell), read from the `0x96` settings frame.
  For example, 280 Ah × 16 × 3.2 V = 14,336 Wh.
- **Average power:** the mean of `battery_voltage × battery_current`
  over the last 60 s, sampled at most once per second. Positive is
  charging, negative is discharging.
- **Charging** (average ≥ 15 W):
  `time_to_full_h = full_wh × (100 − soc) / 100 / avg_power_w`.
- **Discharging** (average ≤ −15 W):
  `time_to_empty_h = full_wh × soc / 100 / |avg_power_w|`.

An estimate is available from the first sample once settings have
arrived, and settles as the 60 s window fills. The hour field is `-1`
for the inactive direction. Both are `-1` when the average is within
±15 W, pack size is unknown, or the result is non-finite or over
1000 h. The JK data must be under 15 s old.

`GET /jk_bms` fields:

| Field | Meaning |
|-------|---------|
| `time_to_full_h`, `time_to_empty_h` | Hours, or `-1` for no estimate |
| `estimate_valid` | `true` when either hour field holds an estimate |
| `trend_slope_pct_per_h` | Equivalent SOC rate, `avg_power_w / full_wh × 100`; still reported within ±15 W |
| `trend_sample_count` | Power samples in the 60 s window |

MQTT publishes the same hour values; see [mqtt.md](mqtt.md). The
64-sample ring is in PSRAM with an internal-heap fallback. It is not
stored in NVS, and is cleared on boot, connect and disconnect.

## Config

`CONFIG_BT_ENABLED=y`, `CONFIG_BTDM_CTRL_MODE_BLE_ONLY=y`,
`CONFIG_BT_BLUEDROID_ENABLED=n`, `CONFIG_BT_NIMBLE_ENABLED=y` in
`sdkconfig.defaults`. `REQUIRES bt mqtt` in `main/CMakeLists.txt`.
