# MQTT

The inverter publishes to a shared broker. The default host in
`main/state.c` is `192.168.4.2:1883` (overridden by NVS `mqtt_host`);
the display has no baked-in broker default and uses the shared broker
configured during first setup / `SETUP_MAIN`. All broker addresses are
configurable via `POST /mqtt_config` / `GET /mqtt_status`.

## Configurable topic prefixes (multiple devices)

Every device must be addressable by a different prefix. There are
**two independent prefixes**:

| Setting | Default | Published | Subscribed |
|---|---|---|---|
| `mqtt_topic` (`growatt_topic`) | `growatt` | `<prefix>/status`, `<prefix>/metrics`, `<prefix>/errors`, `<prefix>/holding`, `<prefix>/controls` | `<prefix>/command/polling`, `poll`, `toggle`, `reset`, `output`, `charger` |
| `jk_bms_topic` (`jk_topic`) | `jk-bms` | `<prefix>/status`, `<prefix>/binary_sensor/*/state`, `<prefix>/switch/*/state`, `<prefix>/sensor/*/state`, `<prefix>/number/*/state`, `<prefix>/jk_bms` | `<prefix>/command/charging`, `discharging`, `emergency` |

Configure on the Settings page, or via
`POST /mqtt_config?host=...&port=1883&user=...&password=...&topic=<growatt>&growatt_topic=<growatt>&jk_topic=<jk-bms>&use_tls=0`.
`topic` is a legacy alias for `growatt_topic`. Inspect via
`GET /mqtt_status`. `/mqtt` redirects to `/settings`.

`POST /mqtt_config` rejects empty prefixes and Growatt/JK
collisions (the same string for both) with `400 Bad Request`. Bare
defaults (`growatt` / `jk-bms`) are warned, not rejected, because
existing deployments publish under them — two devices using bare
defaults overwrite each other on the broker, so prefer a device-unique
suffix: `mqtt_suggest_unique_prefix()` suggests `growatt-<device_id>`
(or `jk-bms-<device_id>`) when the device_id is set, otherwise
`growatt-<STA MAC hex>` (e.g. `growatt-aabbccddeeff`). `GET /mqtt_status`
returns `default_growatt_topic` / `default_jk_topic` /
`both_default_topics`, `suggested_growatt_topic` /
`suggested_jk_topic`, `default_mqtt_password`, and `warnings`. The
default MQTT password `test1234` (same as the recovery AP password)
is insecure — change it on first setup. Display: the display is
STA-only (no AP fallback, no 30-minute reboot — `wifi_app.c` calls
`esp_wifi_connect()` immediately on disconnect), while the inverter
falls back STA -> AP with 8 retries every 2 s, then reboots after
5 minutes. Persisted in NVS `settings` (`mqtt_topic`, `jk_bms_topic`,
`mqtt_host`, `mqtt_user`, `mqtt_password`, `mqtt_port`, `mqtt_enabled`,
`mqtt_use_tls`).

## Growatt topics

### `<growatt>/status` (plain text, not JSON)

- `"Trying to read MODBUS"` when no poll yet / online is false
- `"Success reading modbus"` when `input_valid` and `modbus_online`

Published on every poll cycle. QoS 1, non-retained.

### `<growatt>/errors` (plain text, retained)

Named Growatt fault and warning text from input 40, 41, and 42.
`None` when no fault or warning is active. The numeric
`growatt/metrics` keys are unchanged.

### `<growatt>/metrics` (JSON, QoS 1, non-retained)

Published on every poll cycle. Keys (in order, from the legacy octal-ip
firmware observed on the wire):

