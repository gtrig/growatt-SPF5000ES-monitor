# Persistence

Settings survive reboot / power loss via NVS.

The error log is stored separately in NVS namespace `errlog`, key `log`. It keeps the last 5 Growatt and JK-BMS errors with timestamps, and the last observed error text so a reboot does not record the same active error again. A new entry is written only when the active error set changes to a non-empty value. The clock is set from `pool.ntp.org` and shown in Greece local time.

## Namespace

`settings` (NVS namespace `settings`), opened with
`nvs_open(NS, NVS_READONLY, &handle)` / `NVS_READWRITE`.

## Structure (`settings.h`)

```c
typedef struct {
    char wifi_ssid[64];
    char wifi_password[32];
    int wifi_channel;
    int wifi_max_sta;
    bool wifi_enabled;

    char mqtt_host[64];
    char mqtt_user[32];
    char mqtt_password[32];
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
} persisted_settings_t;
```

## Load

`settings_load()` runs in `app_state_init()` after defaults are set from
`config.h` / `main.c`, and overwrites defaults with stored values.
Fallbacks: `wifi_channel` -> `AP_CHANNEL`, `wifi_max_sta` -> `AP_MAX_STA`,
`mqtt_port` -> 1883, `mqtt_topic` -> `growatt`, `jk_bms_topic` -> `jk-bms`,
`poll_interval_ms` -> `POLL_INTERVAL_MS`, `polling_enabled` -> true,
`jk_bms_enabled` -> true, `mqtt_enabled` -> false. Missing `device_id` stays empty.

## Save points

- `settings_save_all()` — full save (debug / manual).
- `settings_save_mqtt()` — on `mqtt_client_start()` / `stop()` and
  `POST /mqtt_config`.
- `settings_save_polling()` — on `polling_start()` / `polling_stop()`.
- `settings_save_jk_bms()` — on JK connect, and on
  `POST /jk_bms_disconnect` which stores `jk_bms_enabled=0`.
- `settings_save_wifi()` — on `POST /wifi_config` (followed by `esp_restart()`).
- `settings_save_device_id()` — on `POST /device_id`. Does not reboot.

All `settings_save_*()` delegate to `settings_save_internal()` (opens,
writes, commits, closes). `settings_load()` is the only reader.

## Caveats

- `settings_get_str()` clears the destination if the key is missing, so
  defaults are re-applied by the fallback checks in `settings_load()`.
- `nvs_handle_t` is `uint32_t` in ESP-IDF 5.5 — initialize to `0`, not `NULL`.
