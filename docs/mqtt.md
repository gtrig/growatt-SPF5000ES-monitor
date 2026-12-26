# MQTT

Replicates the live broker at **192.168.8.200:1883** so the existing
Grafana dashboard keeps working. Probed 2026-12-24 (paho-mqtt, `#`
subscribe). **Note:** `192.168.8.200` is a historical probe address,
not the default. The inverter's default in `main/state.c` is
`192.168.4.2:1883` (overridden by NVS `mqtt_host`); the display has
no baked-in broker default and uses the shared broker configured
during first setup / `SETUP_MAIN`. All broker addresses are
configurable via `POST /mqtt_config` / `GET /mqtt_status`.

## Configurable topic prefixes (multiple devices)

Every device must be addressable by a different prefix. There are
**two independent prefixes**:

| Setting | Default | Published | Subscribed |
|---|---|---|---|
| `mqtt_topic` (`growatt_topic`) | `growatt` | `<prefix>/status`, `<prefix>/metrics`, `<prefix>/errors`, `<prefix>/holding`, `<prefix>/controls` | `<prefix>/command/polling`, `poll`, `toggle`, `reset`, `output` |
| `jk_bms_topic` (`jk_topic`) | `jk-bms` | `<prefix>/status`, `<prefix>/binary_sensor/*/state`, `<prefix>/switch/*/state`, `<prefix>/sensor/*/state`, `<prefix>/number/*/state`, `<prefix>/jk_bms` | `<prefix>/command/charging`, `discharging`, `emergency` |

Configure on the Settings page, or via `POST /mqtt_config?host=...&port=1883&user=...&password=...&topic=<growatt>&growatt_topic=<growatt>&jk_topic=<jk-bms>&use_tls=0`.
`topic` is a legacy alias for `growatt_topic`. Inspect via `GET /mqtt_status`. `/mqtt` redirects to `/settings`.

**v1.1.7 (P1-5):** `POST /mqtt_config` rejects empty prefixes and Growatt/JK
collisions (the same string for both) with `400 Bad Request`. Bare defaults
(`growatt` / `jk-bms`) are warned, not rejected, because existing .231/.232
deployments publish under them — two devices using bare defaults overwrite
each other on the broker, so prefer a device-unique suffix:
`mqtt_suggest_unique_prefix()` suggests `growatt-<device_id>` (or
`jk-bms-<device_id>`) when the device_id is set, otherwise `growatt-<STA MAC
hex>` (e.g. `growatt-aabbccddeeff`). `GET /mqtt_status` returns
`default_growatt_topic` / `default_jk_topic` / `both_default_topics`,
`suggested_growatt_topic` / `suggested_jk_topic`, `default_mqtt_password`,
and `warnings`. The default MQTT password `test1234` (same as the recovery
AP password) is insecure — change it on first setup. Display: the display is
STA-only (no AP fallback, no 30-minute reboot — `wifi_app.c` calls
`esp_wifi_connect()` immediately on disconnect), while the inverter falls
back STA -> AP with 8 retries every 2 s, then reboots after 5 minutes
(reduced from 30 in v1.1.14; see `AP_STA_RETRY_REBOOT_MS`).
Persisted in NVS `settings` (`mqtt_topic`, `jk_bms_topic`, `mqtt_host`,
`mqtt_user`, `mqtt_password`, `mqtt_port`, `mqtt_enabled`, `mqtt_use_tls`).

## Growatt topics

### `<growatt>/status` (plain text, not JSON)

Observed payloads:

- `"Trying to read MODBUS"` when no poll yet / online is false
- `"Success reading modbus"` when `input_valid` and `modbus_online`

Published on every poll cycle. QoS 0, non-retained.

### `<growatt>/errors` (plain text, retained)

Named Growatt fault and warning text from input 40, 41, and 42. `None` when no fault or warning is active. The numeric `growatt/metrics` keys are unchanged.