```
System_Status, Vpv1, Ppv1_H, Ppv1_L, Buck1Curr,
OP_Watt_H, OP_Watt_L, OP_VA_H, OP_VA_L,
ACChr_Watt_H, ACChr_Watt_L, ACChr_VA_H, ACChr_VA_L,
Bat_Volt, BatterySOC, Bus_Volt, Grid_Volt, Line_Freq,
OutputVolt, OutputFreq, Ouput_DCV, InvTemp, DcDc_Temp, LoadPercent,
Time_Total_H, Time_Total_L, Buck1_NTC, OP_Curr, Inv_Curr,
AC_InWatt_H, AC_InWatt_L, AC_InVA_H, AC_InVA_L,
FaultBit, WarningBit, FaultValue, WarningValue, ConstantPowerOKFlag,
Epv1_today_H, Epv1_today_L, Epv1_Total_H, Epv1_Total_L,
Eac_chrToday_H, Eac_chrToday_L, Eac_chrTotal_H, Eac_chrTotal_L,
Ebat_dischrToday_H, Ebat_dischrToday_L, Ebat_dischrTotal_H, Ebat_dischrTotal_L,
Eac_dischrToday_H, Eac_dischrToday_L, Eac_dischrTotal_H, Eac_dischrTotal_L,
Eop_dischrToday_H, Eop_dischrToday_L,
ACChrCurr, AC_DisChrWatt_H, AC_DisChrWatt_L, AC_DisChrVA_H, AC_DisChrVA_L,
Bat_DisChrWatt_H, Bat_DisChrWatt_L, Bat_DisChrVA_H, Bat_DisChrVA_L,
Bat_Watt_H, Bat_Watt_L, BatOverCharge, MpptFanSpeed, InvFanSpeed
```

Register mapping (input 0-97):

| Key | Register | Scale |
|---|---|---|
| System_Status | 0 | 0.1 |
| Vpv1 | 1 | 0.1 |
| Ppv1_H / Ppv1_L | 3-4 | pair * 0.1, then L = H * 256 |
| Buck1Curr | 7 | 0.1 |
| OP_Watt_H / OP_Watt_L | 9-10 | pair * 0.1, then L = H * 256 |
| OP_VA_H / OP_VA_L | 11-12 | pair * 0.1, then L = H * 256 |
| ACChr_Watt_H / ACChr_Watt_L | 13-14 | pair * 0.1, then L = H * 256 |
| ACChr_VA_H | 15-16 | pair * 0.1 |
| ACChr_VA_L | 17 | 0.1 (legacy payload, tracks battery voltage * 10) |
| Bat_Volt | 17 | 0.01 |
| BatterySOC | 18 | 1 |
| Bus_Volt | 19 | 0.1 |
| Grid_Volt | 20 | 0.1 |
| Line_Freq | 21 | 0.01 |
| OutputVolt | 22 | 0.1 |
| OutputFreq | 23 | 0.01 |
| Ouput_DCV | 24 | 0.1 |
| InvTemp | 25 | 0.1 |
| DcDc_Temp | 26 | 0.1 |
| LoadPercent | 27 | 0.1 |
| Time_Total_H/L | 30 / 31 | 1 |
| Buck1_NTC | 32 | 0.1 |
| OP_Curr | 34 | 0.1 |
| Inv_Curr | 35 | 0.1 |
| AC_InWatt_H / AC_InWatt_L | 36-37 | pair * 0.1, then L = H * 256 |
| AC_InVA_H / AC_InVA_L | 38-39 | pair * 0.1, then L = H * 256 |
| FaultBit | 40 | 1 (fault code; the legacy key name is unchanged) |
| WarningBit | 41 | 1 |
| FaultValue | 42 | 1 (legacy payload; protocol V0.14 calls this warning bit high) |
| WarningValue | 44 | 1 (legacy payload publishes the DTC here) |
| ConstantPowerOKFlag | 47 | 1 |
| Epv1_today_H/L | 48-49 | H = ((high << 8) \| low) * 0.1, L = low * 25.6 |
| Epv1_Total_H/L | 50-51 | same energy combine |
| Eac_chrToday_H/L | 56-57 | same energy combine |
| Eac_chrTotal_H/L | 58-59 | same energy combine |
| Ebat_dischrToday_H/L | 60-61 | same energy combine |
| Ebat_dischrTotal_H/L | 62-63 | same energy combine |
| Eac_dischrToday_H/L | 64-65 | same energy combine |
| Eac_dischrTotal_H/L | 66-67 | same energy combine |
| Eop_dischrToday_H/L | 85-86 | same energy combine |
| ACChrCurr | 68 | 0.1 |
| AC_DisChrWatt_H/L | 69-70 | pair * 0.1, then L = H * 256 |
| AC_DisChrVA_H / AC_DisChrVA_L | 71-72 | pair * 0.1, then L = H * 256 |
| Bat_DisChrWatt_H/L | 73-74 | pair * 0.1, then L = H * 256 |
| Bat_DisChrVA_H | 75-76 | pair * 0.1 |
| Bat_DisChrVA_L | 77 | 0.1 |
| Bat_Watt_H | 77-78 | signed pair * 0.1 |
| Bat_Watt_L | 77-78 | H * 65536 |
| BatOverCharge | 80 | 0.1 |
| MpptFanSpeed | 81 | 1 |
| InvFanSpeed | 82 | 1 |

