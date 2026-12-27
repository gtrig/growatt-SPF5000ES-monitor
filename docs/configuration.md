# Configuration

## `main/config.h`

| Define | Default | Meaning |
|---|---|---|
| `AP_SSID` | `ESPGrowatt-Test` | SoftAP SSID (fallback if persisted empty) |
| `AP_PASSWORD` | `test1234` | SoftAP password — **insecure default**. Change on first setup; do not change it without hardware testing (it is the recovery-AP fallback, not the device PIN) |
| `AP_CHANNEL` | 1 | AP channel |
| `AP_MAX_STA` | 4 | Max AP stations |
| `MODBUS_UART_NUM` | `UART_NUM_1` | UART1 |
| `MODBUS_TX_GPIO` / `MODBUS_RX_GPIO` | 17 / 18 | UART1 TX/RX |
| `MODBUS_SWAP_TX_RX` | 1 | Swap TX/RX in software (TTL side only) |
| `MODBUS_BAUD_RATE` | 9600 | Baud |
| `MODBUS_SLAVE_ID` | 1 | Slave ID |
| `MODBUS_RESPONSE_TIMEOUT_MS` | 1000 | Response timeout |
| `MIN_COMMAND_GAP_MS` | 900 | Minimum gap between commands |
| `POLL_INTERVAL_MS` | 5000 | Default poll interval (persisted via `poll_interval_ms`) |
| `ENABLE_WRITE_TEST` | 1 | Enforced (v1.1.2, P0-4), enabled in v1.1.13: holding writes are blocked unless `ENABLE_WRITE_TEST=1`. `inverter_write_holding()` / `inverter_write_holding_async()` in `main/state.c`, the MQTT `command/toggle` / `command/output` paths in `main/mqtt_client_app.c`, and `modbus_write_*()` / `modbus_set_*()` helpers in `main/growatt_modbus.c` return / block with a clear log when 0. When 1 (current default), writes are allowed; HTTP writes still require the device PIN and MQTT writes still require a PIN token. |
| `WEB_PORT` | 80 | HTTP port |
| `FAILSAFE_OUTPUT` | 1 | Wi-Fi failsafe (v1.1.14): when 1, a Wi-Fi STA failure transition (first disconnect consumed by `wifi_monitor_task()` or retries exhausted in `wifi_fallback_to_ap()`) auto-re-enables the output via `wifi_failsafe_reenable_output()` when `holding_valid` and `holding[0] == 0x0100`, polling is enabled, and not paused (OTA). It queues `inverter_write_holding_async(0, 0x0000)`, guards against a pending write via `write_is_pending()`, and throttles to one attempt per 30 s. When 0, Wi-Fi failure only falls back to the recovery AP / reboots on the 5-minute timer without touching `holding[0]`. The AP retry timer is independent of this flag. Not triggered by MQTT/HTTP toggle requests. |
| `AP_STA_RETRY_REBOOT_MS` | 300000 | If a configured home Wi-Fi join fails and the recovery AP starts, reboot after 5 minutes so the next boot can try that network again (reduced from 30 minutes in v1.1.14). Intentional AP mode with no STA config does not reboot. |
| `STA_RECONNECT_MAX` | 8 | Retry STA this many times on the first join, and after a later disconnect, before the recovery AP |
| `STA_RECONNECT_GAP_MS` | 2000 | Delay between STA reconnect attempts |
| `ESPGROWATT_VERSION` | `1.2.8` | UI version shown on the right side of the header menu (all six pages) |
| `SYSLOG_ENABLED` | 1 | Compile-time syslog enablement (v1.2.0, inverter `main/config.h`). When 0, `syslog_client.c` is a no-op and its task is not created. Runtime flag `syslog_enabled` (default true) in NVS `settings` overrides it. See [syslog](#syslog) below. |
| `SYSLOG_DEFAULT_HOST` / `SYSLOG_DEFAULT_PORT` / `SYSLOG_DEFAULT_TAG` / `SYSLOG_DEFAULT_LEVEL` | `10.0.0.2` / 5514 / `ESPGrowatt` / 1 (INFO) | Syslog defaults used when NVS has no stored value. UDP only, no TLS/auth. INFO and above forwarded by default in v1.2.1 (unchanged in v1.2.2, v1.2.3, v1.2.4, v1.2.5, v1.2.6, v1.2.7, and v1.2.8 — v1.2.7 only adds a Web UI Syslog card on Settings, v1.2.8 fixes the syslog stack overflow, defaults unchanged); DEBUG (0) via `POST /syslog_config?level=0`. v1.2.2 changes the default host from `logs.arctosweblabs.gr` to `10.0.0.2` and migrates a stored legacy default host on first boot after the update. v1.2.3 fixes the RFC 5424 severity/priority mapping (see [syslog](#syslog) below). v1.2.4 fixes the `syslog_scrub()` infinite loop in both projects and guards the inverter `settings_load()` migration with the app_state mutex (see [syslog](#syslog) below). v1.2.5 adds Structured Data (real Proc ID, monotonic `MSG-%06lu` Msg ID, `[syslog@32473 ...]` element) to both syslog clients (see [syslog](#syslog) below). |

## `sdkconfig.defaults`

- Custom dual-OTA partition table (`partitions.csv`): `ota_0` / `ota_1`,
  each `0x300000` (3 MB). Device flash is **8 MB** (`CONFIG_ESPTOOLPY_FLASHSIZE_8MB=y`
  in `sdkconfig.defaults`). Bootloader rollback is enabled.
- NimBLE: `CONFIG_BT_ENABLED=y`, `CONFIG_BTDM_CTRL_MODE_BLE_ONLY=y`,
  `CONFIG_BT_BLUEDROID_ENABLED=n`, `CONFIG_BT_NIMBLE_ENABLED=y`.
- LVGL (display only): `CONFIG_LV_MEM_SIZE=65536` (64 KiB) is the
  implicit ESP-IDF/LVGL default — not set in `display/sdkconfig.defaults`.
  See `display/README.md` "LVGL memory pool" for the evaluation: screens
  are rebuilt with `lv_obj_clean()`, no out-of-memory observed, and no
  raise is justified. A future raise must be set explicitly in
  `display/sdkconfig.defaults` and bump `DISPLAY_VERSION`.
- `main/CMakeLists.txt` (`idf_component_register`): sources are
  `main.c`, `growatt_modbus.c`, `growatt_decode.c`, `state.c`, `web_ui.c`,
  `tcp_debug.c`, `jk_bms_ble.c`, `mqtt_client_app.c`, `settings.c`,
  `wifi_scan.c`, `error_log.c`, `syslog_client.c`, `ota_finalize.c`;
  embedded web assets `web/app.css` and `web/app.js`; `REQUIRES` `esp_wifi`,
  `esp_http_server`, `esp_netif`, `esp_driver_uart`, `nvs_flash`,
  `esp_system`, `esp_common`, `freertos`, `app_update`, `esp_partition`,
  `bt`, `mqtt`, `mbedtls`. `ota_finalize.c` / `ota_finalize.h` (v1.2.6)
  run `esp_ota_begin()`, `esp_ota_end()`, and `esp_ota_set_boot_partition()`
  from a 16 KiB internal-DRAM task created early in `app_main()` before
  `web_ui_init()` (blocking, 30 s timeout, abort on timeout); `esp_ota_write()`
  stays on the httpd task. `web_ui_init()` sets only `stack_size = 32768`
  (internal DRAM) and does **not** set `MALLOC_CAP_SPIRAM` — unlike the
  display httpd task — so the finalizer is required for the inverter.
- `display/main/CMakeLists.txt` (`idf_component_register`): sources are
  `main.c`, `settings.c`, `wifi_app.c`, `mqtt_mon.c`, `model.c`, `logic.c`,
  `ui.c`, `ui_common.c`, `ui_state.c`, `ui_flow.c`, `ui_home.c`,
  `ui_device.c`, `ui_setup.c`, `ota_http.c`, `ota_finalize.c`,
  `syslog_client.c`; `REQUIRES`
  `nvs_flash`, `esp_wifi`, `esp_netif`, `esp_event`, `mqtt`, `json`,
  `mbedtls`, `waveshare_rgb_lcd_port`, `esp_lvgl_adapter`, `lvgl`,
  `esp_http_server`, `esp_partition`, `app_update`, `esp_system`.

## P0-5 task watchdog (v1.1.3, inverter only)

`watchdog_init()` in `main/main.c` initializes the ESP task watchdog
with a 15 s timeout (`WATCHDOG_TIMEOUT_MS`), subscribes idle tasks on
both cores (`idle_core_mask=0x3`), and triggers a panic on timeout.
A dedicated high-priority `watchdog_heartbeat_task` (priority 11,
above `polling_task`/`tcp_debug_task` at 10) adds itself via
`esp_task_wdt_add()` and calls `esp_task_wdt_reset()` every 1000 ms.
The watchdog is fed only from this task — never from `polling_task`,
the httpd task, or other tasks that may block. `sdkconfig.defaults`
sets `CONFIG_ESP_TASK_WDT_EN=y` and `CONFIG_ESP_TASK_WDT_INIT=n` so
the manual init is the sole startup init (runtime timeout/panic are
set in `watchdog_init()`; `CONFIG_ESP_TASK_WDT_PANIC` /
`CONFIG_ESP_TASK_WDT_TIMEOUT_S` depend on `CONFIG_ESP_TASK_WDT_INIT`). If `esp_task_wdt_init()`
returns `ESP_ERR_INVALID_STATE` (already initialized), the code
reconfigures to the 15 s / panic behaviour instead of failing.

## P0-4 write-test enforcement (v1.1.2, inverter only)

`ENABLE_WRITE_TEST` is now enforced. `inverter_write_holding()` /
`inverter_write_holding_async()` in `main/state.c` and the MQTT
`command/toggle` / `command/output` paths in `main/mqtt_client_app.c` check
`ENABLE_WRITE_TEST`; when 0, writes are blocked and logged clearly, and
when 1 they are allowed (PIN still required for HTTP, PIN token still
required for MQTT). `modbus_write_single_register()`,
`modbus_write_holding_register()`, `modbus_write_multiple_registers()`, and
all `modbus_set_*()` helpers in `main/growatt_modbus.c` also return
`MB_ERR_INVALID_PARAMS` when `ENABLE_WRITE_TEST` is 0. Writes are blocked
unless `ENABLE_WRITE_TEST=1`. This is an inverter-only change — it does not
touch the display firmware.

In v1.1.13, `ENABLE_WRITE_TEST` is set to `1` in `main/config.h` and
`ESPGROWATT_VERSION` is bumped to `1.1.13` (all six page footers in
`main/web_ui.c` stamped). The guards above are unchanged; writes are now
allowed through `POST /toggle` / `POST /write` (device PIN required, polling
enabled) and MQTT `command/toggle` / `command/output` (PIN token required).
This is an inverter-only change — it does not touch the display firmware.

## Wi-Fi failsafe and 5-minute AP retry (v1.1.14, inverter only)

`AP_STA_RETRY_REBOOT_MS` is reduced from 30 minutes (1800000 ms) to 5 minutes
(300000 ms) in v1.1.14. The recovery-AP reboot timer applies regardless of
`FAILSAFE_OUTPUT`.

`FAILSAFE_OUTPUT` (default `1` in `main/config.h`) gates a new
`wifi_failsafe_reenable_output()` helper in `main/main.c`. It is called only
on a Wi-Fi STA failure transition: when `wifi_monitor_task()` consumes the
first disconnect and when retries are exhausted in `wifi_fallback_to_ap()`.
It never runs on every poll, never during OTA (`polling_is_paused()`), and
never when Wi-Fi is still connected (`wifi_sta_connected`). It reads
`g_state` under `app_state_take_lock()` and acts only if `holding_valid`
is true and `holding[0] == 0x0100` (output disabled) and `polling_is_enabled()`.
It queues `inverter_write_holding_async(0, 0x0000)` (not the blocking
`inverter_write_holding()`), checks `write_is_pending()` under the write
lock, and throttles to one attempt per 30 s via `s_last_failsafe_ms`. When
`FAILSAFE_OUTPUT` is 0, the helper returns immediately and no write is
queued. `ESPGROWATT_VERSION` is bumped to `1.1.14` and all six page
footers in `main/web_ui.c` are stamped. The failsafe is not triggered by
MQTT/HTTP toggle requests and does not touch JK-BMS.

## P0-3 safety fixes (v1.1.1, inverter only)

`modbus_transaction()` in `main/growatt_modbus.c` validates `client`/`out`
and `count` (1..48) and checks `byte_count == count*2` (and `<= 96`) before
reading into `data[96]`/`full_response[3+96+2]`; `append_raw()` only counts
a byte when the whole `"%02x "` entry was written, and `format_hex()` guards
`out_size < 4`. `url_decode_inplace()` in `main/web_ui.c` only reads `r[1]`/
`r[2]` when both exist, so a trailing `%` is left untouched. The OTA
handler's dead `received != expected` check was removed, and `esp_ota_end()`
failure does not call `esp_ota_abort()` again (the handle is already freed).
This is an inverter-only fix — it does not touch the display firmware.

## P1-1 Modbus write echo / global gap / partial-chunk staleness (v1.1.4, inverter only)

`modbus_write_single_register()` in `main/growatt_modbus.c` now uses a
byte-by-byte `read_write_response_scan()` with the same header-scan /
TX-echo discard protection as reads (`modbus_transaction()`): stray bytes
are discarded, the first complete matching frame is treated as TX echo
and discarded, and the second matching frame is validated (slave,
function, address, value, CRC) before `MB_OK` is returned. Exception
replies (`0x86`) are reported as `MB_ERR_EXCEPTION`. The global
`MIN_COMMAND_GAP_MS` (900 ms) gap is enforced by `modbus_wait_for_gap()`
/ `modbus_record_request()` in the Modbus layer, tracked in
`modbus_client_t.last_request_tick` on every TX (reads, writes, raw
captures), so the first read, reads after a write, and writes after a read
wait for the gap. `poll_once()` in `main/main.c` no longer uses a local
`last_request_ms` / `wait_for_gap()` — it calls `modbus_wait_for_gap()`
before each chunk. `inverter_write_service()` in `main/state.c` calls
`modbus_wait_for_gap()` instead of an unconditional 900 ms delay.
`modbus_write_multiple_registers()` no longer delays 200 ms between
sequential single writes; each single write enforces the 900 ms gap itself.
On any chunk failure in `poll_once()`, `poll_chunk_failed()` clears
`input_valid`/`holding_valid`, sets `modbus_online` false, records
`last_error`, and increments `failure_count` (for input 45-89, input 90-97,
holding 0-44, holding 45-89, and holding 90-112, not just the first chunk).
This is an inverter-only change — it does not touch the display firmware
or `DISPLAY_VERSION`.

## P1-2 Locking of `g_state` / `s_write_*` and display `s_cfg` (v1.1.5 inverter, v1.1.14 display)

Inverter: httpd handlers in `main/web_ui.c` (`wifi_config`, `mqtt_config`,
`device_id`, `mqtt_status`, `poll_interval`, `jk_bms_connect`/`scan_connect`,
`jk_bms_scan`, `jk_config`, `write_holding_setting`, `toggle`,
`holding_write_allowed`, redirect handlers) take `app_state_take_lock()` /
`app_state_give_lock()` around direct `g_state` reads/writes and release
before calling `settings_save_*()` or `mqtt_client_init()`/`start()`/`stop()`.
`settings_save_*()` in `main/settings.c` snapshots `g_state` under the same
lock (checking the mutex creation, and holding the lock only for the snapshot)
before writing NVS, so saves never clobber a live handler update. `device_pin_store()`
and `device_pin_is_set()`/`device_pin_matches()` and `polling_start()`/
`polling_stop()` also take the lock. `mqtt_client_init()` in
`main/mqtt_client_app.c` reads `g_state` under the lock and
`mqtt_client_start()`/`stop()` set `mqtt_enabled` under the lock. In
`main/state.c`, `s_write_pending`/`s_write_done`/`s_write_async` are only
read/written under `s_write_mutex` (single lock via `write_lock()` /
`write_unlock()` / `write_is_pending()` / `write_is_done()`), with the Modbus
write done outside the lock; `xSemaphoreCreateMutex()` returns are checked in
`app_state_init()` and logged if NULL. Display: `settings.c` creates a
settings mutex in `settings_init()` (checked), `settings_save()` snapshots
`s_cfg` under the mutex and releases before NVS I/O, `settings_set_home_count()`
locks around its update, and `ui_setup.c` guards `entry_done()`, `join_wifi()`,
`save_broker()`, `toggle_tls()`, `save_device()`, and `delete_device()` writes
with the same lock. `settings_get()` remains a raw pointer, but only the LVGL
task may mutate it; non-LVGL readers use a snapshot under the lock and
`load_str()` now truncates stored strings into a scratch buffer (mirroring
`main/settings.c`) instead of silently dropping oversized values.
This is a both-projects change — `ESPGROWATT_VERSION` and `DISPLAY_VERSION`
are both bumped.

## P1-3 MQTT reconnect/backoff and offline JK state (v1.1.6, inverter only)

`main/mqtt_client_app.c` now schedules an explicit MQTT restart with
5 s -> 10 s -> 30 s backoff (mirroring display `mqtt_mon.c`) on
`MQTT_EVENT_DISCONNECTED`, `MQTT_EVENT_ERROR`, and
`esp_mqtt_client_init()`/`esp_mqtt_client_start()` failures. The event
handler only sets flags; `mqtt_client_service()` consumes the backoff
and calls `mqtt_client_start()`, which releases the old client first.
Success, `mqtt_client_stop()`, and `mqtt_client_init()` clear the
backoff. Restart respects `mqtt_enabled` (client `enabled`) and defers
during `polling_is_paused()` (OTA / `polling_pause()`). `polling_is_paused()`
is added to `main/state.c`/`main/state.h`. `mqtt_client_publish_jk_bms()`
no longer returns early when the BMS is offline: it always publishes
retained `status` (`online`/`offline`), `binary_sensor/jk-bms_online_status`
and `binary_sensor/jk-bms_jk_fresh` (`ON`/`OFF`), charging/discharging/
balancing and switch states (`OFF` when stale > 15 s), and only publishes
sensor/number/legacy topics when fresh. This is an inverter-only change —
it does not touch the display firmware or `DISPLAY_VERSION`.

## P1-9 JK-BMS notify timeout / MQTT enabled gate (v1.1.9, inverter only)

`jk_bms_ble_task()` in `main/jk_bms_ble.c` now terminates a connection
that never reaches notify readiness: if `connected && !s_notify_ready`
for > `JK_NOTIFY_TIMEOUT_MS` (10 s, tracked from `s_connected_at_ms`
set on `BLE_GAP_EVENT_CONNECT`), it logs the service/characteristic/
descriptor/CCCD failure state (write/notify handles, `s_dsc_started`)
and calls `ble_gap_terminate()` to rescan, instead of looping forever
connected with no handshake. Handshake (`0x96` settings / `0x97` device
info) retries go up to `JK_HANDSHAKE_MAX_TRIES` (5) every
`JK_HANDSHAKE_RETRY_MS` (15 s), giving up after `JK_HANDSHAKE_GIVE_UP_MS`
(60 s), with each attempt logged and frame CRC mismatches logged with
computed/expected values and frame type. In `main/mqtt_client_app.c`,
`mqtt_client_init()` now preserves `enabled` across re-init like
`port`/`use_tls`, `mqtt_client_mark_start_pending()` /
`mqtt_client_notify_wifi_ready()` set `client->enabled=true` under
`mqtt_lock` when `g_state->mqtt_enabled`, a deferred `mqtt_client_start()`
sets `enabled=true` explicitly, and `mqtt_client_service()` gates on
`g_state->mqtt_enabled || client->enabled`. This fixes the `.231`
stuck state (MQTT `connected:false`, JK-BMS `connected:true /
online:false / cell_count:0 / settings_valid:false`) after v1.1.8's
Wi-Fi deferral. This is an inverter-only change — it does not touch the
display firmware or `DISPLAY_VERSION`.

## P1-10 First-online MQTT publish-burst crash fix (v1.1.10, inverter only)

`main/mqtt_client_app.c` had three races that crashed on the first-online
MQTT publish burst (`poll_once()` → `mqtt_client_publish_*()` →
`mqtt_publish_text()` / `mqtt_publish_json_retain()`):

1. `mqtt_snapshot_prefix()` evaluated `client->jk_topic_base` /
   `client->topic_base` **before** `mqtt_lock()`, while
   `mqtt_client_init()` holds the lock and calls `mqtt_client_release()`
   plus `memset(client, 0)`. Publish could race init between pointer
   evaluation and lock acquisition. The helper now takes the client and
   a `bool jk` flag and reads `jk_topic_base` / `topic_base` only after
   acquiring `mqtt_lock`.
2. `handle` / `connected` were checked under `mqtt_lock` in publish
   helpers, but `connected` was set/cleared under `s_mqtt_state_mux` in
   `MQTT_EVENT_CONNECTED` / `MQTT_EVENT_DISCONNECTED`, `mqtt_client_release()`,
   and `mqtt_client_start()`. `handle` was destroyed outside the state
   spinlock, protected only by the caller's `mqtt_lock`. `connected` and
   `handle` are now both guarded by the same `mqtt_lock` in publish
   helpers, `mqtt_client_release()` (caller holds the lock), `mqtt_client_start()`,
   `mqtt_client_stop()`, `mqtt_client_is_connected()`, and `mqtt_client_service()`.
   `s_mqtt_state_mux` now guards only pending/reconnect flags.
3. `mqtt_init_mutex()` was not atomic: two tasks could both see a NULL
   `s_mqtt_mutex`, both create a semaphore, and the second overwrites
   the first without freeing it, losing mutual exclusion. The creation
   is now guarded by a critical section (`s_mqtt_init_mux`), so the
   mutex is created exactly once and never re-created from multiple tasks.
   `mqtt_client_init()` / `mqtt_client_start()` / `mqtt_client_stop()`
   are serialized by `s_mqtt_mutex` as before; the 5 s → 10 s → 30 s
   reconnect backoff, `ENABLE_WRITE_TEST`, the 15 s watchdog, the JK-BMS
   notify timeout, and the v1.1.9 MQTT enabled gate are preserved.
This is an inverter-only change — it does not touch the display firmware
or `DISPLAY_VERSION`.

## P1-8 Wi-Fi-gated MQTT start / crash-loop fix (v1.1.8, inverter only)

v1.1.7 started MQTT in `app_main()` before Wi-Fi STA had an IP; the upstream
worker failed with `esp-tls: Host is unreachable`, disconnected, and the
reconnect path re-created the client while the worker was still connecting,
producing 30 `StoreProhibited` panics in 45 s before
`esp_ota_mark_app_valid_cancel_rollback()` (no rollback). v1.1.8 defers
MQTT until Wi-Fi is ready: `app_main()` no longer calls
`mqtt_client_init()`/`mqtt_client_start()` (double-init removed); it marks a
start pending and `mqtt_client_service()` (polling task) starts it only when
`mqtt_client_wifi_ready()` is true (STA IP via `IP_EVENT_STA_GOT_IP` or AP
fallback). `mqtt_client_start()` guards re-entry (already connected) and
defers when Wi-Fi is not ready; the Wi-Fi IP handler only notifies
(`mqtt_client_notify_wifi_ready()`). Init/start/stop are serialized by
`s_mqtt_mutex` (also protecting publish topic-prefix snapshots and the
`connected` flag), and `mqtt_client_service()` consumes pending/reconnect
flags under a spinlock. Backoff (5 s -> 10 s -> 30 s), `ENABLE_WRITE_TEST`,
and the 15 s watchdog are unchanged. This is an inverter-only change — it
does not touch the display firmware or `DISPLAY_VERSION`.

## P1-5 Unique MQTT topic prefixes, display STA-only Wi-Fi, default credentials (v1.1.7, inverter only)

Inverter: `POST /mqtt_config` now validates the effective
`growatt_topic`/`jk_topic` prefixes before any mutation. Empty prefixes and
a Growatt/JK collision (the same string for both) are rejected with
`400 Bad Request`. Bare defaults (`growatt` / `jk-bms`) are **warned**, not
rejected — they are kept for backward compatibility with existing
.231/.232 deployments, so no existing subscriber is broken silently.
`mqtt_log_topic_prefix_warning()` logs the warning on `mqtt_client_init()`,
`settings_load()`, and `POST /mqtt_config`, and `GET /mqtt_status` returns
`default_growatt_topic`, `default_jk_topic`, `both_default_topics`,
`suggested_growatt_topic`, `suggested_jk_topic`, `default_mqtt_password`,
and `warnings`. The suggestion is device-unique: `mqtt_suggest_unique_prefix()`
uses `growatt-<device_id>` (or `jk-bms-<device_id>`) when the device_id is set
and alphanumeric, otherwise `growatt-<STA MAC hex>` (e.g. `growatt-aabbccddeeff`).
The default MQTT password `test1234` is flagged, not removed, on first
setup: `mqtt_password_is_default()` logs a warning when it is loaded or set,
and `GET /mqtt_status` reports `default_mqtt_password`. Change it (and the
inverter recovery-AP password `AP_PASSWORD=test1234`) on first setup; do not
change `AP_PASSWORD` without hardware testing. Display: the display is
**STA-only** — no AP fallback, no 30-minute reboot; on `WIFI_EVENT_STA_DISCONNECTED`
`wifi_app.c` calls `esp_wifi_connect()` immediately (no retry counter or
gap). The inverter fallback is STA -> AP with `STA_RECONNECT_MAX=8` retries
every `STA_RECONNECT_GAP_MS=2000 ms`, then a reboot after
`AP_STA_RETRY_REBOOT_MS=300000 ms` (5 min, reduced from 30 min in v1.1.14).
This is an inverter-only version bump — `DISPLAY_VERSION` stays `1.1.15`.

## Syslog (v1.2.5, both projects)

`SYSLOG_ENABLED` is compile-time (1, `main/config.h` / `display/main/ui_common.h`;
display `sdkconfig.defaults` only documents it — there is no Kconfig option).
When 0, `syslog_client.c` is a no-op and its task is not created. Runtime
config is persisted in NVS: inverter namespace `settings` keys
`syslog_enabled` (default true), `syslog_host` (`10.0.0.2` in v1.2.2;
`logs.arctosweblabs.gr` was the pre-v1.2.2 default),
`syslog_port` (5514), `syslog_tag` (`ESPGrowatt` / `ESPGrowattDisplay`),
`syslog_level` (default INFO=1 in v1.2.1, unchanged in v1.2.2, v1.2.3, v1.2.4,
v1.2.5, v1.2.6, v1.2.7, and v1.2.8 — the v1.2.7 Settings Syslog card only
reads/writes these keys through the existing `POST /syslog_config` /
`GET /syslog_status` endpoints; v1.2.8 only fixes the syslog stack overflow). The display stores the same keys in `lcdmon`. In v1.2.2,
`settings_load()` (inverter) and `settings_init()` (display) migrate a stored
host that is exactly `SYSLOG_LEGACY_DEFAULT_HOST` (`logs.arctosweblabs.gr`)
to `SYSLOG_DEFAULT_HOST` (`10.0.0.2`) on first boot after the update and
persist it via `settings_save_syslog()` / `settings_save()`; custom user-set
hosts are untouched. The change takes effect without a `POST /syslog_config`
on already-flashed devices. In v1.2.4 the inverter moves `s_state.mutex`
creation before `settings_load()` and guards the migration persist with
`app_state_mutex_created()` (mirroring the display's `settings_init()`
mutex-first ordering); the v1.2.2 migration behaviour for custom hosts is
unchanged.

Delivery: UDP only, RFC 5424
`<priority>1 <ISO8601> <MAC-hex hostname> <tag> <procId> <msgId> <structuredData> <msg>`
(facility 1, version 1). In v1.2.3, the priority is computed in
`syslog_client_log_v()` from the level as `(1 << 3) + severity`: DEBUG ->
`<15>1` (severity 7), INFO -> `<14>1` (severity 6), WARN -> `<12>1` (severity
4), ERROR -> `<11>1` (severity 3); unknown levels default to WARN (`<12>1`).
Before v1.2.3 the record was hardcoded as `<10>1` (facility 1, severity 2 /
`critical`) for every message. The level filter, drop-oldest queue
behaviour, and `syslog_client_get_config()` are unchanged in v1.2.3 and
v1.2.4.

Structured Data (v1.2.5): `syslog_client_log_v()` now emits a real Proc ID
(last two MAC bytes as 4 hex digits, e.g. `d34e`; never `-`, fallback `0000`
if the MAC cannot be read), a monotonic Msg ID (`MSG-%06lu`, incremented
under the queue lock), and one Structured Data element before the MSG:
`[syslog@32473 level="info" tag="ESPGrowatt" host="10.0.0.2" port="5514"]`
(and `tag="ESPGrowattDisplay"` on the display). The `level` value is a
human-readable name (`debug`/`info`/`warn`/`error`), `host`/`port` come
from the effective syslog config, and `"`/`\`/`]` in values are escaped per
RFC 5424 (`syslog_escape_sd()`). Example:
`<14>1 2026-12-27T08:40:49Z aabbccddeeff ESPGrowatt d34e MSG-000001
[syslog@32473 level="info" tag="ESPGrowatt" host="10.0.0.2" port="5514"]
Hello, world`. The pre-v1.2.5 form emitted `- - -` (no Structured Data), so
Sloggo stored `procId`/`msgId` as `-` and `structuredData` as `-`. The 1.2.6
build fix (applied in both `main/syslog_client.c` and
`display/main/syslog_client.c`) raised the `sd` work buffer 192 → 512 B
and changed `MSG-%06u` → `MSG-%06lu` (matching the `uint32_t`
`s_msg_id`); the queue entry was not grown and remains 256 B
(`SYSLOG_QUEUE_LEN 256`). v1.2.8 removes the stack-local `record[2048]`: `syslog_client_log_v()`
no longer allocates `record[2048]`, `sd[512]`, or `msg[352]` (or the other
`ts`/`hostname`/`tag`/`host`/`tag_esc`/`host_esc`/`proc_id`/`msg_id` buffers)
on the caller stack. The buffers are allocated once in
`syslog_client_init()` via `syslog_alloc_work_buffers()` with
`heap_caps_malloc()` (PSRAM, `MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT`, matching
the queue allocation) and reused under `syslog_lock_queue()`; the record is
written directly into the 256-byte queue entry via
`snprintf(s_queue[s_queue_tail], SYSLOG_QUEUE_LEN, ...)` with explicit
truncation handling (negative return → empty entry; `written >= SYSLOG_QUEUE_LEN`
→ enforce NUL termination at the last byte). The 256-byte queue entry is the
destination — it is not grown to 2048. `s_work_msg` is `SYSLOG_QUEUE_LEN - 160`
(96 B) and `s_work_sd` is 512 B. No `CONFIG_MAIN_TASK_STACK_SIZE` change.

Scrubbing (v1.2.4): `syslog_scrub()` runs before the level check in
`syslog_client_log_v()`, so it must never hang. The pre-v1.2.4 scrub rescanned
from the message start after a redaction and looped forever on `pin`
substrings followed by `=` (e.g. `wifi=HomePinNet`, `name=MyPinDevice`, and
`Cell info: SOC=100%` style INFO messages). The v1.2.4 scrub only redacts a
key immediately followed by `=`, advances monotonically past the redacted
value (`val_end`), and never rescans from the message start; a bounded
iteration cap (32) is a final safety net. It still redacts
`password=/passwd=/pin=/token=` values (10+ character values) and the
default password `test1234` as defence in depth. Timestamp is SNTP-synced UTC when available,
otherwise the `esp_timer` monotonic time mapped onto the epoch.
A bounded PSRAM queue (32 x 256 B, drop-oldest) is drained by a dedicated
low-priority task (PSRAM stack 6 KiB) using non-blocking `sendto()`
(100 ms `SO_SNDTIMEO`). Enqueue never blocks `poll_once()`,
`mqtt_client_service()`, `watchdog_heartbeat_task`, or the LVGL task.
The worker gates on Wi-Fi readiness (`mqtt_client_wifi_ready()` on the
inverter, `wifi_app_connected()` on the display) and pauses on OTA
(`polling_is_paused()` / `mqtt_mon_is_paused()` / `syslog_client_pause()`).
Backoff on send/resolve failure: 5 s -> 10 s -> 30 s (capped).

v1.2.0 fixes a boot-loop race in both projects: `syslog_client_init()`
now sets `s_started = true` before `xTaskCreateWithCaps()` (resetting it
to `false` if task creation fails), and the task loop no longer exits on
`!s_started`. Enqueue already checks `s_started`.

Forwarding in v1.2.1 is INFO and above by default (`SYSLOG_DEFAULT_LEVEL=1`).
`syslog_client_info()` / `syslog_client_debug()` helpers (wrapping
`syslog_client_log(SYSLOG_LEVEL_INFO/DEBUG, ...)`) forward selected,
high-value events — boot, watchdog, Wi-Fi STA got IP/disconnected, polling
started/stopped, CRC self-test OK, OTA begin/end, `app_state_log()` poll/write
OK paths, MQTT connected/reconnect, JK-BMS scan/connected/handshake,
settings loaded/saved — not every Modbus byte or discarding-noise line.
`syslog_client_warn()` / `syslog_client_error()` keep WARN/ERROR forwarding
(poll chunk failures, write blocked/failed, STA retries/AP fallback,
watchdog/CRC, NVS, MQTT, OTA, JK-BMS). DEBUG (0) is available via
`POST /syslog_config?level=0` or the display `SETUP_SYSLOG` page. The
`parse_metrics()` / `refresh_home()` diagnostics are throttled to once per
10 s per device (single global throttle in `parse_metrics()`, per-device in
`refresh_home()`) to avoid flooding Sloggo. No Wi-Fi/MQTT passwords, device
PINs, or Modbus/MQTT payloads are sent (the client scrubs
`password=/passwd=/pin=/token=` values and the default password `test1234`
as defence in depth).

Inverter HTTP: `POST /syslog_config` (PIN-protected, `?host=&port=&tag=&enabled=&level=`,
`level=0` DEBUG / `1` INFO / `2` WARN / `3` ERROR; default INFO=1 in v1.2.1)
and `GET /syslog_status` (`enabled`, `compile_enabled`, `host`, `port`,
`tag`, `level`, `sent`, `dropped`, `queued`; `max_uri_handlers` 59). In v1.2.7
the Settings page also exposes a Syslog card (`renderSyslog()` / `saveSyslog()`
in `app.js`) that fetches `GET /syslog_status` and saves via
`POST /syslog_config` — no reboot, unlike Wi-Fi.
Display: a `SETUP_SYSLOG` page in `ui_setup.c` (host/port/tag fields, enable
toggle, level buttons, Save) plus `GET /syslog_status` (no PIN, LAN only) and,
in v1.2.2, `POST /syslog_config` (`?host=&port=&tag=&enabled=&level=`, no PIN —
LAN only, port 1–65535) in `ota_http.c`, which updates `settings_get()`,
persists via `settings_save()`, and calls `syslog_client_update_config()`.

## Build / Flash

```bash
source /home/gtrig/esp/esp-idf/export.sh
cd /home/gtrig/Projects/Personal/Arduino/ESPGrowatt
idf.py build
# Inverters (.231/.232): OTA only — POST /ota with the device PIN.
# Do not flash the root build to /dev/ttyACM0 (that is the display project).
# Display: first install via ttyACM0, subsequent updates via
# POST /ota on the display (no PIN) — dual ota_0/ota_1 0x300000 each in
# display/partitions.csv, with otadata; verify with GET /version. Display
# firmware is v1.2.8 (`DISPLAY_VERSION` in `display/main/ui_common.h`). v1.2.8 bumps both versions together: the syslog stack overflow is fixed in both projects (heap-allocated scratch buffers, no `record[2048]` on the main-task stack; see Syslog above). v1.2.7 bumps both versions together: the inverter adds a Syslog card to the Web UI Settings page (see Syslog above), the display only bumps its version header/mockup. v1.2.6 bumps both versions together for consistency only (the display already had an `ota_finalize` task; the inverter gains one in v1.2.6 — see the `main/CMakeLists.txt` note above). v1.2.5 adds Structured Data to the syslog record (real Proc ID, monotonic Msg ID, `[syslog@32473 ...]` element; see Syslog above). v1.2.4 fixes the `syslog_scrub()` infinite loop in both projects (see Syslog above). v1.2.3 fixes the syslog RFC 5424 severity/priority mapping (DEBUG `<15>1`, INFO `<14>1`, WARN `<12>1`, ERROR `<11>1`, facility 1). v1.2.2 changes the syslog default host to `10.0.0.2` and migrates a stored legacy `logs.arctosweblabs.gr` host on first boot. v1.2.1 forwards INFO/DEBUG to syslog (default INFO=1, throttled parse_metrics/refresh_home diagnostics). v1.2.0 adds syslog (RFC 5424 UDP) with a `SETUP_SYSLOG` settings page and
# `GET /syslog_status` (see Syslog above), fixes the syslog `s_started`
# race, and moves `esp_ota_begin()` into the internal-DRAM `ota_finalize`
# task. v1.1.21 fixes a printf-format bug:
# `refresh_home()` and `parse_metrics()`
# passed `(int)lroundf(...)` to `%.0f%%` (which expects a `double`); on
# Xtensa this printed `0%` always and corrupted the following `metrics_ms`
# in the 1.1.20 diagnostic logs. The fixes use `%d%%` with the integer
# argument, so SELF-SUFFICIENCY and LOAD% now display the rounded
# percentage and `metrics_ms` prints correctly.
# v1.1.17 (view 1 only) redoes the single-device home rows: current
# SOLAR/CONSUMPTION/GRID (W), today SOLAR/CONSUMPTION/GRID TODAY (kWh,
# `grid_today_kwh` = `Eac_chrToday_H` + `Eac_dischrToday_H` in `model.c`
# (total grid import today, V0.26 registers 56-57 + 64-65), and
# BATTERY (SOC icon + power)/SELF-SUFFICIENCY/LOAD% (coloured blue/green/red
# by `LoadPercent`). v1.1.18 removes the AVG CELL / CELL DIFF / MIN-MAX
# health strip from view 1 only (views 2/3 keep `home_health_row()`), keeping
# `info`/`more`. v1.1.20 adds diagnostic logging only (no layout/behaviour change):
`parse_metrics()` logs `LoadPercent` / `Epv1_today_H` / `Eop_dischrToday_H`
and computed self-sufficiency with `metrics_ms` on every parse, and
`refresh_home()` logs `metrics_fresh`, snapshot `load_pct` / `today_kwh` /
`load_today_kwh` and computed `ss` before setting SELF-SUFFICIENCY / LOAD%.
v1.1.19 guards `refresh_home()` current/today/LOAD% rows
# with a freshness check (`now - metrics_ms <= METRICS_STALE_MS`, 60 s)
# instead of bare `metrics_valid`, so stale snapshots show `-` instead of
# frozen values. v1.1.15
# (P1-4) adds compact view-3 extra/flow/health rows, Overview SOC
# retention on stale, 44 px cell tiles hidden beyond `cell_count`, and a
# no-op Welcome back. v1.1.14 locks `s_cfg`/`settings_get()` (see P1-2 above).
# v1.1.13 adds a task watchdog (15 s, high-priority heartbeat task,
# manual init in `display/main.c`); see display/README.md. v1.1.12
# bounds-checks `g_ui.selected`/`g_ui.edit_slot` before
# `settings_get()->devices[...]` access in `ui_device.c`/`ui_flow.c`/
# `ui_setup.c`, resets stale selection in `build_home()`, and stores
# truncated lengths in `model_enqueue_topic()` (checked `xSemaphoreCreateMutex`
# in `model_init()`).
# Display bootloader rollback is now enabled (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`
# in `display/sdkconfig.defaults`, matching the root project) — it was not
# enabled before v1.1.11, so a failed boot previously could not roll back.
# The LVGL adapter task moves to PSRAM (stack_in_psram=true), freeing
# internal heap for the upstream MQTT worker task; mqtt_mon.c logs free
# internal/heap and backs off on repeated init/start failures.
```

After an OTA update, verify with `GET /version`. If home Wi-Fi is
configured, open the device on that network. If the recovery AP is up,
join `ESPGrowatt-Test` and browse to `http://192.168.4.1`.

## Runtime config (persisted)

See [persistence.md](persistence.md) and [web-ui.md](web-ui.md):
`POST /wifi_scan_start` and `GET /wifi_scan` list nearby networks for the Settings page,
`POST /wifi_config` (SSID/password/channel/max_sta/enabled -> reboot; empty password joins an open network),
`POST /device_id` (header name, persisted, no reboot),
`POST /mqtt_config` (host/port/user/password/growatt_topic/jk_topic/use_tls),
`POST /jk_bms_connect?mac=`, `POST /jk_bms_disconnect`, polling start/stop + `poll_interval_ms`,
and `POST /pin`. Until a PIN is set, other mutations return 401. After that, mutation endpoints require `X-ESPGrowatt-Pin`.
