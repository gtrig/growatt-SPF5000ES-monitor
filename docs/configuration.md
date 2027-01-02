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
| `ENABLE_WRITE_TEST` | 1 | Holding writes are allowed. `inverter_write_holding()` / `inverter_write_holding_async()` in `main/state.c`, the MQTT `command/toggle` / `command/output` / `command/charger` paths in `main/mqtt_client_app.c`, and `modbus_write_*()` / `modbus_set_*()` helpers in `main/growatt_modbus.c` return / block with a clear log when 0. When 1, writes are allowed; HTTP writes still require the device PIN and MQTT writes still require a PIN token. |
| `WEB_PORT` | 80 | HTTP port |
| `FAILSAFE_OUTPUT` | 1 | Wi-Fi failsafe: when 1, a Wi-Fi STA failure transition (first disconnect consumed by `wifi_monitor_task()` or retries exhausted in `wifi_fallback_to_ap()`) auto-re-enables the output via `wifi_failsafe_reenable_output()` when `holding_valid` and `holding[0] == 0x0100`, polling is enabled, and not paused (OTA). It queues `inverter_write_holding_async(0, 0x0000)`, guards against a pending write via `write_is_pending()`, and throttles to one attempt per 30 s. When 0, Wi-Fi failure only falls back to the recovery AP / reboots on the 5-minute timer without touching `holding[0]`. The AP retry timer is independent of this flag. Not triggered by MQTT/HTTP toggle requests. |
| `AP_STA_RETRY_REBOOT_MS` | 300000 | If a configured home Wi-Fi join fails and the recovery AP starts, reboot after 5 minutes so the next boot can try that network again. Intentional AP mode with no STA config does not reboot. |
| `STA_RECONNECT_MAX` | 8 | Retry STA this many times on the first join, and after a later disconnect, before the recovery AP |
| `STA_RECONNECT_GAP_MS` | 2000 | Delay between STA reconnect attempts |
| `ESPGROWATT_VERSION` | `1.3.6` | UI version shown on the right side of the header menu (Dashboard, Settings and Diagnostics). The dashboard and the BMS settings tab show live balancing separately from the balancer switch. Dashboard BMS ETA shows only Full while charging or Empty while discharging. |
| `SYSLOG_ENABLED` | 1 | Compile-time syslog enablement. When 0, `syslog_client.c` is a no-op and its task is not created. Runtime flag `syslog_enabled` (default true) in NVS `settings` overrides it. See [syslog](#syslog) below. |
| `SYSLOG_DEFAULT_HOST` / `SYSLOG_DEFAULT_PORT` / `SYSLOG_DEFAULT_TAG` / `SYSLOG_DEFAULT_LEVEL` | `10.0.0.2` / 5514 / `ESPGrowatt` / 1 (INFO) | Syslog defaults used when NVS has no stored value. UDP only, no TLS/auth. INFO and above forwarded by default; DEBUG (0) via `POST /syslog_config?level=0`. `SYSLOG_DEFAULT_LEVEL` applies to the inverter's `debug` channel only. See [syslog](#syslog) below. |
| `SYSLOG_DEFAULT_DEBUG_ENABLED` | 1 | Inverter only. Default for the `debug` syslog channel (software diagnostics). See [syslog channels](#syslog-channels-inverter). |
| `SYSLOG_DEFAULT_DEVICE_ENABLED` | 1 | Inverter only. Default for the `device` syslog channel (Inverter & BMS events). |
| `SYSLOG_DEFAULT_DEVICE_LEVEL` | 1 (Info) | Inverter only. Default minimum level of the `device` channel, `1..3`. |

## `sdkconfig.defaults`

- Custom dual-OTA partition table (`partitions.csv`): `ota_0` / `ota_1`,
  each `0x300000` (3 MB). Device flash is **8 MB**.
  Bootloader rollback is enabled.
- 1.3.2-rc8: `CONFIG_LWIP_MAX_SOCKETS=20` and
  `CONFIG_LWIP_TCPIP_TASK_STACK_SIZE=4096`. The inverter shares one
  lwIP socket table across httpd, MQTT, syslog UDP, TCP debug, and
  SNTP/DNS. Default `CONFIG_LWIP_MAX_SOCKETS=10` is exhausted once
  dashboards hold HTTP keep-alives.
- PSRAM (inverter, mirroring `display/sdkconfig.defaults`):
  `CONFIG_SPIRAM=y`, `CONFIG_SPIRAM_MODE_OCT=y`, `CONFIG_SPIRAM_SPEED_80M=y`,
  `CONFIG_SPIRAM_USE_MALLOC=y`, `CONFIG_SPIRAM_MEMTEST=n`,
  `CONFIG_SPIRAM_XIP_FROM_PSRAM=y`. This is required for the syslog client:
  `syslog_client_init()` allocates the 32-entry queue, worker scratch
  and the 6 KiB task stack with `MALLOC_CAP_SPIRAM`. With SPIRAM disabled
  those allocations return `NULL` deterministically (free_heap ~= internal
  DRAM only), the init returns without starting the task, and
  `GET /syslog_status` reports `enabled:true` with `sent`/`dropped`/`queued`
  all zero — an allocation failure, not a Wi-Fi or `sendto()` gate.
  The JK-BMS [ETA](jk-bms-ble.md#time-to-full--empty) sample ring (64
  power samples) also prefers PSRAM, with an internal-heap fallback. It
  is not stored in NVS. 1.3.2-rc7:
  the display shows load % under CONSUMPTION and an ETA FULL /
  ETA EMPTY / ETA block (home views 1 and 2; view 3 shows no ETA).
- Inverter allocation policy: with PSRAM present, `app_main()` calls
  `heap_caps_malloc_extmem_enable(512)` before networking starts. Plain
  `malloc()`/`calloc()` requests above 512 bytes prefer PSRAM; smaller
  ones prefer internal RAM. Either falls back to the other if full.
  This overrides the 16384-byte `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL`
  build default at runtime. Allocations with explicit internal or DMA
  capabilities, including normal task stacks, are unaffected. The
  `/status.json` and `/wifi_scan` response buffers and Wi-Fi scan
  records request PSRAM explicitly, with no internal fallback.
- NimBLE: `CONFIG_BT_ENABLED=y`, `CONFIG_BTDM_CTRL_MODE_BLE_ONLY=y`,
  `CONFIG_BT_BLUEDROID_ENABLED=n`, `CONFIG_BT_NIMBLE_ENABLED=y`.
- LVGL (display only): `CONFIG_LV_MEM_SIZE=65536` (64 KiB) is the
  implicit ESP-IDF/LVGL default — not set in `display/sdkconfig.defaults`.
  See `display/README.md` "LVGL memory pool" for the evaluation.
- `main/CMakeLists.txt` (`idf_component_register`): sources are
  `main.c`, `growatt_modbus.c`, `growatt_decode.c`, `state.c`, `web_ui.c`,
  `tcp_debug.c`, `jk_bms_ble.c`, `mqtt_client_app.c`, `settings.c`,
  `wifi_scan.c`, `error_log.c`, `syslog_client.c`, `ota_finalize.c`,
  `boot_diag.c`, `panic_capture.c`;
  embedded web assets `web/app.css`, `web/app.js`, and `web/i18n.js`; `REQUIRES` `esp_wifi`,
  `esp_http_server`, `esp_netif`, `esp_driver_uart`, `nvs_flash`,
  `esp_system`, `esp_common`, `freertos`, `app_update`, `esp_partition`,
  `bt`, `mqtt`, `mbedtls`. `ota_finalize.c` / `ota_finalize.h` run
  `esp_ota_begin()`, `esp_ota_end()`, and `esp_ota_set_boot_partition()`
  from a 16 KiB internal-DRAM task created early in `app_main()` before
  `web_ui_init()` (blocking, 30 s timeout, abort on timeout); `esp_ota_write()`
  stays on the httpd task. `web_ui_init()` sets a 24 KiB stack
  (`stack_size = 24 * 1024`, internal DRAM) and does **not** set `MALLOC_CAP_SPIRAM`.
  `max_open_sockets=10`, `lru_purge_enable=true`, 5 s socket receive
  and send waits. The [OTA handler](ota.md#upload-inverter) separately
  allows 120 s of upload-body inactivity.
- `display/main/CMakeLists.txt` (`idf_component_register`): sources are
  `main.c`, `settings.c`, `wifi_app.c`, `mqtt_mon.c`, `model.c`, `logic.c`,
  `ui.c`, `ui_common.c`, `ui_state.c`, `ui_flow.c`, `ui_home.c`,
  `ui_device.c`, `ui_setup.c`, `ota_http.c`, `ota_finalize.c`,
  `boot_diag.c`, `panic_capture.c`, `syslog_client.c`, `device_ping.c`;
  `REQUIRES`
  `nvs_flash`, `esp_wifi`, `esp_netif`, `esp_event`, `mqtt`, `json`,
  `mbedtls`, `waveshare_rgb_lcd_port`, `esp_lvgl_adapter`, `lvgl`,
  `esp_http_server`, `esp_partition`, `app_update`, `esp_system`, `lwip`.
  `device_ping.c` runs a PSRAM-stack worker (16 KiB) for ICMP ping
  (via `esp_ping_new_session`) and TCP 1234 restart; the LVGL task only
  queues requests and polls `device_ping_poll_result()`.

## Task watchdog

`watchdog_init()` in `main/main.c` initializes the ESP task watchdog
with a 15 s timeout, subscribes idle tasks on both cores
(`idle_core_mask=0x3`), and triggers a panic on timeout.
A dedicated high-priority `watchdog_heartbeat_task` (priority 13,
above the NimBLE host task at 12 and `polling_task`/`tcp_debug_task` at 10)
adds itself via `esp_task_wdt_add()` and calls `esp_task_wdt_reset()` every
1000 ms. `polling_task` also subscribes with `esp_task_wdt_add()` and
feeds the watchdog on every loop iteration, after each Modbus
chunk, after `poll_once()` and every 1 s while idle between polls (the
poll interval can be up to 60 s); the httpd task does not subscribe.
MQTT publishing runs inside `poll_once()` under a
[6 s budget](mqtt.md#publishing-and-locking).
v1.3.0-rc9: the heartbeat
measures reset deltas, logs reset errors immediately, and logs a throttled
(10 s or delta > 1100 ms) diagnostic line with uptime, reset count, last
delta, free heap, largest free internal block, and `esp_task_wdt_status()`.
1.3.2-rc5: each heartbeat also refreshes the RTC breadcrumb (uptime /
free internal heap / largest free block) without writing NVS.
`watchdog_init()` logs the config (timeout, `idle_core_mask`, `trigger_panic`)
and heartbeat creation success/failure with stack size. In 1.3.0-rc9 the
`esp_task_wdt_isr_user_handler()` sets a deferred flag only (no locks, no
`ESP_LOG`, no re-entering `esp_task_wdt_print_triggered_tasks()` — unsafe in
ISR context); the heartbeat consumes it best-effort, but `trigger_panic=true`
may reset before consumption. Check the reset cause separately from
any saved panic (see Panic logging below); `trigger_panic=true` remains
the last resort. `sdkconfig.defaults`
sets `CONFIG_ESP_TASK_WDT_EN=y` and `CONFIG_ESP_TASK_WDT_INIT=n` so
the manual init is the sole startup init. If `esp_task_wdt_init()`
returns `ESP_ERR_INVALID_STATE` (already initialized), the code
reconfigures to the 15 s / panic behaviour instead of failing.
The display uses the same 15 s watchdog (`watchdog_init()` in
`display/main/main.c`, heartbeat priority 11).

## Panic logging

`__wrap_esp_panic_handler()` (`main/panic_capture.c`, linker wrap
`-Wl,--wrap=esp_panic_handler` in `main/CMakeLists.txt`, same for the
display) runs before the original `esp_panic_handler()`. In 1.3.0-rc9 it
captures only `panic_info_t` fields (reason, description, core, addr,
frame, exception) via `panic_print_str()` and stores the record in a
volatile static RAM structure (`boot_diag_panic_ram_capture()`). No
`ESP_LOG`, no locks, no heap, no scheduler, no NVS, no `g_state`/MQTT/
polling calls in panic context — the rc2/rc3 handler called all of
those and itself triggered "Interrupt wdt timeout on CPU0" panics.

On the inverter, the handler publishes a complete capture in
`.rtc_noinit` by setting its magic last. At the next boot,
`boot_diag_init()` loads the [single `panic_v1` blob](persistence.md#boot--panic-keys)
and saves any pending capture in normal task context. HTTP serves the
cached result. Power-on discards pending RTC data, not saved history.
A reset may bypass or interrupt the handler, and a storage failure may
leave a capture unsaved. Check `reset_reason`, `panic_storage_err` and
`panic_saved_this_boot` alongside `last_panic_count` on
[`/version` or `/status.json`](web-ui.md#boot-diagnostics).
Display panic storage in `lcdmon` is separate and unchanged.

**Syslog boot report (inverter, 1.3.2-rc5):** `boot_diag_init()` runs
before `init_wifi()` and `syslog_client_init()`, so it no longer calls
`syslog_client_*` (those calls were dropped with `dropped_not_started`).
Syslog still starts only after `settings_load` and `init_wifi`.
`init_wifi()` does not wait for STA IP, and the worker gates sends
while `!mqtt_client_wifi_ready()` or while polling/syslog is paused.
The worker therefore calls `boot_diag_syslog_report()` once, on the
first ungated loop (`mqtt_client_wifi_ready()` true and not paused;
AP mode counts as ready), before draining later queued messages.
`app_main()` does not enqueue the report immediately after
`syslog_client_init()`. Other early `syslog_client_*` calls (watchdog
init, CRC, Wi-Fi join) still happen before syslog start and can
increment `dropped_not_started`. The report is a short multi-line set:
human-readable reset reason
(`panic`, `interrupt watchdog`, `task watchdog`, `brownout`,
`power-on`, `software reset`, and the other `esp_reset_reason()`
values), `boot_count`, stored NVS panic record if valid, RAM panic
record if valid, previous-boot RTC breadcrumb if valid, and current
free internal heap / largest free block. The worker does not call the
report while holding the syslog spinlock. Panic-handler capture stays
ISR/panic-safe (no syslog, locks, heap, or NVS).
A `.rtc_noinit` breadcrumb is refreshed from the watchdog heartbeat
(uptime/heap only) and the polling task, which sets the action:
`polling` or `poll_off` at loop start, then `mqtt_service`,
`inverter_write`, `modbus`, `mqtt_status`, `mqtt_holding`, `mqtt_jk`,
`inverter_write` and `poll_idle`. The heartbeat keeps the last action, so
after a polling-task watchdog reset it names the stage that was running.
Breadcrumb updates do not write NVS. The internal 8-bit heap sample
is taken before locking; only RTC updates are protected by the
breadcrumb spinlock. `/version` exposes the previous boot's sample
as `prev_breadcrumb`.

**Panic-flow audit (1.3.0-rc9):** the `1.3.0-rc6` loop was not an IWDT
timeout (0 IWDT panics, 28 `IllegalInstruction` in ~90 s) but a lock-held
log in `mqtt_client_service()` (see `docs/mqtt.md`). rc8 unlocks before
every `ESP_LOG`/`syslog_client_*` in `mqtt_client_service()`,
`mqtt_client_init()`, `mqtt_client_start()` and `mqtt_init_mutex()`, removes
nested `mqtt_state_lock()` calls, and audits all `portENTER_CRITICAL` /
mutex sections in `main/`, `display/main/` and `syslog_client.c` /
`state.c` / `jk_bms_ble.c` for the same pattern. `syslog_client_log_v()`
does not format messages or log under the inverter queue spinlock;
`boot_diag_panic_ram_capture()` and `__wrap_esp_panic_handler()` are
ISR-safe (no locks/heap/NVS/scheduler) and defer NVS persistence to boot.
The display's `GET /version` unreachable on `192.168.8.230` is an
ARP-incomplete/network issue, not a panic loop.
Clean `esp_restart()` boots are logged separately from panics in the
boot log. `boot_diag_init()` also persists `boot_count` /
`rollback_count` / `last_running` / `health_ok` / `health_reason` and
detects rollback when the running partition changes without
`mark_valid`.

**Health-check task (1.3.0-rc9):** `health_check_task()` in
`main/boot_diag.c` (and `display/main/boot_diag.c`) never returns — after
`boot_diag_mark_valid()` it calls `vTaskDelete(NULL)` exactly once
(`s_mark_valid_done` guard). Returning aborted the task in rc8
(`IllegalInstruction` pc `0x40383e8c` via `panic_abort` on every ~61 s
health-check failure). On the inverter, `poll_failures > 0` with
increasing `failure_count` and MQTT connected (or MQTT not enabled) is
graceful no-inverter evidence — a `Response timeout (raw=0 bytes)` poll
is not a crash — and marks valid only if the RAM panic generation has not
increased since health-check start (`boot_diag_panic_ram_get()`). If
`boot_diag_mark_valid(false)`'s `esp_ota_mark_app_invalid_rollback_and_reboot()`
fails, health is persisted and the device keeps running; only a
successful rollback reboots.

## Polling diagnostics (v1.3.0-rc9)

`poll_once()` logs per-chunk duration and result, `poll_chunk_failed()`
logs start/duration, and a summary log records failed-chunk counts.
`growatt_modbus.c` contains no `ESP_LOG*` calls (1.3.0-rc9): all 19
log statements in `modbus_transaction()`, `read_header_scan()`,
`read_write_response_scan()`, `modbus_write_single_register()`,
`modbus_raw_capture_ex()` and `modbus_set_baud()` were removed because
ESP-IDF log mutex contention (`lock_acquire_generic` in `_vfprintf_r`
-> `esp_log_va`) caused the `.231` panic loop. `modbus_wait_for_gap()`,
`read_exact()`, `poll_once()` and `polling_task()` contain no
`portENTER_CRITICAL`/ISR `ESP_LOG` calls; poll_once/polling_task logs
are emitted after `app_state_lock` is released. 1.3.0-rc9 IWDT fix:
`CONFIG_ESP_INT_WDT_TIMEOUT_MS=3000` (default 800 ms with SPIRAM fired
before a legit 900 ms gap + 1000 ms response poll completed) and
`CONFIG_ESP_INT_WDT_CHECK_CPU1=y` (both cores watched, including the
BLE host on CPU1). `uart_flush_input()` was replaced by
`modbus_flush_input_bounded()` (100 ms deadline, 64-byte cap,
`uart_get_buffered_data_len()` + `uart_read_bytes(..., 0)`,
`vTaskDelay(1)` between bytes) and all Modbus reads poll buffered
data before calling `uart_read_bytes(..., 0)`. The watchdog decision:
`trigger_panic=true` is retained — after removing Modbus logs the panic
was log-mutex starvation, not heartbeat starvation, but the watchdog
still must panic on idle-core starvation. The ISR remains flag-only.
`poll_successes`, `poll_failures`, and `last_poll_duration_ms` are exposed
via `GET /status.json` (alongside existing `poll_count` / `failure_count`).
In 1.3.0-rc9, `poll_failures > 0` (a completed `poll_once()` with failed
chunks, `modbus_online=false`, `failure_count++`) is treated as graceful
no-inverter evidence in the health check — not as a health failure —
when MQTT is connected and no panic has been captured since boot.
`polling_task` logs loop duration, `mqtt_client_service()` duration, and
`polling_uart_begin`/`polling_uart_end` transitions. `poll_once()` publishes
unconditionally: `mqtt_client_publish_*()` check connected/handle
themselves and count dropped-disconnected attempts, so a disconnected
poll cycle is visible in `GET /mqtt_status` instead of being silently skipped.

## Wi-Fi failsafe and AP retry

`AP_STA_RETRY_REBOOT_MS` is 300000 ms (5 minutes). The recovery-AP
reboot timer applies regardless of `FAILSAFE_OUTPUT`.

`FAILSAFE_OUTPUT` (default `1` in `main/config.h`) gates
`wifi_failsafe_reenable_output()` in `main/main.c`. It is called only
on a Wi-Fi STA failure transition: when `wifi_monitor_task()` consumes
the first disconnect and when retries are exhausted in
`wifi_fallback_to_ap()`. It never runs on every poll, never during OTA
(`polling_is_paused()`), and never when Wi-Fi is still connected
(`wifi_sta_connected`). It reads `g_state` under `app_state_take_lock()`
and acts only if `holding_valid` is true and `holding[0] == 0x0100`
(output disabled) and `polling_is_enabled()`. It queues
`inverter_write_holding_async(0, 0x0000)` (not the blocking
`inverter_write_holding()`), checks `write_is_pending()` under the write
lock, and throttles to one attempt per 30 s via `s_last_failsafe_ms`.
When `FAILSAFE_OUTPUT` is 0, the helper returns immediately and no
write is queued. The failsafe is not triggered by MQTT/HTTP toggle
requests and does not touch JK-BMS.

## Wi-Fi / MQTT recovery diagnostics (v1.3.0-rc9)

`wifi_event_handler` logs disconnect reason, RSSI, SSID/BSSID, IP state, and
`got_ip`/`attempted`/`fallback` flags with first-3-then-10 s-summary
throttling. `wifi_monitor_task` logs `esp_wifi_connect()` return values,
retry counts/max, AP-fallback reasons, and AP-retry reboot reasons.
`mqtt_client_wifi_ready()` logs readiness transitions only (not every poll).
`mqtt_client_service()` runs even when polling is disabled, logs a deferred
start when polling is paused (OTA), clears stuck `s_mqtt_started` while
disconnected, logs reconnect attempts and `mqtt_client_start()` returns,
and publishes via the `esp_err_t` helpers with throttled failure logs.
`GET /mqtt_status` returns `publish_attempts`, `publish_success`,
`publish_failed`, `publish_dropped_disconnected`, `reconnect_attempts`,
`disconnects`, `errors`, `last_connect_ms`, `last_disconnect_ms`,
`last_publish_ms`, `next_retry_ms`, `started`, and `pending`.

## Modbus safety

`modbus_transaction()` in `main/growatt_modbus.c` validates `client`/`out`
and `count` (1..48) and checks `byte_count == count*2` (and `<= 96`)
before reading into `data[96]`/`full_response[3+96+2]`;
`append_raw()` only counts a byte when the whole `"%02x "` entry was
written, and `format_hex()` guards `out_size < 4`. `url_decode_inplace()`
in `main/web_ui.c` only reads `r[1]`/`r[2]` when both exist, so a trailing
`%` is left untouched. The OTA handler's dead `received != expected`
check was removed, and `esp_ota_end()` failure does not call
`esp_ota_abort()` again (the handle is already freed).

## Modbus write echo / global gap / partial-chunk staleness

`modbus_write_single_register()` in `main/growatt_modbus.c` uses a
byte-by-byte `read_write_response_scan()` with the same header-scan /
TX-echo discard protection as reads (`modbus_transaction()`): stray
bytes are discarded, the first complete matching frame is treated as
TX echo and discarded, and the second matching frame is validated
(slave, function, address, value, CRC) before `MB_OK` is returned.
Exception replies (`0x86`) are reported as `MB_ERR_EXCEPTION`. The
global `MIN_COMMAND_GAP_MS` (900 ms) gap is enforced by
`modbus_wait_for_gap()` / `modbus_record_request()` in the Modbus
layer, tracked in `modbus_client_t.last_request_tick` on every TX
(reads, writes, raw captures), so the first read, reads after a write,
and writes after a read wait for the gap. `poll_once()` in
`main/main.c` calls `modbus_wait_for_gap()` before each chunk.
`inverter_write_service()` in `main/state.c` calls
`modbus_wait_for_gap()` instead of an unconditional 900 ms delay.
`modbus_write_multiple_registers()` no longer delays 200 ms between
sequential single writes; each single write enforces the 900 ms gap
itself. On any chunk failure in `poll_once()`, `poll_chunk_failed()`
clears `input_valid`/`holding_valid`, sets `modbus_online` false,
records `last_error`, and increments `failure_count` (for input 45-89,
input 90-97, holding 0-44, holding 45-89, and holding 90-112, not just
the first chunk).

## Locking

Inverter: httpd handlers in `main/web_ui.c` (`wifi_config`, `mqtt_config`,
`device_id`, `mqtt_status`, `poll_interval`, `jk_bms_connect`/`scan_connect`,
`jk_bms_scan`, `jk_config`, `write_holding_setting`, `toggle`,
`holding_write_allowed`, redirect handlers) take `app_state_take_lock()` /
`app_state_give_lock()` around direct `g_state` reads/writes and release
before calling `settings_save_*()` or `mqtt_client_init()`/`start()`/`stop()`.
`settings_save_*()` in `main/settings.c` snapshots `g_state` under the same
lock before writing NVS, so saves never clobber a live handler update.
`device_pin_store()` and `device_pin_is_set()`/`device_pin_matches()` and
`polling_start()`/`polling_stop()` also take the lock. `mqtt_client_init()`
in `main/mqtt_client_app.c` reads `g_state` under the lock and
`mqtt_client_start()`/`stop()` set `mqtt_enabled` under the lock. In
`main/state.c`, `s_write_pending`/`s_write_done`/`s_write_async` are only
read/written under `s_write_mutex` (single lock via `write_lock()` /
`write_unlock()` / `write_is_pending()` / `write_is_done()`), with the
Modbus write done outside the lock; `xSemaphoreCreateMutex()` returns
are checked in `app_state_init()` and logged if NULL. Display:
`settings.c` creates a settings mutex in `settings_init()` (checked),
`settings_save()` snapshots `s_cfg` under the mutex and releases before
NVS I/O, `settings_set_home_count()` locks around its update, and
`ui_setup.c` guards `entry_done()`, `join_wifi()`, `save_broker()`,
`toggle_tls()`, `save_device()`, and `delete_device()` writes with the
same lock. `settings_get()` remains a raw pointer, but only the LVGL
task may mutate it; non-LVGL readers use a snapshot under the lock and
`load_str()` now truncates stored strings into a scratch buffer instead
of silently dropping oversized values.

## MQTT reconnect / offline JK state

`main/mqtt_client_app.c` schedules an explicit MQTT restart with
5 s -> 10 s -> 30 s backoff on `MQTT_EVENT_DISCONNECTED`,
`MQTT_EVENT_ERROR`, and `esp_mqtt_client_init()`/`esp_mqtt_client_start()`
failures. The event handler only sets flags; `mqtt_client_service()`
consumes the backoff and calls `mqtt_client_start()`, which releases
the old client first. Success, `mqtt_client_stop()`, and
`mqtt_client_init()` clear the backoff. Restart respects `mqtt_enabled`
(client `enabled`) and defers during `polling_is_paused()` (OTA /
`polling_pause()`). `polling_is_paused()` is in `main/state.c`/`main/state.h`.
`mqtt_client_publish_jk_bms()` no longer returns early when the BMS is
offline: it always publishes retained `status` (`online`/`offline`),
`binary_sensor/jk-bms_online_status` and `binary_sensor/jk-bms_jk_fresh`
(`ON`/`OFF`), charging/discharging/balancing and switch states (`OFF`
when stale > 15 s), and only publishes sensor/number/legacy topics
when fresh. This is an inverter-only change — it does not touch the
display firmware or `DISPLAY_VERSION`.

## JK-BMS notify timeout / MQTT enabled gate

`jk_bms_ble_task()` in `main/jk_bms_ble.c` terminates a connection
that never reaches notify readiness: if `connected && !s_notify_ready`
for > `JK_NOTIFY_TIMEOUT_MS` (10 s, tracked from `s_connected_at_ms`
set on `BLE_GAP_EVENT_CONNECT`), it logs the service/characteristic/
descriptor/CCCD failure state (write/notify handles, `s_dsc_started`)
and calls `ble_gap_terminate()` to rescan. Handshake (`0x96` settings
/ `0x97` device info) retries go up to `JK_HANDSHAKE_MAX_TRIES` (5)
every `JK_HANDSHAKE_RETRY_MS` (15 s), giving up after
`JK_HANDSHAKE_GIVE_UP_MS` (60 s), with each attempt logged and frame
CRC mismatches logged with computed/expected values and frame type.
In `main/mqtt_client_app.c`, `mqtt_client_init()` preserves `enabled`
across re-init like `port`/`use_tls`,
`mqtt_client_mark_start_pending()` / `mqtt_client_notify_wifi_ready()`
set `client->enabled=true` under `mqtt_lock` when `g_state->mqtt_enabled`,
a deferred `mqtt_client_start()` sets `enabled=true` explicitly, and
`mqtt_client_service()` gates on `g_state->mqtt_enabled || client->enabled`.

## Wi-Fi-gated MQTT start

`app_main()` no longer calls `mqtt_client_init()`/`mqtt_client_start()`
(double-init removed); it marks a start pending and `mqtt_client_service()`
(polling task) starts it only when `mqtt_client_wifi_ready()` is true
(STA IP via `IP_EVENT_STA_GOT_IP` or AP fallback). `mqtt_client_start()`
guards re-entry (already connected) and defers when Wi-Fi is not ready;
the Wi-Fi IP handler only notifies (`mqtt_client_notify_wifi_ready()`).
Init/start/stop are serialized by `s_mqtt_mutex` (see
[MQTT locking](mqtt.md#publishing-and-locking)), and
`mqtt_client_service()` consumes pending/reconnect flags under a
spinlock. Backoff (5 s -> 10 s -> 30 s), `ENABLE_WRITE_TEST`, and the
15 s watchdog are unchanged.

## MQTT topic prefixes

Inverter: `POST /mqtt_config` validates the effective
`growatt_topic`/`jk_topic` prefixes before any mutation. Empty prefixes
and a Growatt/JK collision (the same string for both) are rejected with
`400 Bad Request`. Bare defaults (`growatt` / `jk-bms`) are **warned**,
not rejected — they are kept for backward compatibility with existing
deployments, so no existing subscriber is broken silently.
`mqtt_log_topic_prefix_warning()` logs the warning on `mqtt_client_init()`,
`settings_load()`, and `POST /mqtt_config`, and `GET /mqtt_status` returns
`default_growatt_topic`, `default_jk_topic`, `both_default_topics`,
`suggested_growatt_topic`, `suggested_jk_topic`, `default_mqtt_password`,
and `warnings`. The suggestion is device-unique:
`mqtt_suggest_unique_prefix()` uses `growatt-<device_id>` (or
`jk-bms-<device_id>`) when the device_id is set and alphanumeric,
otherwise `growatt-<STA MAC hex>` (e.g. `growatt-aabbccddeeff`).
The default MQTT password `test1234` is flagged, not removed, on first
setup: `mqtt_password_is_default()` logs a warning when it is loaded or
set, and `GET /mqtt_status` reports `default_mqtt_password`. Change it
(and the inverter recovery-AP password `AP_PASSWORD=test1234`) on first
setup; do not change `AP_PASSWORD` without hardware testing. Display:
the display is **STA-only** — no AP fallback, no 30-minute reboot; on
`WIFI_EVENT_STA_DISCONNECTED` `wifi_app.c` calls `esp_wifi_connect()`
immediately (no retry counter or gap). The inverter fallback is STA ->
AP with `STA_RECONNECT_MAX=8` retries every `STA_RECONNECT_GAP_MS=2000 ms`,
then a reboot after `AP_STA_RETRY_REBOOT_MS=300000 ms` (5 min).

## Syslog

`SYSLOG_ENABLED` is compile-time (1, `main/config.h` /
`display/main/ui_common.h`; display `sdkconfig.defaults` only documents
it — there is no Kconfig option). When 0, `syslog_client.c` is a no-op
and its task is not created. Runtime config is persisted in NVS:
inverter namespace `settings` keys `syslog_enabled` (default true),
`syslog_host` (`10.0.0.2`), `syslog_port` (5514), `syslog_tag`
(`ESPGrowatt` / `ESPGrowattDisplay`), `syslog_level` (default INFO=1),
plus the inverter-only channel keys `syslog_dbg` (default 1),
`syslog_dev` (default 1) and `syslog_dlvl` (default 1). The display
stores the other keys in `lcdmon` and has no channels. `settings_load()` (inverter)
and `settings_init()` (display) migrate a stored host that is exactly
`SYSLOG_LEGACY_DEFAULT_HOST` (`logs.arctosweblabs.gr`) to
`SYSLOG_DEFAULT_HOST` (`10.0.0.2`) on first boot after the update and
persist it via `settings_save_syslog()` / `settings_save()`; custom
user-set hosts are untouched. The change takes effect without a
`POST /syslog_config` on already-flashed devices.

### Syslog channels (inverter)

Both channels share the host, port, tag, queue and worker. The master
flag `syslog_enabled` must be on for either to send.

| Channel | Content | Enable flag | Minimum level |
|---|---|---|---|
| `debug` | Software diagnostics: boot, watchdog, Wi-Fi, MQTT, OTA, polling, BLE | `syslog_dbg` | `syslog_level`, `0..3` |
| `device` | Inverter & BMS errors, cleared states and operational transitions | `syslog_dev` | `syslog_dlvl`, `1..3` |

Levels are `0` Debug, `1` Info, `2` Warn, `3` Error. A message is sent
when its level is at or above the channel's minimum. Messages filtered
out by a channel's flag or level are not counted as `dropped`.

The `device` channel sends:

| Level | PRI and version | Events |
|---|---|---|
| ERROR | `<11>1` | Growatt fault, JK-BMS alarm |
| WARN | `<12>1` | Growatt warning without a fault, Growatt Modbus offline, JK-BMS BLE disconnected, Wi-Fi failsafe re-enabling inverter output |
| INFO | `<14>1` | Growatt faults/warnings cleared, JK-BMS alarms cleared, Growatt Modbus online, Growatt status or output change, JK-BMS BLE connected |

Fault, warning, alarm, Modbus and status events are sent only on a
change, not on every poll. JK bit 4, battery fully charged, is not an
alarm. Any failed poll chunk marks Modbus offline for that poll; if the
first poll after boot fails, no offline event is sent. The last fault
state comes from the [error log](persistence.md), so a fault that is
still active after a reboot is not sent again. Clearing a fault does not
write NVS, so a reboot before the next new error can send the cleared
event a second time.

### Delivery and format

Delivery: UDP only, RFC 5424
`<priority>1 <ISO8601> <hostname> <tag> <procId> <msgId> <structuredData> <msg>`
(facility 1, version 1). Priority is `(1 << 3) + severity`:
DEBUG -> `<15>1` (severity 7), INFO -> `<14>1` (severity 6),
WARN -> `<12>1` (severity 4), ERROR -> `<11>1` (severity 3);
unknown levels default to WARN (`<12>1`).

Structured Data: each record includes a Proc ID (last
two MAC bytes as 4 hex digits, e.g. `d34e`; never `-`, fallback `0000`
if the MAC cannot be read), a monotonic Msg ID (`MSG-%06lu`, incremented
under the queue lock), and one Structured Data element before the MSG:
`[syslog@32473 level="info" channel="debug" tag="ESPGrowatt" host="10.0.0.2" port="5514"]`.
On the inverter, `channel` is `"debug"` or `"device"`; the display uses
`tag="ESPGrowattDisplay"` and sends no `channel` field. The `level` value is a
human-readable name (`debug`/`info`/`warn`/`error`), `host`/`port`
come from the effective syslog config, and `"`/`\`/`]` in values are
escaped per RFC 5424 (`syslog_escape_sd()`). Example:
`<14>1 2026-12-27T08:40:49Z aabbccddeeff ESPGrowatt d34e MSG-000001
[syslog@32473 level="info" channel="debug" tag="ESPGrowatt" host="10.0.0.2" port="5514"]
Hello, world`.

**Inverter queue:** producers check the channel's
enable flag and level, then format and scrub
the message in a local 96-byte buffer outside the spinlock. The PSRAM
queue holds **32 structured entries** (timestamp, sequence ID, level,
channel, configuration snapshot and message), dropping the oldest when full.
Timestamps use SNTP-synced UTC when available, otherwise monotonic time
mapped onto the epoch. Producers never look up the hostname or wait for
the worker. The spinlock protects only fixed-size copies and counters
or flags; no formatting, logging, blocking calls or network I/O run
under it.

The worker copies one entry, releases the lock, then resolves the
destination and formats the RFC 5424 record in private PSRAM scratch.
It reads `device_id` under the app-state mutex, falling back to MAC hex
or `unknown`. The **288-byte wire buffer** is not the queue entry size:
long records can be truncated to 287 bytes plus NUL. The worker uses
the current destination for delivery and the entry snapshot for the
record's tag and structured data. A failed resolution requeues the
entry if space remains, preserving timestamp and ID; a failed `sendto()`
drops it. The display retains its separate 32 × 256 B queue.

`syslog_scrub()` makes a bounded pass over `password=`, `passwd=`,
`pin=` and `token=` fields. In-place replacement requires enough space
for `[REDACTED]` (10 bytes); never rely on it to hide shorter values.

The low-priority worker (PSRAM stack 6 KiB) sets `SO_SNDTIMEO` to 100 ms.
The worker gates on Wi-Fi readiness (`mqtt_client_wifi_ready()` on the
inverter, `wifi_app_connected()` on the display) and pauses on OTA
(`polling_is_paused()` / `mqtt_mon_is_paused()` / `syslog_client_pause()`).
Backoff on send/resolve failure: 5 s -> 10 s -> 30 s (capped).

On the inverter, `syslog_client_init()` allocates the queue and work
buffer even when syslog is disabled. `syslog_client_update_config()`
then starts the worker when syslog is enabled at runtime, without a
reboot. Disabling it leaves the worker idle.

The start path sets `s_started = true` before
`xTaskCreateWithCaps()` (resetting it to `false` if task creation fails),
and the task loop no longer exits on `!s_started`. Enqueue already
checks `s_started`. On queue, work-buffer, or task-creation failure the
init logs `free_heap`, `free_internal`, `largest_free_internal`, and
`largest_free_psram` (`heap_caps_get_largest_free_block()`): a PSRAM-disabled
build (no `CONFIG_SPIRAM` in `sdkconfig.defaults`) reports
`largest_free_psram == 0` with `free_heap` ~= internal DRAM only, whereas
fragmentation reports a non-zero PSRAM largest free block. If the task
is created, `polling_is_paused()` starts `false` and `mqtt_client_wifi_ready()`
only defers drain until STA/AP is ready — a gated worker accumulates the
queue (`queued > 0`), it does not report `sent/dropped/queued == 0`.

Forwarding: INFO and above by default. On the inverter, the helpers in
this paragraph use the `debug` channel; `syslog_client_device_info()` /
`_warn()` / `_error()` use the `device` channel. `syslog_client_info()` /
`syslog_client_debug()` helpers forward selected, high-value events —
boot, watchdog, Wi-Fi STA got IP/disconnected, polling started/stopped,
CRC self-test OK, OTA begin/end, `app_state_log()` poll/write OK paths,
MQTT connected/reconnect, JK-BMS scan/connected/handshake, settings
loaded/saved — not every Modbus byte or discarding-noise line.
`syslog_client_warn()` / `syslog_client_error()` keep WARN/ERROR
forwarding (poll chunk failures, write blocked/failed, STA retries/AP
fallback, watchdog/CRC, NVS, MQTT, OTA, JK-BMS). DEBUG (0) is
available via `POST /syslog_config?level=0` or the display
`SETUP_SYSLOG` page. The `parse_metrics()` / `refresh_home()` diagnostics
are throttled to once per 10 s per device. Callers must not log Wi-Fi/MQTT
passwords, device PINs or Modbus/MQTT payloads.

Inverter HTTP: `POST /syslog_config` (PIN-protected,
`?host=&port=&tag=&enabled=&level=&debug_enabled=&device_enabled=&device_level=`,
`level=0` DEBUG / `1` INFO / `2` WARN / `3` ERROR, `device_level` `1..3`;
both default to INFO=1) and `GET /syslog_status`
(`enabled`, `compile_enabled`, `host`, `port`, `tag`, `level`,
`debug_enabled`, `device_enabled`, `device_level`, `hostname`,
`sent`, `dropped`, `queued`, `resolve_failed`, `send_failed`,
`queue_drops`, `dropped_not_started`, `dropped_disabled`,
`dropped_queue_full`, `dropped_no_work_buffers`, `gated`, `poll_failures`,
`wifi_disconnects`, `mqtt_disconnects`; `max_uri_handlers` 59). The
hostname is `g_state->device_id` when set (lock copy, UTF-8 preserved),
falling back to the MAC-hex fallback with a warn-once log. The General Settings tab exposes
a Syslog card (`renderSyslog()` / `saveSyslog()` in `app.js`) that
fetches `GET /syslog_status` and saves via `POST /syslog_config` — no
reboot, unlike Wi-Fi. Display: a `SETUP_SYSLOG` page in `ui_setup.c`
(host/port/tag fields, enable toggle, level buttons, Save) plus
`GET /syslog_status` (no PIN, LAN only) and `POST /syslog_config`
(`?host=&port=&tag=&enabled=&level=`, no PIN — LAN only, port 1–65535)
in `ota_http.c`, which updates `settings_get()`, persists via
`settings_save()`, and calls `syslog_client_update_config()`.

## Build / Flash

```bash
source /home/gtrig/esp/esp-idf/export.sh
cd /home/gtrig/Projects/Personal/Arduino/ESPGrowatt
idf.py build
# Inverters (.231/.232): OTA only — POST /ota with the device PIN.
# Do not flash the root build to /dev/ttyACM0 (that is the display project).
# Display: first install via ttyACM0, subsequent updates via
# POST /ota on the display (no PIN) — dual ota_0/ota_1 0x300000 each in
# display/partitions.csv, with otadata; verify with GET /version.
# Display and inverter source: 1.3.6 (`DISPLAY_VERSION` in
# display/main/ui_common.h mirrors ESPGROWATT_VERSION). RC tests: .231 only.
# The `SETUP_MAIN` Settings landing page (v1.2.13) is a 2-column row-wrap
# grid of 110 px compact cards (Montserrat 14 title + single-line,
# dot-truncated status + 36 px button, pad 6 / pad_row 6): Wi-Fi + MQTT
# Broker side by side, Syslog + Home display side by side, Devices
# full-width below (354 px total, no scroll). v1.2.13 fixes the
# full-height stretch: the grid is explicitly 226 px (2 rows × 110 + 6)
# with flex_align START and flex_grow(0), as are the
# settings cards / body / field buttons, so cards stay 110 px. The
# Edit-device page uses an explicit 204 px grid (3 rows × 64 px + 2×6)
# with flex_align START and no flex_grow(1), so fields stay 64 px;
# the `SETUP_SYSLOG` level selector is a 2-column grid of
# 36 px buttons (78 px) with the same START / no-grow discipline.
# Display device `dN_ip` (NVS `lcdmon`): IPv4 dotted-quad for Ping/Restart
# on the Controls tab, validated by `settings_valid_ip()` (empty allowed).
# v1.2.14: Ping and Restart now share the Controls 2-column LVGL grid
# (4th row, columns 0 and 1) with the six command buttons, using the same
# `button()` / `LV_GRID_ALIGN_STRETCH` sizing; Ping is `COL_CARD2` and
# Restart is the dark red `0x3a1b1b`, not `COL_BAD`.
# Home header: one 16×16 circular dot per enabled device (config order,
# `enabled && growatt[0]`), filled by `state_color(model_view_state())` —
# green `LIVE`, amber `STALE`, red `FAULT`/`OFFLINE` — with a 2 px
# `COL_TEXT` border on dots on the current page and no border otherwise;
# updated on every 400 ms `refresh_home()` tick. Tapping a dot jumps to
# the page containing that device (`enabled_index / settings_home_count()`)
# without opening the card. There is no `"n / pages"` indicator anymore.
# Home header status icons (v1.3.0-rc9): the Wi-Fi / MQTT text pills are
# replaced by icon-only, non-clickable indicators — `LV_SYMBOL_WIFI`
# (0xF1EB) for Wi-Fi and `LV_SYMBOL_LOOP` (0xF079) for MQTT (circular/loop
# symbol for the publish/subscribe loop, replacing the v1.2.15
# `LV_SYMBOL_ENVELOPE`), each 24×24 at Montserrat 16, recoloured by
# `refresh_home()` to `COL_OK` (green) when connected and `COL_BAD` (red)
# when down, with no text change.
```

After an OTA update, verify with `GET /version`. If home Wi-Fi is
configured, open the device on that network. If the recovery AP is up,
join `ESPGrowatt-Test` and browse to `http://192.168.4.1`.

## Runtime config (persisted)

See [persistence.md](persistence.md) and [web-ui.md](web-ui.md):
`POST /wifi_scan_start` and `GET /wifi_scan` list nearby networks for the
General Settings tab, `POST /wifi_config` (SSID/password/channel/max_sta/enabled
-> reboot; empty password joins an open network), `POST /device_id`
(header name, persisted, no reboot), `POST /ui_prefs` (web UI favorites
and diagnostics toggle, no reboot), `POST /mqtt_config`
(host/port/user/password/growatt_topic/jk_topic/use_tls),
`POST /jk_bms_connect?mac=`, `POST /jk_bms_disconnect`, polling
start/stop + `poll_interval_ms`, and `POST /pin`. Until a PIN is set,
other mutations return 401. After that, mutation endpoints require
`X-ESPGrowatt-Pin`.