**H/L note:** Power `_H` is the 32-bit register pair scaled by 0.1.
Power `_L` is `_H * 256`. `Bat_Watt_L` is `_H * 65536`. Energy `_H`
keeps the old combine `((high << 8) | low) * 0.1`, and energy `_L` is
the low word `* 25.6`. These are the values observed on the previous
device, including the legacy placement of the DTC in `WarningValue`.

### `<growatt>/holding` and `<growatt>/controls`

JSON with `holding_0`, `output_config`, `charge_config`,
`max_charge_current`, `bulk_charge_volt`, `float_charge_volt`,
`battery_type`, and `com_address`. Published on every poll cycle.
The HTTP Controls page uses `/controls.json`, which returns holding 0-112.

## JK-BMS topics (HA-style, retained)

Published from `mqtt_client_publish_jk_bms()` on every poll cycle,
not only when the BMS is online. Online means the last BLE update is
newer than 15 seconds (inverter-side threshold; the display treats JK
data as stale after 60 s — see `display/main/logic.h` `JK_FRESH_MS`).
When the BMS is offline or stale (> 15 s) the firmware publishes
retained state topics instead of suppressing all JK publishes:
`<jk>/status` (`online`/`offline`), `binary_sensor/jk-bms_online_status`
and `binary_sensor/jk-bms_jk_fresh` (`ON`/`OFF`), and the
charging/discharging/balancing and switch states (`OFF`). Sensor,
number, and the legacy `<jk>/jk_bms` JSON are only published when
fresh (< 15 s), so retained sensor values hold their last fresh value
while state topics transition to offline/OFF. 1.3.2-rc1 added the
trend-only estimate topics `sensor/jk-bms_time_to_full/state` and
`sensor/jk-bms_time_to_empty/state` (hours, retained). The legacy
`<jk>/jk_bms` JSON is unchanged. 1.3.2-rc6: `GET /jk_bms` and the web
UI may show provisional hours as soon as a slope exists. 1.3.2-rc9:
MQTT publishes those same `time_to_full_h` / `time_to_empty_h` fields
as `%.2f` whenever JK is fresh (< 15 s), including provisional hours
and `-1` for a direction with no estimate. When JK is fresh but there
is no provisional estimate, both topics publish `-1` / `-1` so
retained MQTT values cannot leave a stale ETA on the display.
`trend_valid` / `estimate_valid` remain the strict confidence flag
(≥10 samples, ≥300 s span, |slope| ≥ 0.1 %/h, fresh) and are not
the MQTT publish gate. 1.3.2-rc10: provisional hours require
`|slope| >= 0.1` %/h; MQTT publishes `-1.00` for non-finite or
`> 1000` h values. Display ETA remains on those MQTT topics;
1.3.2-rc7 view 1 shows the estimate as ETA FULL / ETA EMPTY / ETA,
while views 2/3 keep `soc_sub`. Current source is `1.3.4`.
Prefix is the configurable
`jk_bms_topic` (default `jk-bms`):