### `<growatt>/metrics` (JSON, QoS 0, non-retained)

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
Since P1-3 (v1.1.6), when the BMS is offline or stale (> 15 s) the
firmware publishes retained state topics instead of suppressing all
JK publishes: `<jk>/status` (`online`/`offline`),
`binary_sensor/jk-bms_online_status/state` and
`binary_sensor/jk-bms_jk_fresh/state` (`ON`/`OFF`), and the
charging/discharging/balancing and switch states (`OFF`). Sensor,
number, and the legacy `<jk>/jk_bms` JSON are only published when
fresh (< 15 s), so retained sensor values hold their last fresh value
while state topics transition to offline/OFF.
Prefix is the configurable `jk_bms_topic`
(default `jk-bms`):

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
| `<jk>/jk_bms` | Legacy single-JSON (soc, voltage, current, power, mos_temp, errors, charge, discharge, cells) | no |

Per-cell topics are published only for `i <= cell_count`, where
`cell_count` is clamped to `JK_BMS_MAX_CELLS` (32) in
`mqtt_client_publish_jk_bms()` — trailing cells beyond `cell_count`
are not published. Unset / invalid `cell_count` falls back to 32.

**Discovery configs** (`homeassistant/*/config`) are NOT republished by
this firmware — Home Assistant discovery is out of scope; Grafana reads
the state topics above.

## Commands (subscribe)

`MQTT_EVENT_CONNECTED` subscribes to these exact command topics:

- `<growatt>/command/polling`
- `<growatt>/command/poll`
- `<growatt>/command/toggle`
- `<growatt>/command/reset`
- `<growatt>/command/output`
- `<jk>/command/charging`
- `<jk>/command/discharging`
- `<jk>/command/emergency`

The firmware does not subscribe to `<jk>/#`. Switch state topics report the
BMS enable flags: `charge_enabled`, `discharge_enabled`, and
`emergency_enabled`. Binary sensor charge and discharge topics stay the
MOSFET activity flags.

The payload must be `"<pin> <command>"`. `mqtt_client_handle_command()` matches the topic exactly:

- `polling` with `start` / `stop`
- `poll` with `now`
- `toggle` with `on` / `off` (holding 0, `0x0000` / `0x0100`)
- `reset` with command `reset` — `esp_restart()`
- `output` with `sbu` / `solar` / `utility` / `sub`, or `0` / `1` / `2` / `3`
  (holding 1)
- JK `charging`, `discharging`, and `emergency` with `on` / `off`
  (registers `0x1D`, `0x1E`, `0x6B`). The write needs a connected BMS,
  valid settings, and software 11 or newer.

## Implementation

`main/mqtt_client_app.c/.h`: `esp_mqtt_client_init`, `register_event`,
`publish`, `subscribe_single`. Client ID `esp32s3-<sta mac>`, MQTT 3.1.1.
When `use_tls` is on, the client verifies the broker with the ESP certificate bundle.
`GET /mqtt_status` returns `use_tls` so the settings checkbox can be restored.
Auto-start on boot if persisted `mqtt_enabled` (see
[architecture.md](architecture.md) and [persistence.md](persistence.md)).

**P1-5 (v1.1.7) unique topic prefixes:** `mqtt_client_app.c/.h` adds
`mqtt_prefix_is_bare_default()`, `mqtt_prefixes_collide()`,
`mqtt_validate_topic_prefixes()` (rejects collisions, warns on bare defaults),
`mqtt_suggest_unique_prefix()` (device_id or STA MAC suffix), and
`mqtt_log_topic_prefix_warning()`. `POST /mqtt_config` in `web_ui.c` validates
effective prefixes before mutation; `GET /mqtt_status` exposes the warning
and suggestion fields. The default MQTT password `test1234` is flagged via
`mqtt_password_is_default()` — change it on first setup.

**P1-3 (v1.1.6) explicit reconnect/backoff:** the inverter does not rely
solely on upstream auto-reconnect. `MQTT_EVENT_DISCONNECTED` and
`MQTT_EVENT_ERROR`, plus `esp_mqtt_client_init()`/`esp_mqtt_client_start()`
failures, schedule a restart with 5 s -> 10 s -> 30 s backoff, consumed by
`mqtt_client_service()` (called from the polling task). The event handler
only sets flags; `mqtt_client_start()` releases the old client before
creating a new one. Success, `mqtt_client_stop()`, and
`mqtt_client_init()` clear the backoff. Restart respects `mqtt_enabled`
(client `enabled`) and defers during `polling_is_paused()` (OTA /
`polling_pause()`). Attempts are logged (`MQTT reconnect scheduled
attempt=...` / `MQTT reconnect attempt ...`).

