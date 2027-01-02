# Persistence

Settings survive reboot / power loss via NVS.

The error log is stored separately in NVS namespace `errlog`, key `log`.
It keeps the last 5 Growatt and JK-BMS errors with timestamps, and the
last observed error text so a reboot does not record the same active
error again. A new entry is written only when the active error set
changes to a non-empty value. SNTP starts after STA gets an IP, using
`pool.ntp.org` and `time.google.com`. Timestamps stored before the clock
synced are filled when the log is read. The clock is shown in Greece
local time. JK bit 4, battery fully charged, is not recorded as a fault.
The error log is written to NVS only when a new error entry is added.

## Namespace

`settings` (NVS namespace `settings`), opened with
`nvs_open(NS, NVS_READONLY, &handle)` / `NVS_READWRITE`.

## Structure (`settings.h`)

```c
typedef struct {
    char wifi_ssid[64];
    char wifi_password[64];
    int wifi_channel;
    int wifi_max_sta;
    bool wifi_enabled;

    char mqtt_host[64];
    char mqtt_user[32];
    char mqtt_password[64];
    char mqtt_topic[64];       // growatt prefix
    int mqtt_port;
    bool mqtt_enabled;
    bool mqtt_use_tls;

    char jk_bms_mac[18];
    char jk_bms_topic[64];     // jk-bms prefix
    bool jk_bms_enabled;

    bool polling_enabled;
    uint32_t poll_interval_ms;
    char device_id[32];        // header name, empty by default

    bool syslog_enabled;
    char syslog_host[64];
    int syslog_port;
    char syslog_tag[32];
    int syslog_level;          // debug channel, 0..3
    bool syslog_debug_enabled;
    bool syslog_device_enabled;
    int syslog_device_level;   // device channel, 1..3
} persisted_settings_t;
```

The control PIN is stored separately in NVS key `device_pin` and loaded
into `g_state->device_pin`. It is not part of `persisted_settings_t`, and
it is never returned by HTTP JSON.

### Syslog channel keys

These keys in `settings` hold the inverter's
[syslog channel](configuration.md#syslog-channels-inverter) settings.

| Key | Type | Default if missing | Content |
|---|---|---|---|
| `syslog_dbg` | u8 | `1` | `debug` channel on/off |
| `syslog_dev` | u8 | `1` | `device` channel on/off |
| `syslog_dlvl` | i32 | `1` (Info) | `device` channel minimum level, clamped to `1..3` on load |

`syslog_level` (i32, `0..3`) is the `debug` channel level.

### Web UI preferences

Two more keys in `settings` hold the web UI preferences. They are not in
`persisted_settings_t` or `g_state`; only `GET /ui_prefs` and
`POST /ui_prefs` read and write them.

| Key | Type | Default if missing | Content |
|---|---|---|---|
| `ui_favs` | string | empty | Comma-separated favorite control keys, e.g. `i37,bovp` |
| `ui_diag` | u8 | `0` | `1` shows Diagnostics in the menu |

`ui_favs` holds at most 1024 characters and 128 unique keys. Each key is
2-15 characters: a lowercase letter, then lowercase letters, digits or
`-`. A stored list that fails this check is read as empty. See
[Favorites](web-ui.md#favorites) for the key names.

Display settings (`display/main/settings.h`) store the same kinds of
keys in NVS namespace `lcdmon`: `wifi_ssid`/`wifi_pass`,
`mqtt_host`/`mqtt_port`/`mqtt_user`/`mqtt_pass`/`mqtt_tls`, `home_count`,
`syslog_enabled`/`syslog_host`/`syslog_port`/`syslog_tag`/`syslog_level`,
and per-device `dN_name`/`dN_g`/`dN_jk`/`dN_pin`/`dN_en`.

## Load

`settings_load()` runs in `app_state_init()` after defaults are set from
`config.h` / `main.c`, and overwrites defaults with stored values.
Fallbacks: `wifi_channel` -> `AP_CHANNEL`, `wifi_max_sta` -> `AP_MAX_STA`,
`mqtt_port` -> 1883, `mqtt_topic` -> `growatt`, `jk_bms_topic` -> `jk-bms`,
`poll_interval_ms` -> `POLL_INTERVAL_MS`, `polling_enabled` -> true,
`jk_bms_enabled` -> true, `mqtt_enabled` -> false. Missing `device_id`
and `device_pin` stay empty. A missing string key leaves the current
default in place. Bare default topic prefixes (`growatt`/`jk-bms`) and
the default MQTT password `test1234` are logged as warnings on
`settings_load()` (not auto-renamed). Topic prefixes saved via
`POST /mqtt_config` are validated before mutation (empty / Growatt-JK
collisions rejected); `GET /mqtt_status` reports `warnings` and
device-unique `suggested_*` prefixes. Syslog host `logs.arctosweblabs.gr`
is migrated to `10.0.0.2` on load only when the stored value is exactly
the legacy default; custom hosts are untouched.

## Save points

- `settings_save_all()` — full save (debug / manual).
- `settings_save_mqtt()` — on `mqtt_client_start()` / `stop()` and
  `POST /mqtt_config`.
- `settings_save_polling()` — on `polling_start()` / `polling_stop()`.
- `settings_save_jk_bms()` — on JK connect, and on
  `POST /jk_bms_disconnect` which stores `jk_bms_enabled=0`.
- `settings_save_wifi()` — on `POST /wifi_config` (followed by `esp_restart()`).
- `settings_save_device_id()` — on `POST /device_id`. Does not reboot.
- `settings_save_pin()` — on `POST /pin`. Does not reboot.
- `settings_save_syslog()` — on `POST /syslog_config`. No reboot.
- `settings_save_ui_prefs()` — on `POST /ui_prefs`. No reboot. Writes
  only `ui_favs` and `ui_diag`, skips omitted or unchanged values, and
  returns any NVS error to the caller.

The other `settings_save_*()` functions delegate to `settings_save_internal()` (opens,
writes, commits, closes). `settings_load()` is the only reader of
`persisted_settings_t`; `settings_load_ui_prefs()` reads the UI
preferences on each request.

## Boot / panic keys

The inverter stores boot diagnostics in `settings`, separate from
`persisted_settings_t`: `boot_count`, `rollback_count`, `last_running`,
`last_mark_valid`, `health_ok`, `health_reason` and `panic_v1`.
The separate health timestamp key `last_mark_valid_ms` exceeds the
15-character NVS key limit; do not rely on it surviving a reboot.

`panic_v1` is one 152-byte blob containing the count, RTC generation,
PC, SP, core, exception, reason and description. Legacy `last_panic_*`
keys are ignored, not merged: some names (including `last_panic_count`)
exceed the NVS limit, so a partial record is not reliable history.

At boot `boot_diag_init()` validates and caches the blob. A pending
RTC capture is committed against a fixed baseline count plus the RTC
generation, so retrying an interrupted save does not count it twice.
Multiple captures retain only the latest details. A missing blob starts
at zero; a read or validation error does not authorize overwriting it.
`GET /version` and `GET /status.json` read the boot cache, not NVS.
The previous-boot breadcrumb is RTC-only and is not part of the panic
record. See [boot diagnostics](web-ui.md#boot-diagnostics).

## Caveats

- `settings_get_str()` leaves the destination unchanged when the key is missing.
- `nvs_handle_t` is `uint32_t` in ESP-IDF 5.5 — initialize to `0`, not `NULL`.