| Topic | Payload | Retained |
|---|---|---|
| `<jk>/status` | `online`/`offline` (retained; `offline` when BMS is stale > 15 s) | yes |
| `<jk>/binary_sensor/jk-bms_charging/state` | `ON`/`OFF` | yes |
| `<jk>/binary_sensor/jk-bms_discharging/state` | `ON`/`OFF` | yes |
| `<jk>/binary_sensor/jk-bms_balancing/state` | `ON`/`OFF` | yes |
| `<jk>/binary_sensor/jk-bms_online_status/state` | `ON`/`OFF` (retained; `OFF` when stale > 15 s) | yes |
| `<jk>/binary_sensor/jk-bms_jk_fresh/state` | `ON`/`OFF` (retained; `OFF` when stale > 15 s) | yes |
| `<jk>/binary_sensor/jk-bms_heating/state` | `ON`/`OFF` | yes |
| `<jk>/switch/jk-bms_charging/state`, `discharging`, `balancer`, `emergency`, `heating` | `ON`/`OFF` | yes |
| `<jk>/sensor/jk-bms_state_of_charge/state` | `%.0f` | yes |
| `<jk>/sensor/jk-bms_total_voltage/state` | `%.2f` | yes |
| `<jk>/sensor/jk-bms_current/state` | `%.2f` | yes |
| `<jk>/sensor/jk-bms_power/state` | `%.2f` | yes |
| `<jk>/sensor/jk-bms_charging_power/state` | `%.2f` | yes |
| `<jk>/sensor/jk-bms_discharging_power/state` | `%.2f` | yes |
| `<jk>/sensor/jk-bms_power_tube_temperature/state` | `%.1f` | yes |
| `<jk>/sensor/jk-bms_average_cell_voltage/state` | `%.3f` | yes |
| `<jk>/sensor/jk-bms_delta_cell_voltage/state` | `%.3f` | yes |
| `<jk>/sensor/jk-bms_min_cell_voltage/state`, `max_cell_voltage` | `%.3f` | yes |
| `<jk>/sensor/jk-bms_min_voltage_cell/state`, `max_voltage_cell` | cell index | yes |
| `<jk>/sensor/jk-bms_capacity_remaining/state` | Ah, `%.3f` | yes |
| `<jk>/sensor/jk-bms_total_battery_capacity_setting/state` | Ah | yes |
| `<jk>/sensor/jk-bms_charging_cycles/state` | cycles | yes |
| `<jk>/sensor/jk-bms_total_charging_cycle_capacity/state` | Ah | yes |
| `<jk>/sensor/jk-bms_total_runtime/state` | seconds | yes |
| `<jk>/sensor/jk-bms_balancing_current/state` | `%.2f` | yes |
| `<jk>/sensor/jk-bms_errors_bitmask/state` | errors bitmask | yes |
| `<jk>/sensor/jk-bms_emergency_time_countdown/state` | `0` | yes |
| `<jk>/sensor/jk-bms_heating_current/state` | `%.2f` | yes |
| `<jk>/sensor/jk-bms_errors/state` | Active error names, or `None` | yes |
| `<jk>/sensor/jk-bms_cell_voltage_1..32/state` | `%.3f`, capped by `cell_count` (1..32, `JK_BMS_MAX_CELLS`) | yes |
| `<jk>/sensor/jk-bms_cell_resistance_1..32/state` | `%.3f`, capped by `cell_count` (1..32, `JK_BMS_MAX_CELLS`) | yes |
| `<jk>/sensor/jk-bms_temperature_sensor_1..5/state` | `%.1f` | yes |
| `<jk>/number/jk-bms_cell_count/state` | `%.6f` | yes |
| `<jk>/number/jk-bms_total_battery_capacity/state` | `%.6f` | yes |
| `<jk>/number/jk-bms_max_charge_current/state` | `%.6f` | yes |
| `<jk>/number/jk-bms_max_discharge_current/state` | `%.6f` | yes |
| `<jk>/number/jk-bms_cell_voltage_undervoltage_protection/state` | `%.6f` | yes |
| `<jk>/number/jk-bms_cell_voltage_overvoltage_protection/state` | `%.6f` | yes |
| `<jk>/sensor/jk-bms_time_to_full/state` | hours, `%.2f`, trend-only estimate; published whenever JK is fresh (< 15 s), including provisional hours. `-1.00` when this direction has no estimate. 1.3.2-rc9: MQTT uses the same hour fields as `GET /jk_bms`; `trend_valid` is not the publish gate. 1.3.2-rc10: absurd / non-finite hours publish as `-1.00` | yes |
| `<jk>/sensor/jk-bms_time_to_empty/state` | hours, `%.2f`, trend-only estimate; published whenever JK is fresh (< 15 s), including provisional hours. `-1.00` when this direction has no estimate. 1.3.2-rc9: MQTT uses the same hour fields as `GET /jk_bms`; `trend_valid` is not the publish gate. 1.3.2-rc10: absurd / non-finite hours publish as `-1.00` | yes |
| `<jk>/jk_bms` | Legacy single-JSON (soc, voltage, current, power, mos_temp, errors, charge, discharge, cells) | no |

