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
| `ENABLE_WRITE_TEST` | 1 | Holding writes are allowed. `inverter_write_holding()` / `inverter_write_holding_async()` in `main/state.c`, the MQTT `command/toggle` / `command/output` paths in `main/mqtt_client_app.c`, and `modbus_write_*()` / `modbus_set_*()` helpers in `main/growatt_modbus.c` return / block with a clear log when 0. When 1, writes are allowed; HTTP writes still require the device PIN and MQTT writes still require a PIN token. |
| `WEB_PORT` | 80 | HTTP port |
| `FAILSAFE_OUTPUT` | 1 | Wi-Fi failsafe: when 1, a Wi-Fi STA failure transition (first disconnect consumed by `wifi_monitor_task()` or retries exhausted in `wifi_fallback_to_ap()`) auto-re-enables the output via `wifi_failsafe_reenable_output()` when `holding_valid` and `holding[0] == 0x0100`, polling is enabled, and not paused (OTA). It queues `inverter_write_holding_async(0, 0x0000)`, guards against a pending write via `write_is_pending()`, and throttles to one attempt per 30 s. When 0, Wi-Fi failure only falls back to the recovery AP / reboots on the 5-minute timer without touching `holding[0]`. The AP retry timer is independent of this flag. Not triggered by MQTT/HTTP toggle requests. |
| `AP_STA_RETRY_REBOOT_MS` | 300000 | If a configured home Wi-Fi join fails and the recovery AP starts, reboot after 5 minutes so the next boot can try that network again. Intentional AP mode with no STA config does not reboot. |
| `STA_RECONNECT_MAX` | 8 | Retry STA this many times on the first join, and after a later disconnect, before the recovery AP |
| `STA_RECONNECT_GAP_MS` | 2000 | Delay between STA reconnect attempts |
| `ESPGROWATT_VERSION` | `1.3.3-rc5` | UI version shown on the right side of the header menu (all six pages). RC for web UI English/Greek language selection, Greek UI that keeps the English word inverter, a header language select with no visible Language label, dashboard power-flow graph first with the connection banner under that card, and dashboard metric cards in two columns on mobile. Source `1.3.3-rc5` is built locally and remains undeployed. Live `.231` currently runs `ui` `1.3.3-rc4`, `partition` `ota_1`, `boot_count` 2546, `health_ok` true. The `.231` dashboard HTML is rc4 and still shows a visible Language label. Display live `.230` currently reports `1.3.2`. `.232` currently runs `1.3.2`, `boot_count` 30 |
| `SYSLOG_ENABLED` | 1 | Compile-time syslog enablement. When 0, `syslog_client.c` is a no-op and its task is not created. Runtime flag `syslog_enabled` (default true) in NVS `settings` overrides it. See [syslog](#syslog) below. |
| `SYSLOG_DEFAULT_HOST` / `SYSLOG_DEFAULT_PORT` / `SYSLOG_DEFAULT_TAG` / `SYSLOG_DEFAULT_LEVEL` | `10.0.0.2` / 5514 / `ESPGrowatt` / 1 (INFO) | Syslog defaults used when NVS has no stored value. UDP only, no TLS/auth. INFO and above forwarded by default; DEBUG (0) via `POST /syslog_config?level=0`. See [syslog](#syslog) below. |

## `sdkconfig.defaults`

- Custom dual-OTA partition table (`partitions.csv`): `ota_0` / `ota_1`,
  each `0x300000` (3 MB). Device flash is **8 MB**.
  Bootloader rollback is enabled.
- 1.3.2-rc8: `CONFIG_LWIP_MAX_SOCKETS=20` and
  `CONFIG_LWIP_TCPIP_TASK_STACK_SIZE=4096`. The inverter shares one
  lwIP socket table across httpd, MQTT, syslog UDP, TCP debug, and
  SNTP/DNS. Default `CONFIG_LWIP_MAX_SOCKETS=10` is exhausted once
  dashboards hold HTTP keep-alives. Live `.231` currently runs
  `1.3.3-rc4`; live `.232` currently runs `1.3.2`. Both include
  this socket budget.
- PSRAM (inverter, mirroring `display/sdkconfig.defaults`):
  `CONFIG_SPIRAM=y`, `CONFIG_SPIRAM_MODE_OCT=y`, `CONFIG_SPIRAM_SPEED_80M=y`,
  `CONFIG_SPIRAM_USE_MALLOC=y`, `CONFIG_SPIRAM_MEMTEST=n`,
  `CONFIG_SPIRAM_XIP_FROM_PSRAM=y`. This is required for the syslog client:
  `syslog_client_init()` allocates the 32 × 256 B queue, the work buffers
  and the 6 KiB task stack with `MALLOC_CAP_SPIRAM`. With SPIRAM disabled
  those allocations return `NULL` deterministically (free_heap ~= internal
  DRAM only), the init returns without starting the task, and
  `GET /syslog_status` reports `enabled:true` with `sent`/`dropped`/`queued`
  all zero — an allocation failure, not a Wi-Fi or `sendto()` gate.
  1.3.2-rc3: the JK-BMS trend sample ring (256 samples) is also allocated
  with `heap_caps_malloc(..., MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)`, with
  an internal-heap fallback if PSRAM is unavailable. The estimate remains
  RAM-only (no NVS) and resets on reboot. 1.3.2-rc6: hour fields are
  filled as soon as ≥2 samples, a non-zero span, and
  fresh JK data (< 15 s) exist; `trend_valid` / `estimate_valid` remain
  the strict flag (≥10 samples, ≥300 s span, |slope| ≥ 0.1 %/h).
  1.3.2-rc9: MQTT ETA topics publish those hour fields whenever JK is
  fresh, including provisional hours and `-1` / `-1` when there is no
  estimate; `trend_valid` is not the MQTT publish gate. 1.3.2-rc10:
  provisional hours require `|slope| >= 0.1` %/h; non-finite or
  `> 1000` h results stay `-1`. 1.3.2-rc7:
  display view 1 shows load % under CONSUMPTION and an ETA FULL /
  ETA EMPTY / ETA block; views 2/3 keep `soc_sub`. Current source
  is `1.3.3-rc5`. Live `.231` currently runs `1.3.3-rc4`,
  `ota_1`, `boot_count` 2546, `health_ok` true. Live `.232`
  currently runs `1.3.2`, `boot_count` 30.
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
  stays on the httpd task. `web_ui_init()` sets `stack_size = 32768`
  (internal DRAM) and does **not** set `MALLOC_CAP_SPIRAM`.
  1.3.2-rc8: `max_open_sockets=10`, `lru_purge_enable=true`, 120 s
  OTA recv/send timeouts unchanged.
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
feeds the watchdog on every loop iteration; the httpd task does not.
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
may reset before consumption. The diagnosable signal is the persisted
last-panic record (see Panic logging below); `trigger_panic=true` remains
the last resort. `sdkconfig.defaults`
sets `CONFIG_ESP_TASK_WDT_EN=y` and `CONFIG_ESP_TASK_WDT_INIT=n` so
the manual init is the sole startup init. If `esp_task_wdt_init()`
returns `ESP_ERR_INVALID_STATE` (already initialized), the code
reconfigures to the 15 s / panic behaviour instead of failing.
The display uses the same 15 s watchdog (`watchdog_init()` in
`display/main/main.c`, heartbeat priority 11).

## Panic logging (1.3.0-rc9)

`__wrap_esp_panic_handler()` (`main/panic_capture.c`, linker wrap
`-Wl,--wrap=esp_panic_handler` in `main/CMakeLists.txt`, same for the
display) runs before the original `esp_panic_handler()`. In 1.3.0-rc9 it
captures only `panic_info_t` fields (reason, description, core, addr,
frame, exception) via `panic_print_str()` and stores the record in a
volatile static RAM structure (`boot_diag_panic_ram_capture()`). No
`ESP_LOG`, no locks, no heap, no scheduler, no NVS, no `g_state`/MQTT/
polling calls in panic context — the rc2/rc3 handler called all of
those and itself triggered "Interrupt wdt timeout on CPU0" panics.
On next boot `boot_diag_init()` reads the RAM record, persists it to
NVS `settings` (inverter) / `lcdmon` (display) via
`boot_diag_panic_ram_persist()` (normal task context, proper error
handling, generation-based dedup) and logs `Last panic: ...` via
`ESP_LOGE` on serial. The RAM record is not cleared until the next
panic. In 1.3.0-rc9 the RAM record lives in `.rtc_noinit`
(`RTC_NOINIT_ATTR`) with a magic guard — normal `.bss` was cleared on
reboot, so the rc4 RAM record was lost and `Last panic (RAM)` never
appeared. Limitations: no record if the panic occurs before
`nvs_flash_init()`. `GET /version` and `GET /status.json` (inverter)
expose `last_panic_count/reason/task/pc/uptime_ms`; the display exposes
them via `GET /version` and `GET /syslog_status`.
Clean `esp_restart()` boots are logged separately from panics in the boot log.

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
report while holding `s_queue_mux`. Panic-handler capture stays
ISR/panic-safe (no syslog, locks, heap, or NVS).
A `.rtc_noinit` breadcrumb is refreshed from the watchdog heartbeat
(uptime/heap) and the polling loop (`polling` / `poll_off` / `modbus`);
breadcrumb updates do not write NVS. This RC was OTA'd to `.231` for
verification; collector content was not readable, so the boot_diag
syslog lines were not observed on the collector. Device counters
showed syslog sending after that boot, with boot-time drops remaining
(`dropped_not_started` 11, `queue_drops` 8). The inverter reboot
cause is not closed (`last_panic_count` is still 0).

**Panic-flow audit (1.3.0-rc9):** the `1.3.0-rc6` loop was not an IWDT
timeout (0 IWDT panics, 28 `IllegalInstruction` in ~90 s) but a lock-held
log in `mqtt_client_service()` (see `docs/mqtt.md`). rc8 unlocks before
every `ESP_LOG`/`syslog_client_*` in `mqtt_client_service()`,
`mqtt_client_init()`, `mqtt_client_start()` and `mqtt_init_mutex()`, removes
nested `mqtt_state_lock()` calls, and audits all `portENTER_CRITICAL` /
mutex sections in `main/`, `display/main/` and `syslog_client.c` /
`state.c` / `jk_bms_ble.c` for the same pattern. `syslog_client_log_v()`
holds `s_queue_mux` only for queue formatting and never logs inside it;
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
Init/start/stop are serialized by `s_mqtt_mutex` (also protecting publish
topic-prefix snapshots and the `connected` flag), and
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
(`ESPGrowatt` / `ESPGrowattDisplay`), `syslog_level` (default INFO=1).
The display stores the same keys in `lcdmon`. `settings_load()` (inverter)
and `settings_init()` (display) migrate a stored host that is exactly
`SYSLOG_LEGACY_DEFAULT_HOST` (`logs.arctosweblabs.gr`) to
`SYSLOG_DEFAULT_HOST` (`10.0.0.2`) on first boot after the update and
persist it via `settings_save_syslog()` / `settings_save()`; custom
user-set hosts are untouched. The change takes effect without a
`POST /syslog_config` on already-flashed devices.

Delivery: UDP only, RFC 5424
`<priority>1 <ISO8601> <MAC-hex hostname> <tag> <procId> <msgId> <structuredData> <msg>`
(facility 1, version 1). The priority is computed in
`syslog_client_log_v()` from the level as `(1 << 3) + severity`:
DEBUG -> `<15>1` (severity 7), INFO -> `<14>1` (severity 6),
WARN -> `<12>1` (severity 4), ERROR -> `<11>1` (severity 3);
unknown levels default to WARN (`<12>1`).

Structured Data: `syslog_client_log_v()` emits a real Proc ID (last
two MAC bytes as 4 hex digits, e.g. `d34e`; never `-`, fallback `0000`
if the MAC cannot be read), a monotonic Msg ID (`MSG-%06lu`, incremented
under the queue lock), and one Structured Data element before the MSG:
`[syslog@32473 level="info" tag="ESPGrowatt" host="10.0.0.2" port="5514"]`
(and `tag="ESPGrowattDisplay"` on the display). The `level` value is a
human-readable name (`debug`/`info`/`warn`/`error`), `host`/`port`
come from the effective syslog config, and `"`/`\`/`]` in values are
escaped per RFC 5424 (`syslog_escape_sd()`). Example:
`<14>1 2026-12-27T08:40:49Z aabbccddeeff ESPGrowatt d34e MSG-000001
[syslog@32473 level="info" tag="ESPGrowatt" host="10.0.0.2" port="5514"]
Hello, world`. `syslog_client_log_v()` no longer allocates
`record[2048]`, `sd[512]`, or `msg[352]` (or the other
`ts`/`hostname`/`tag`/`host`/`tag_esc`/`host_esc`/`proc_id`/`msg_id`
buffers) on the caller stack. The buffers are allocated once in
`syslog_client_init()` via `syslog_alloc_work_buffers()` with
`heap_caps_malloc()` (PSRAM, `MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT`,
matching the queue allocation) and reused under `syslog_lock_queue()`;
the record is written directly into the 256-byte queue entry via
`snprintf(s_queue[s_queue_tail], SYSLOG_QUEUE_LEN, ...)` with explicit
truncation handling (negative return → empty entry; `written >=
SYSLOG_QUEUE_LEN` → enforce NUL termination at the last byte).
`s_work_msg` is `SYSLOG_QUEUE_LEN - 160` (96 B) and `s_work_sd` is 512 B.
No `CONFIG_MAIN_TASK_STACK_SIZE` change.

Scrubbing: `syslog_scrub()` runs before the level check in
`syslog_client_log_v()`, so it must never hang. The scrub only redacts a
key immediately followed by `=`, advances monotonically past the
redacted value (`val_end`), and never rescans from the message start;
a bounded iteration cap (32) is a final safety net. It still redacts
`password=/passwd=/pin=/token=` values (10+ character values) and the
default password `test1234` as defence in depth. Timestamp is SNTP-synced
UTC when available, otherwise the `esp_timer` monotonic time mapped onto
the epoch. A bounded PSRAM queue (32 x 256 B, drop-oldest) is drained by
a dedicated low-priority task (PSRAM stack 6 KiB) using non-blocking
`sendto()` (100 ms `SO_SNDTIMEO`). Enqueue never blocks `poll_once()`,
`mqtt_client_service()`, `watchdog_heartbeat_task`, or the LVGL task.
The worker gates on Wi-Fi readiness (`mqtt_client_wifi_ready()` on the
inverter, `wifi_app_connected()` on the display) and pauses on OTA
(`polling_is_paused()` / `mqtt_mon_is_paused()` / `syslog_client_pause()`).
Backoff on send/resolve failure: 5 s -> 10 s -> 30 s (capped).

`syslog_client_init()` sets `s_started = true` before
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

Forwarding: INFO and above by default. `syslog_client_info()` /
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
are throttled to once per 10 s per device. No Wi-Fi/MQTT passwords,
device PINs, or Modbus/MQTT payloads are sent (the client scrubs
`password=/passwd=/pin=/token=` values and the default password
`test1234` as defence in depth).

Inverter HTTP: `POST /syslog_config` (PIN-protected,
`?host=&port=&tag=&enabled=&level=`, `level=0` DEBUG / `1` INFO /
`2` WARN / `3` ERROR; default INFO=1) and `GET /syslog_status`
(`enabled`, `compile_enabled`, `host`, `port`, `tag`, `level`, `hostname`,
`sent`, `dropped`, `queued`, `resolve_failed`, `send_failed`,
`queue_drops`, `dropped_not_started`, `dropped_disabled`,
`dropped_queue_full`, `dropped_no_work_buffers`, `gated`, `poll_failures`,
`wifi_disconnects`, `mqtt_disconnects`; `max_uri_handlers` 59). The
hostname is `g_state->device_id` when set (lock copy, UTF-8 preserved),
falling back to the MAC-hex fallback with a warn-once log. The Settings page exposes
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
# Display firmware is v1.3.3-rc5 (`DISPLAY_VERSION` in `display/main/ui_common.h`).
# Live display .230 currently reports 1.3.2, ota_0, boot_count 707,
# health_ok true, version v1.1.14-17-g2eddae7. Display was not
# updated in this deploy. LCD layout was not visually confirmed.
# Inverter source is 1.3.3-rc5. Source rc5 is built locally and
# remains undeployed. Live .231 GET /version: ui 1.3.3-rc4, ota_1,
# boot_count 2546, health_ok true, version v1.1.14-19-gbc2a293-dirty.
# After the rc4 OTA the first rc4 boot was 2544; a 120 s hold rose
# to 2545. As of 14:50 boot_count was 2545. Recheck at 14:53-14:54
# found boot_count 2546 and it held. The extra reboot 2545 -> 2546
# is unexplained here. The .231 dashboard HTML is rc4 and still
# shows a visible Language label.
# Live .232 currently runs 1.3.2, ota_1, boot_count 30, health_ok true,
# version v1.1.14-17-g2eddae7-dirty.
# Committed as c1f3e3d; git describe v1.1.14-18-gc1f3e3d. Not pushed.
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
Settings page, `POST /wifi_config` (SSID/password/channel/max_sta/enabled
-> reboot; empty password joins an open network), `POST /device_id`
(header name, persisted, no reboot), `POST /mqtt_config`
(host/port/user/password/growatt_topic/jk_topic/use_tls),
`POST /jk_bms_connect?mac=`, `POST /jk_bms_disconnect`, polling
start/stop + `poll_interval_ms`, and `POST /pin`. Until a PIN is set,
other mutations return 401. After that, mutation endpoints require
`X-ESPGrowatt-Pin`.