**P1-9 (v1.1.9) MQTT `enabled` gate fix:** `mqtt_client_service()` gated
on `s_mqtt->enabled`, but `mqtt_client_init()` reset `enabled=false` and
cleared the pending flag, and a deferred `mqtt_client_start()` returned
before setting `enabled=true`, so service never started MQTT after a
deferred start and `.231` stayed `connected:false`. v1.1.9 preserves
`enabled` across `init()` like `port`/`use_tls`, makes
`mqtt_client_mark_start_pending()` / `mqtt_client_notify_wifi_ready()`
set `client->enabled=true` under `mqtt_lock` when `g_state->mqtt_enabled`,
sets `enabled=true` explicitly on a deferred `start()`, and gates
`mqtt_client_service()` on `g_state->mqtt_enabled || client->enabled`.
See also the JK-BMS notify timeout in `docs/jk-bms-ble.md` (v1.1.9).

**P1-10 (v1.1.10) first-online publish-burst crash fix:** the first-online
burst (`poll_once()` → `mqtt_client_publish_status()` /
`mqtt_client_publish_holding()` / `mqtt_client_publish_jk_bms()` →
`mqtt_publish_text()` / `mqtt_publish_json_retain()`) raced
`mqtt_client_init()` on three fronts. `mqtt_snapshot_prefix()` now takes
the client and a `jk` flag and reads `jk_topic_base` / `topic_base`
only after acquiring `mqtt_lock` (previously the pointer was evaluated
before the lock, while init held it and memsets the live client).
`handle` and `connected` are now guarded consistently under `mqtt_lock`
in publish helpers, `mqtt_client_release()`, `mqtt_client_start()`,
`mqtt_client_stop()`, `mqtt_client_is_connected()`, and `mqtt_client_service()`;
`MQTT_EVENT_CONNECTED` / `MQTT_EVENT_DISCONNECTED` set `connected` under
the same lock, and `handle` destruction happens under that lock.
`s_mqtt_state_mux` guards only pending/reconnect flags. `mqtt_init_mutex()`
is now atomic under a critical section so `s_mqtt_mutex` is created
exactly once and never re-created from multiple tasks. The 5 s -> 10 s ->
30 s backoff, `ENABLE_WRITE_TEST`, the 15 s watchdog, the JK-BMS notify
timeout, and the v1.1.9 enabled gate are preserved. See
`docs/configuration.md` P1-10.

**P1-8 (v1.1.8) Wi-Fi-gated MQTT start / crash-loop fix:** v1.1.7 started
MQTT in `app_main()` before Wi-Fi STA had an IP; the upstream worker then
failed with `esp-tls: Host is unreachable`, disconnected, and the reconnect
path re-created the client while the worker was still connecting, producing
30 `StoreProhibited` panics in 45 s before `esp_ota_mark_app_valid_cancel_rollback()`
(no rollback). v1.1.8 defers MQTT until Wi-Fi is ready: `app_main()` no
longer calls `mqtt_client_init()`/`mqtt_client_start()` (double-init removed);
it marks a start pending and `mqtt_client_service()` (polling task) starts
it only when `mqtt_client_wifi_ready()` is true (STA IP via
`IP_EVENT_STA_GOT_IP` or AP fallback). `mqtt_client_start()` itself guards
re-entry (already connected) and defers when Wi-Fi is not ready; the Wi-Fi
IP handler only notifies (`mqtt_client_notify_wifi_ready()`). Init/start/stop
are serialized by `s_mqtt_mutex` (also protecting publish topic-prefix
snapshots and the `connected` flag), and `mqtt_client_service()` consumes
pending/reconnect flags under a spinlock. Backoff (5 s -> 10 s -> 30 s),
`ENABLE_WRITE_TEST`, and the 15 s watchdog are unchanged.