Per-cell topics are published only for `i <= cell_count`, where
`cell_count` is clamped to `JK_BMS_MAX_CELLS` (32) in
`mqtt_client_publish_jk_bms()` — trailing cells beyond `cell_count`
are not published. When `cell_count` is `0` (unset), no per-cell topics
are published.

**Discovery configs** (`homeassistant/*/config`) are NOT republished by
this firmware — Home Assistant discovery is out of scope; Grafana reads
the state topics above.

## Commands (subscribe)

`MQTT_EVENT_CONNECTED` subscribes at QoS 1 to these exact command topics.
The session counts as connected only after all nine succeed; a failed
subscribe disconnects and schedules a retry.

- `<growatt>/command/polling`
- `<growatt>/command/poll`
- `<growatt>/command/toggle`
- `<growatt>/command/reset`
- `<growatt>/command/output`
- `<growatt>/command/charger`
- `<jk>/command/charging`
- `<jk>/command/discharging`
- `<jk>/command/emergency`

The firmware does not subscribe to `<jk>/#`. Switch state topics report
the BMS enable flags: `charge_enabled`, `discharge_enabled`, and
`emergency_enabled`. Binary sensor charge and discharge topics stay the
MOSFET activity flags.

The payload must be `"<pin> <command>"`. `mqtt_client_handle_command()`
matches the topic exactly:

- `polling` with `start` / `stop`
- `poll` with `now`
- `toggle` with `on` / `off` (holding 0, `0x0000` / `0x0100`)
- `reset` with command `reset` — `esp_restart()`
- `output` with `sbu` / `solar` / `utility` / `sub`, or `0` / `1` / `2` / `3`
  (holding 1, output source priority)
- `charger` with `solar` / `solarutility` / `onlysolar`, or `0` / `1` / `2`
  (holding 2, charger source priority; see below)
- JK `charging`, `discharging`, and `emergency` with `on` / `off`
  (registers `0x1D`, `0x1E`, `0x6B`). The write needs a connected BMS,
  valid settings, and software 11 or newer.

### Source priority commands

`output` and `charger` work the same way. Each queues one holding write
through `inverter_write_holding_async()`:

| Topic | Register | Word or digit |
|---|---|---|
| `<growatt>/command/output` | Holding 1 | `sbu` / `0`, `solar` / `1`, `utility` / `2`, `sub` / `3` |
| `<growatt>/command/charger` | Holding 2 | `solar` / `0` (Solar first), `solarutility` / `1` (Solar and utility), `onlysolar` / `2` (Only solar) |

For example, `"<pin> solarutility"` on `<growatt>/command/charger` writes
1 to holding 2. Both commands are ignored with a log warning when the PIN
is missing or wrong, `ENABLE_WRITE_TEST` is 0, the value is not in the
table, or another inverter write is pending. No reply is published; the
new value appears as `output_config` or `charge_config` in
`<growatt>/holding` after a later holding poll.

`charger` was added in `1.3.4`. Older inverter firmware does not
subscribe to it, so the command has no effect there, although the display
still reports "Command sent" once it is published.

## Implementation

`main/mqtt_client_app.c/.h`: `esp_mqtt_client_init`, `register_event`,
`enqueue`, `subscribe_single`. Client ID `esp32s3-<sta mac>`, MQTT
3.1.0 (`MQTT_PROTOCOL_V_3_1`; the broker at `192.168.8.200` closes the
connection on 3.1.1 / 5.0 and only answers 3.1.0). When `use_tls` is
on, the client verifies the broker with the ESP certificate bundle.
`GET /mqtt_status` returns `use_tls` so the settings checkbox can be
restored. Auto-start on boot if persisted `mqtt_enabled` (see
[architecture.md](architecture.md) and [persistence.md](persistence.md)).
Diagnostics (v1.3.0-rc9): `mqtt_client_service()` logs deferred starts
when polling is paused, clears stuck `s_mqtt_started` while disconnected,
and logs reconnect attempts and `mqtt_client_start()` returns; publish
helpers return `esp_err_t` (`ESP_OK` / `ESP_ERR_INVALID_STATE` / `ESP_FAIL`)
and record `publish_attempts` / `publish_success` / `publish_failed` /
`publish_dropped_disconnected` / `reconnect_attempts` / `disconnects` /
`errors` / `last_connect_ms` / `last_disconnect_ms` / `last_publish_ms` /
`next_retry_ms` / `started` / `pending`, exposed via `GET /mqtt_status`.
Publish helpers hold `mqtt_lock` through `esp_mqtt_client_enqueue()`
so the handle cannot be destroyed during the call (see
[Publishing and locking](#publishing-and-locking)); `mqtt_client_start()` re-checks the
already-connected guard under `mqtt_lock` before `release`/init
(1.3.0-rc9: double-start race). Service skips the start call when Wi-Fi
is not ready and keeps `start_pending` for the next poll. During OTA,
`mqtt_client_pause_polling()` / `mqtt_client_resume_polling()` release
the handle via `mqtt_client_release()`, clear pending/started/reconnect
state, and set `s_mqtt_ota_paused`; `mqtt_client_service()`,
`mqtt_client_start()` and publish helpers are no-ops/refused while
paused (counted as `publish_attempts_during_ota`). `GET /mqtt_status`
exposes `ota_paused`, `last_ota_pause_ms`, `last_ota_resume_ms`, and
`publish_attempts_during_ota`. `mqtt_client_pause_polling()` preserves
`g_state->mqtt_enabled` (unlike `mqtt_client_stop()`).
Failure logs are throttled to 5 s and event handlers log `event_id` and
`error_handle` details. `mqtt_client_wifi_ready()` logs readiness
transitions only, not every poll.

### Publishing and locking

All inverter messages are QoS 1. Publish helpers call
`esp_mqtt_client_enqueue()`; the esp-mqtt worker writes the socket.
`ESP_OK`, `publish_success` and `last_publish_ms` mean **queued, not
acknowledged** by the broker. Queued messages can still be lost: esp-mqtt
drops them after 30 s, and releasing the client (reconnect restart, stop,
reconfigure or OTA) discards the outbox.

- **Outbox:** limited to 4096 bytes (`MQTT_OUTBOX_LIMIT_BYTES`). When a
  message does not fit, the helper releases `mqtt_lock`, waits 20 ms and
  retries.
- **Budget:** `poll_once()` calls `mqtt_client_publish_begin()` to start
  one 6 s budget (`MQTT_PUBLISH_BUDGET_MS`) shared by status, holding and
  JK-BMS messages. It covers waits for `mqtt_lock` and for outbox room.
  Once spent, the remaining messages of that cycle are dropped without
  taking `mqtt_lock` and counted in `publish_failed`; they are not
  carried over. The next poll sends fresh values.
- **Disconnected:** messages are dropped immediately and counted in
  `publish_dropped_disconnected`.
- **Network timeout:** 5 s per socket operation
  (`MQTT_NETWORK_TIMEOUT_MS`). An enqueue already waiting on the esp-mqtt
  API lock is not cut short by the budget, so publishing can overrun it
  by about one such timeout.

Lock order is `mqtt_lock`, then the esp-mqtt API lock. The worker holds
its API lock while running `mqtt_event_handler()`, so the handler and
`mqtt_client_handle_command()` never take `mqtt_lock` or use the shared
client pointer. They use the event's own handle, session copies of the
topic prefixes and flags under the `s_mqtt_state_mux` spinlock.
`mqtt_client_is_connected()` reads only that spinlock, so HTTP status and
health checks do not wait behind a start or publish.

### Panic-flow audit (1.3.0-rc9)

`mqtt_client_service()` previously held `mqtt_state_lock()` through its
diag `ESP_LOGW` and a nested `mqtt_state_lock()` inside the outer lock, and
called `mqtt_client_mark_start_pending()` while the lock was still held.
The nested `portENTER_CRITICAL` + `ESP_LOG` aborted in
`lock_acquire_generic` via `esp_log_va`/`_vfprintf_r` — the `1.3.0-rc6`
panic loop (28 `IllegalInstruction` panics in ~90 s on `.231`). In rc8
the lock is released before any `ESP_LOG`/`syslog_client_*` call and
before `mark_start_pending()`; diag/paused logs snapshot state under a
fresh lock and log after unlock. `mqtt_client_init()` and
`mqtt_client_start()` likewise unlock before logging (snapshot
topic/password and handle/port first); `mqtt_init_mutex()` uses the
lock-free `ESP_EARLY_LOGE` inside `portENTER_CRITICAL`. Every other
`mqtt_state_lock()` / `mqtt_lock()` / `mqtt_stats_lock()` caller was
audited: no `ESP_LOG`/`syslog_client_*` runs while a lock is held, and
`mqtt_client_mark_start_pending()` / `mqtt_client_notify_wifi_ready()`
already unlock before logging. Telemetry publishing waits for `mqtt_lock`
only within its [budget](#publishing-and-locking).

### Display (`display/main/mqtt_mon.c`) — separate client

The display does not use `mqtt_client_app.c`. `display/main/mqtt_mon.c`
runs its own `esp_mqtt_client` with a different configuration and
lifecycle:

- Client ID `lcdmon-<STA MAC>`; MQTT 3.1.1 (`MQTT_PROTOCOL_V_3_1_1`);
  `buffer.size = 8192`, `buffer.out_size = 1024`; TLS (with the ESP
  certificate bundle) only when `mqtt_tls` is set, otherwise plain TCP.
- `subscribe_all()` subscribes to `<growatt>/#` and `<jk>/#` for every
  enabled device (not the exact command topics listed for the inverter
  above, and not `<jk>/#` suppression: the display consumes all topics
  under its configured prefixes). The 1.2.9 dots change touched only
  `display/main/ui*.c` / `ui_common.h` (version) — no MQTT, Wi-Fi, or
  syslog code.
- Ingress is non-blocking: `on_mqtt()` accumulates fragmented `MQTT_EVENT_DATA`
  into static `s_topic[160]` / `s_payload[6144]`, then enqueues the
  complete message via `model_enqueue_topic()` (PSRAM queue, depth 32)
  and returns without taking the model lock or parsing JSON. `net_task`
  (PSRAM stack, 16 KiB) drains the queue with `model_process_queue()`.
  `s_payload` / `s_topic` truncation is handled by truncating lengths,
  not by dropping messages on length mismatch.
- Start is gated on `wifi_app_connected()` in `mqtt_mon_poll()` (500 ms
  cadence). On `esp_mqtt_client_init()` / `esp_mqtt_client_start()`
  failure the client is released and polling backs off 5 s -> 10 s ->
  30 s (capped). `MQTT_EVENT_DISCONNECTED` clears `s_started` and sets
  the same `s_next_retry_ms` to now + 5 s (a fixed disconnect backoff,
  without incrementing the start-failure counter), so the next poll
  does not retry `start_client()` immediately while Wi-Fi is still
  reconnecting. `mqtt_mon_poll()` defers `start_client()` until Wi-Fi
  has been connected for 3 s (`WIFI_STABLE_MS`, tracked from the first
  poll that sees `wifi_app_connected()`), and `reset_start_backoff()`
  clears both backoff and Wi-Fi stability tracking on successful
  start, pause, or apply. `mqtt_mon_pause_polling()` releases the
  client for OTA flash writes; `mqtt_mon_apply()` releases it on
  settings save.
- `esp_mqtt_client_start()` still creates the upstream worker task
  with a plain 6,144-byte internal-DRAM stack (`xTaskCreate` /
  `xTaskCreatePinnedToCore`, no `MALLOC_CAP_SPIRAM`). `display/patches/mqtt_client_psram.patch`
  would move it to PSRAM but is **not applied by default** (no clean
  component override exists for the IDF `mqtt` component in ESP-IDF
  5.5.6; patching `$IDF_PATH` is not reproducible). The LVGL adapter
  task (16 KiB, `stack_in_psram = true`) and `net_task` / httpd task
  are already in PSRAM in `main.c`, which frees internal heap on a
  fresh boot, but intermittent `Error create mqtt task` failures
  with `free_internal` ~743 bytes (vs ~9,000 normally) indicate
  internal-heap fragmentation after repeated start / disconnect
  cycles, not a total-heap exhaustion — `free_heap` (including
  PSRAM) stays high while the largest contiguous internal block
  drops below the 6,144-byte task stack. `mqtt_mon.c` logs
  `free_internal` / `largest_free_internal`
  (`heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)`) / `free_heap`
  before `esp_mqtt_client_init()` / `esp_mqtt_client_start()` and on
  failure for diagnosis, so future captures show whether the largest
  contiguous internal block, not total free, is the constraint.

Reconnect/backoff: the inverter does not rely solely on upstream
auto-reconnect. `MQTT_EVENT_DISCONNECTED` and `MQTT_EVENT_ERROR`,
plus `esp_mqtt_client_init()`/`esp_mqtt_client_start()` failures,
schedule a restart with 5 s -> 10 s -> 30 s backoff, consumed by
`mqtt_client_service()` (called from the polling task). The event
handler does not restart the client; `mqtt_client_start()` releases the
old client before creating a new one. The attempt count resets only when a
session is connected and subscribed, or on `mqtt_client_stop()`,
`mqtt_client_init()` or an OTA pause. Starting the worker does not reset
it, so repeated failed connections reach the 30 s delay. Service leaves a
connecting worker alone for 15 s (`MQTT_CONNECT_GRACE_MS`) before treating
it as stuck. Restart respects `mqtt_enabled`
(client `enabled`) and defers during `polling_is_paused()` (OTA /
`polling_pause()`). Attempts are logged (`MQTT reconnect scheduled
attempt=...` / `MQTT reconnect attempt ...`).

Start gating: `app_main()` marks a start pending only;
`mqtt_client_service()` starts it only when `mqtt_client_wifi_ready()`
is true (STA IP via `IP_EVENT_STA_GOT_IP` or AP fallback). Init/start/stop
are serialized by `s_mqtt_mutex`; the `s_mqtt_state_mux` spinlock protects
the session prefixes and connected flag. `mqtt_client_init()` preserves
`enabled` across re-init; `mqtt_client_mark_start_pending()` /
`mqtt_client_notify_wifi_ready()` set `client->enabled=true` under
`mqtt_lock` when `g_state->mqtt_enabled`, and `mqtt_client_service()`
gates on `g_state->mqtt_enabled || client->enabled`.
