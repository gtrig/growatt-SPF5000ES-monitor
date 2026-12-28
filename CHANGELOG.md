# CHANGELOG

History only. Current behaviour is documented in `README.md`, `display/README.md`, and `docs/*.md`. This file is the single place for version and commit history.

## 1.3.0 — 2026-12-28

- Final release (no `-rcN` suffix): `1.3.0-rc10` verified stable on
  `.231` (OTA partition swap `ota_1` → `ota_0`, `boot_count` 2485 → 2486,
  `rollback_count` unchanged at 3, `health_ok:true`, `last_panic_count:0`,
  `poll_successes` advancing 5191 → 5200, `modbus_online:true`,
  MQTT `connected:true`, JK-BMS connected) and promoted to final
  `1.3.0`. Version bumped from `1.3.0-rc10` to `1.3.0` in both projects
  (`ESPGROWATT_VERSION` in `main/config.h`, `DISPLAY_VERSION` in
  `display/main/ui_common.h`); all version strings in `main/web_ui.c`
  (six header versions), `display/ui/lcd_monitor_mockup.html`, `README.md`,
  `display/README.md`, `display/ui/README.md`, `docs/*.md`, and `docs/README.md`
  updated to `1.3.0`. No commit, no deployment yet in this change —
  final builds are then deployed to `.232` and the display via OTA.
- The `1.3.0-rc10` display OTA slowness fix (see below) is included.

## 1.3.0-rc10 (verified on `.231` — promoted to final `1.3.0`; final `1.3.0` pending deployment) — 2026-12-28

- Display OTA slowness investigation and fix (RC increment only; no
  major/minor/patch bump). The `1.3.0-rc9` display OTA took ~4 m 17 s
  to upload 1,683,568 bytes (~6.5 kB/s); the first attempt aborted at
  379,983 bytes in ~127 s at ~1.75 kB/s (`OTA receive ended early`)
  with ping RTT 1,081–1,400 ms and 33% loss to 192.168.8.230, and
  1,440-byte chunks every ~200–300 ms in the USB serial log. Root cause:
  weak Wi-Fi link starving `httpd_req_recv()` — 4 KiB buffer and
  httpd task priority 3 (below `net_task` at 5), while the 400 ms
  LVGL tick kept refreshing home/device screens under the OTA popup.
  `PS_NONE`, MQTT/syslog pause, and `device_ping` gating were already
  correct, so no competing Wi-Fi traffic was found during
  `ota_handler()`. Changes (display only):
  - `display/main/wifi_app.c`: log STA RSSI via
    `esp_wifi_sta_get_ap_info()` on `IP_EVENT_STA_GOT_IP` (the
    `WIFI_EVENT_STA_CONNECTED` event carries no RSSI) and
    `wifi_event_sta_disconnected_t.rssi` on disconnect, with SSID/BSSID/
    channel; expose `wifi_app_rssi()`. `display/main/ota_http.c`:
    raise `config.task_priority` from 3 to 8, enlarge the receive
    buffer from 4096 to 8192 bytes, keep `recv`/`send` timeouts at 120
    s; log `elapsed_ms`/`bps` after each `esp_ota_write()`, total
    `duration`/`avg_bps` at `OTA end OK`, and `wifi_connected`/`rssi`/
    `ip` at OTA start. `display/main/ui.c` / `ui_flow.c`: the 400 ms
    `on_tick` skips clock/home/device refreshes while the OTA popup is
    active (popup-only refresh) and the 40 ms `on_flow` timer is paused
    via a new `ui_ota_updating()` getter. `display/main/main.c`: fix
    the watchdog comment to httpd priority 8.
  - Version bumped to `1.3.0-rc10` in both projects (RC increment
    only; do not bump minor/patch). Inverter `main/web_ui.c` header
    strings bumped to `1.3.0-rc10`; docs (`README.md`, `docs/*.md`,
    `display/README.md`, `display/ui/README.md`, mockup) updated.
  - No commit, no deployment (builds only, per PM). The `1.3.0-rc9`
    display OTA itself verified successfully: partition swapped
    `ota_0` → `ota_1`, `boot_count` 575 → 576, `health_ok:true`,
    `last_panic_count:0`.

## 1.3.0-rc9 (in progress — pending `.231` verification; final `1.3.0` pending verification/deployment) — 2026-12-28

- Fix the remaining `1.3.0-rc8` reboot loop (health-check task abort, not
  polling/MQTT/IWDT). On `.231` (USB-only, no inverter), every ~61–62 s the
  `health_check_task()` in `main/boot_diag.c` called
  `boot_diag_mark_valid(false)`, failed to roll back (`esp_ota_mark_app_invalid_rollback_and_reboot()`
  returned `ESP_ERR_OTA_ROLLBACK_INVALID_STATE` / "Rollback is not possible"
  on `ota_0`), then returned from the task — FreeRTOS aborted it
  (`IllegalInstruction` pc `0x40383e8c`, panic capture `generation` advancing).
  The task never marks valid on a USB-only device because `poll_successes`
  never increases, so graceful poll timeouts (`Response timeout (raw=0 bytes)`,
  `failure_count` increasing, `modbus_online:false`) were treated as health
  failures. Fix in `main/boot_diag.c`:
  - `health_check_task()` never returns: it calls `vTaskDelete(NULL)` after
    `boot_diag_mark_valid()` (exactly once, guarded by `s_mark_valid_done`).
  - Graceful no-inverter health: mark valid when `poll_failures > 0` and
    `failure_count > 0` and MQTT is connected (or MQTT not enabled) and the
    RAM panic generation has not increased since health-check start
    (`boot_diag_panic_ram_get()` baseline). Do not mark valid if a panic was
    captured since boot — mark invalid instead.
  - `boot_diag_mark_valid(false)`: if rollback fails, log a warning, persist
    health, and leave the device running; only a successful rollback reboots.
    No reboot/abort on `ESP_ERR_OTA_ROLLBACK_INVALID_STATE` or any error.
- Display: `display/main/boot_diag.c` `health_check_task()` applies the same
  `vTaskDelete(NULL)` fix after `boot_diag_mark_valid(true)` (15 s time-based
  marking); `boot_diag_mark_valid(false)` uses the same rollback-failure
  handling as the inverter.
- Version bumped to `1.3.0-rc9` in both projects (RC increment only; do
  not bump minor/patch while fixing panics). Docs (`README.md`,
  `docs/*.md`, `display/README.md`, `display/ui/README.md`, mockup) updated.
  No commit, no deployment (builds only, per PM).

## 1.3.0-rc8 (in progress — pending `.231` verification; final `1.3.0` pending verification/deployment) — 2026-12-28

- Fix the `1.3.0-rc6` panic loop (28 `IllegalInstruction` panics in ~90 s,
  0 IWDT) on `.231` (USB-only, no inverter, no HTTP stabilisation). Root
  cause: `mqtt_client_service()` in `main/mqtt_client_app.c` acquired
  `mqtt_state_lock()` at line 1465 and never released it before the diag
  `ESP_LOGW` at 1491, the nested `mqtt_state_lock()` at 1499 inside the
  outer lock, and `mqtt_client_mark_start_pending()` at 1519 (which itself
  acquires `mqtt_state_lock()`). The nested `portENTER_CRITICAL` + `ESP_LOG`
  inside the held lock aborted in `lock_acquire_generic` via
  `esp_log_va`/`_vfprintf_r`. Fixed by unlocking before any log/syslog and
  before `mark_start_pending()`; diag/paused logs now snapshot state under
  a fresh lock and log after unlock. The `1.3.0-rc7` fix (missing
  `mqtt_state_unlock()` in `mqtt_client_service()`) is subsumed here.
- Full panic-flow review (not just the first panic):
  - `mqtt_client_init()`: topic/password warning logs moved after
    `mqtt_unlock()` (snapshot topics/password first); `mqtt_client_start()`:
    re-check log, init-failure and start-failure logs moved after
    `mqtt_unlock()` / after `mqtt_client_release()`; `mqtt_init_mutex()`
    failure log replaced with lock-free `ESP_EARLY_LOGE` inside
    `portENTER_CRITICAL`.
  - `mqtt_client_mark_start_pending()` / `mqtt_client_notify_wifi_ready()` /
    `mqtt_client_wifi_ready()`: already unlock before logging (verified).
  - `poll_once()` / `growatt_modbus.c`: no `ESP_LOG` / `portENTER_CRITICAL` /
    app-state lock held during UART I/O; bounded `modbus_flush_input_bounded()`
    (100 ms, 64-byte cap). `polling_task` delays the first `poll_once()` by
    2000 ms and feeds the TWDT.
  - `syslog_client.c` / `boot_diag.c` / `panic_capture.c` /
    `__wrap_esp_panic_handler()`: ISR-safe, RAM-only capture; no locks/heap/NVS/
    scheduler inside critical sections; `boot_diag_panic_ram_capture()` is
    ISR-safe, NVS persistence deferred to normal boot context.
  - `jk_bms_ble.c` critical sections (389, 463, 941): no logs inside.
    `ota_finalize.c` / `ota_http.c` / `ota_handler`: pause/resume of polling,
    MQTT, JK-BMS and syslog on every failure path; success path does not
    resume before `esp_restart()`.
  - Display audit: `syslog_client.c`, `model.c`, `settings.c`, `ota_http.c`,
    `boot_diag.c`, `panic_capture.c` — no log inside `portENTER_CRITICAL` /
    lock holds; `GET /version` unreachable on `.230` is an ARP-incomplete /
    network issue, not a panic loop (documented as such).
  - Remaining `portMAX_DELAY` semaphore takes are mutexes (`mqtt_lock`,
    `mqtt_state_lock`, `app_state_take_lock`, `write_lock`, `model_lock`,
    `settings_take_lock`, `error_log`, `wifi_scan`) whose holders are
    short-lived and never hold the lock while logging or blocking UART I/O;
    `ota_finalize` request semaphore is also short-lived. Bounded
    `uart_flush_input()` was replaced, not the mutexes.
- Version bumped to `1.3.0-rc8` in both projects (RC increment only; do
  not bump minor/patch while fixing panics). `1.3.0-rc7` is subsumed.
- Verified: both projects build (`ESPGrowatt.bin` 0x184940, 49% free,
  SHA256 `433cb757e0812d0d5bb2ad61c5b53615a7134519193d42b32825a2faa410fcd6`;
  `ESPGrowattDisplay.bin` 0x19af90, 46% free, SHA256
  `6e7933f13ea4ea624174143da79cf1092e570e71513af713c36f73704185f236`);
  `CONFIG_ESP_INT_WDT_TIMEOUT_MS=3000` in both `build/config/sdkconfig.h`.
  No commit, no deployment (`.231` only, USB-only; `.232` and display
  OTA not attempted on the unstable `rc6` build).

## 1.3.0-rc6 (in progress — pending `.231` verification; final `1.3.0` pending verification/deployment) — 2026-12-28

- Fix IWDT panic loop: `CONFIG_ESP_INT_WDT_TIMEOUT_MS` was 800 ms
  (SPIRAM default) — shorter than a legit Modbus poll (900 ms gap +
  1000 ms response timeout). 34 `Interrupt wdt timeout on CPU0`
  panics in ~70 s on first poll after `polling_uart_begin` in
  `xQueueSemaphoreTake` / `uart_read_bytes` / `read_header_scan`.
  Set `CONFIG_ESP_INT_WDT_TIMEOUT_MS=3000` and
  `CONFIG_ESP_INT_WDT_CHECK_CPU1=y` in both `sdkconfig.defaults`
  (verify in build config); IWDT kept enabled as a safety net.
- Replace blocking `uart_flush_input()` (`xSemaphoreTake(rx_mux,
  portMAX_DELAY)`, RX IRQ disable) with `modbus_flush_input_bounded()`:
  100 ms deadline, 64-byte cap, `uart_get_buffered_data_len()` +
  `uart_read_bytes(..., 0)` + `vTaskDelay(10/1)`. Applied in
  `modbus_transaction()`, `modbus_write_single_register()`, and
  `modbus_raw_capture_ex()`; `modbus_write_holding_register()` uses
  the single-register path, so it inherits the fix.
- All Modbus reads poll `uart_get_buffered_data_len()` before
  `uart_read_bytes(..., 0)` via `modbus_read_one_byte()` and yield
  `vTaskDelay(1)` between every byte, even on success. No tight
  loop without a delay/deadline check in `read_header_scan()`,
  `read_exact()`, `read_write_response_scan()`,
  `modbus_raw_capture_ex()`.
- `polling_task()` delays the first `poll_once()` by 2 s (logged),
  feeds the TWDT at loop start and after each chunk
  (`esp_task_wdt_reset()` in `poll_chunk_diag()` and after
  `poll_once()`). TWDT feeding does not reset IWDT — the IWDT
  timeout raise is the fix.
- Display: no UART/Modbus, so only the IWDT bump (no flush fix).
  No display panic was found in available logs (rc2 monitor);
  `GET /version` reachability on rc6 is pending deployment.
- Verified: `Last panic (RAM)` worked in rc5 (generations 5→38,
  persisted). Not regressed in rc6.
- Version bumped to `1.3.0-rc6` in both projects (RC increment only).

## 1.3.0-rc5 (in progress — pending `.231` verification; final `1.3.0` pending verification/deployment) — 2026-12-28

- Fix `read_header_scan()` / `read_exact()` / `read_write_response_scan()` /
  `modbus_raw_capture_ex()` blocking in `uart_read_bytes(..., 100 ms)`.
  The rc4 loop (22 panics in ~90 s, ~400 ms after `polling_uart_begin`,
  in `vListInsert` / `vTaskPlaceOnEventList` / `xRingbufferReceiveUpTo` /
  `uart_read_bytes` / `read_header_scan` / `modbus_transaction` / `poll_once`)
  was the blocking UART read itself, starving the TWDT idle task.
  Now non-blocking: `uart_read_bytes(..., 0)` + `vTaskDelay(10)` +
  `deadline_expired()` after each poll. A missing inverter times out
  after `MODBUS_RESPONSE_TIMEOUT_MS` (1000 ms), returns `-1` / partial
  count, `modbus_transaction()` returns `MB_ERR_TIMEOUT` / `MB_ERR_BAD_RESPONSE`,
  `poll_once()` calls `poll_chunk_failed()` (`modbus_online=false`,
  `failure_count++`) and continues — no panic, no hang, HTTP stays
  reachable. "No inverter attached" is a recoverable timeout, not a panic.
- `polling_task` now subscribes to the TWDT (`esp_task_wdt_add(NULL)`)
  and feeds it on every loop iteration (`esp_task_wdt_reset()` before
  `poll_once()` and after `polling_uart_end()`). `idle_core_mask`
  remains `0x3` (both cores monitored) and `trigger_panic=true` remains.
- Per-chunk diagnostics in `poll_once()` (1.3.0-rc5): `poll_chunk_diag()`
  logs result, duration, `last_raw_count` and `last_error` after each
  transaction completes, outside any blocking UART I/O.
- Panic RAM persistence fix: the rc4 RAM record was in normal `.bss`,
  cleared on reboot, so `Last panic (RAM)` never appeared. In 1.3.0-rc5
  it is in `.rtc_noinit` (`RTC_NOINIT_ATTR`) with a magic guard;
  `boot_diag_init()` logs it if `generation>0` and persists it via
  `boot_diag_panic_ram_persist()` (generation dedup).
- Version bumped to `1.3.0-rc5` in both projects (RC increment only).

## 1.3.0-rc4 (in progress — pending `.231` verification; final `1.3.0` pending verification/deployment) — 2026-12-28

- Panic handler rewritten to be ISR-safe / RAM-only. The rc3 handler
  called `xTaskGetCurrentTaskHandle()`, `pcTaskGetName()`,
  `esp_timer_get_time()`, `esp_get_free_internal_heap_size()`,
  `heap_caps_get_largest_free_block()`, `polling_is_paused()/enabled()`,
  `ota_finalize_ready()`, `g_state` access, `mqtt_panic_connected()`,
  `boot_diag_get_last_panic()` (NVS read + locks) and
  `boot_diag_save_panic_record()` (NVS open/set/commit, locks, retry).
  All block in panic context (interrupts disabled, scheduler stopped)
  and themselves triggered "Interrupt wdt timeout on CPU0" panics in a
  loop (2 panics in ~90 s, first frame `__wrap_esp_panic_handler`).
  Now `__wrap_esp_panic_handler()` reads only `panic_info_t` fields
  (`reason`, `description`, `core`, `addr`, `frame`, `exception`) via
  `panic_print_str` only and stores the record in a volatile static
  RAM structure (`boot_diag_panic_ram_capture()`). No locks, no heap,
  no scheduler, no NVS, no g_state/mqtt/polling calls in panic context.
- NVS persistence deferred to next boot: `boot_diag_init()` reads the
  volatile RAM record and persists it via `boot_diag_panic_ram_persist()`
  (normal task context, proper error handling, generation-based dedup
  via `last_panic_generation`). RAM is not cleared until the next
  panic overwrites it. `boot_diag_save_panic_record()` removed from both
  projects.
- `boot_count=1099` / `ota_state=VALID(2)` / `last_mark_valid=0` explained:
  `boot_diag_init()` increments `boot_count` on every boot (load+1);
  `ota_state=VALID` means a previous boot's health check marked the
  image valid; `last_mark_valid=0` is the flag loaded from the previous
  boot (init resets it to `false` after loading once, to consume it).
  It is not evidence of an invalid image.
- Polling watchdog audit: `modbus_wait_for_gap()` / `read_header_scan()`
  / `read_exact()` contain no `portENTER_CRITICAL` and no `ESP_LOG`;
  worst-case `poll_once()` is ~9.5 s (5 chunks × (900 ms gap + 1000 ms
  timeout)). No `app_state_lock` / `mqtt_lock` is held during blocking
  UART I/O; `polling_uart_begin()` / `polling_uart_end()` are flag-only.
  The rc3 panic loop was the panic handler itself, not polling starvation.
- Version bumped to `1.3.0-rc4` in both projects (RC increment only).

## 1.3.0-rc3 (in progress — pending `.231` verification; final `1.3.0` pending verification/deployment) — 2026-12-28

- Fix `.231` panic loop (`IllegalInstruction` in `modbus_transaction` at
  `growatt_modbus.c:232`, `lock_acquire_generic` in `_vfprintf_r` ->
  `esp_log_va`): removed **all** `ESP_LOG*` calls from `growatt_modbus.c`
  (19 calls in `modbus_transaction()`, `read_header_scan()`,
  `read_write_response_scan()`, `modbus_write_single_register()`,
  `modbus_raw_capture_ex()`, `modbus_set_baud()`). `read_header_scan()`,
  `read_exact()`, `modbus_wait_for_gap()`, `poll_once()` and
  `polling_task()` had no `portENTER_CRITICAL` / ISR / cache-frozen
  `ESP_LOG` calls; poll_once/polling_task logs are outside `app_state_lock`.
  Root cause: ESP-IDF log mutex contention (ESP-IDF issue #4412) — `ESP_LOG`
  in the polling loop starved the watchdog heartbeat before
  `esp_ota_mark_app_valid_cancel_rollback()`, so the bootloader rolled back.
- Panic persistence hardened: `boot_diag_save_panic_record()` now returns
  `esp_err_t`, checks `nvs_open`/`nvs_set`/`nvs_commit` and reports
  failures via `panic_print_str()` only (no `ESP_LOG`/locks in panic
  context), retrying `nvs_open` once. `boot_diag_init()` still does not
  clear the record and logs `PENDING_VERIFY` explicitly before health
  marking. `panic_capture` prints the save result. Previous `rc2` silent
  failures left `last_panic_count:0` / `reason:"(none)"`.
- OTA health marking: `boot_diag_mark_valid(false, ...)` now calls
  `esp_ota_mark_app_invalid_rollback_and_reboot()` instead of marking
  valid; `boot_diag_mark_valid(true, ...)` alone marks valid. Inverter
  health check marks on first successful poll + MQTT connect (1 s poll,
  30 s MQTT fallback, 60 s overall). Display: 15 s time-based check.
- Inverter OTA now pauses MQTT and JK-BMS BLE: `mqtt_client_pause_polling()`
  / `mqtt_client_resume_polling()` release the handle via
  `mqtt_client_release()`, clear `s_mqtt_start_pending`/`s_mqtt_started`/
  `s_reconnect_pending`, set `s_mqtt_ota_paused` (service/start/publish
  no-op, reconnect scheduling refused). `polling_task` no longer calls
  `mqtt_client_service()` during OTA. `jk_bms_ble_pause_ota()` defers BLE
  scan/handshake. `GET /mqtt_status` exposes `ota_paused`,
  `last_ota_pause_ms`, `last_ota_resume_ms`, `publish_attempts_during_ota`.
  Display already paused MQTT via `mqtt_mon_pause_polling()` / `syslog_client_pause(true)`.
- Watchdog decision: `trigger_panic=true` retained. The panic is no longer
  treated as heartbeat starvation — it was log-mutex contention in
  `modbus_transaction`; after removing those logs the watchdog still
  needs to panic on starvation of idle cores. ISR remains flag-only.
- Version bumped to `1.3.0-rc3` in both projects (RC increment only).

## 1.3.0-rc2 (in progress — pending `.231` verification; final `1.3.0` pending verification/deployment) — 2026-12-28

- Panic logging: `__wrap_esp_panic_handler()` in `main/panic_capture.c` and
  `display/main/panic_capture.c` (linker wrap `-Wl,--wrap=esp_panic_handler`)
  runs before the original `esp_panic_handler()`, captures reason,
  description, current task, core, pc/sp, exception, uptime, heap, and
  OTA/Wi-Fi/MQTT/polling flags, prints a summary via `panic_print_str()`
  (no `ESP_LOG`, no locks in panic context), and persists the record to
  NVS `settings` / `lcdmon` as `last_panic_*`. On next boot
  `boot_diag_init()` logs it via `ESP_LOGE` + `syslog_client_error()` as
  `Last panic: ... (count=N, ...)`. `GET /version` and `GET /status.json`
  (inverter) and `GET /version` / `GET /syslog_status` (display) expose
  `last_panic_*`. The watchdog ISR handler sets a deferred flag only
  (re-entering `esp_task_wdt_print_triggered_tasks()` in ISR context is
  unsafe); `trigger_panic=true` remains the last resort.
- Deferred OTA health marking: `boot_diag_start_health_check()` marks
  the running image valid only after the first successful poll + MQTT
  connect (inverter, 60 s fallback) or 15 s after startup (display);
  `app_main()` no longer calls `esp_ota_mark_app_valid_cancel_rollback()`
  immediately. `boot_diag_init()` logs running/next partition, `ota_state`,
  `boot_count`, `rollback_count` (detected when the running partition
  changes without `mark_valid`), and the persisted `last_panic`. OTA
  finalizer logging clarifies that `esp_ota_end()` frees the handle on
  success and failure (no `esp_ota_abort()` after `end()`) and logs
  `esp_ota_end` / `esp_ota_set_boot_partition` failures.
- MQTT crash-loop fixes: publish helpers hold `mqtt_lock` through
  `esp_mqtt_client_publish()`; `mqtt_client_start()` re-checks the
  already-connected guard under `mqtt_lock` before release/init; service
  skips the start call when Wi-Fi is not ready (keeps `start_pending`).
- Version bumped to `1.3.0-rc2` in both projects (RC increment only);
  docs (`docs/ota.md`, `docs/architecture.md`, `docs/configuration.md`,
  `docs/web-ui.md`, `docs/mqtt.md`) and UI headers updated.

## 1.3.0-rc1 (in progress — pending `.231` verification; final `1.3.0` pending verification/deployment) — 2026-12-28

- Watchdog diagnostics: `watchdog_heartbeat_task` now measures reset delta,
  logs reset errors immediately, and logs a throttled (10 s / delta > 1100 ms)
  diagnostic line with uptime, reset count, last delta, free heap, largest
  free internal block, and `esp_task_wdt_status()`. `watchdog_init` logs
  the config (timeout, `idle_core_mask`, `trigger_panic`) and heartbeat
  creation success/failure with stack size. The weak
  `esp_task_wdt_isr_user_handler()` is a deliberate no-op: the IDF ISR
  already calls `esp_task_wdt_print_triggered_tasks()`, and re-entering it
  in ISR context (no ESP_LOG, no locks) is unsafe. `trigger_panic=true`
  remains the last resort.
- Polling diagnostics: `poll_once()` logs per-chunk duration and result,
  `poll_chunk_failed()` logs start/duration, and a summary log records
  failed-chunk counts. `poll_successes`, `poll_failures`, and
  `last_poll_duration_ms` are exposed via `GET /status.json`. `polling_task`
  logs loop duration, `mqtt_client_service()` duration, and
  `polling_uart_begin`/`polling_uart_end` transitions.
- Wi-Fi recovery logs: `wifi_event_handler` logs disconnect reason, RSSI,
  SSID/BSSID, IP state, and `got_ip`/`attempted`/`fallback` flags with
  first-3-then-10 s-summary throttling. `wifi_monitor_task` logs
  `esp_wifi_connect()` return values, retry counts/max, AP-fallback
  reasons, and AP-retry reboot reasons. `mqtt_client_wifi_ready()` logs
  readiness transitions only (not every poll).
- MQTT recovery / transmission: `mqtt_client_service()` logs a deferred
  start when polling is paused (OTA), clears stuck `s_mqtt_started`
  while disconnected, logs reconnect attempts and `mqtt_client_start()`
  return values, and runs even when polling is disabled. Publish helpers
  return `esp_err_t` (`ESP_OK` / `ESP_ERR_INVALID_STATE` / `ESP_FAIL`);
  counters (`publish_attempts`, `publish_success`, `publish_failed`,
  `publish_dropped_disconnected`, `reconnect_attempts`, `disconnects`,
  `errors`, `last_connect_ms`, `last_disconnect_ms`, `last_publish_ms`)
  are exposed via `GET /mqtt_status`, with throttled failure logs
  (5 s) and event-handler logging of `event_id` / `error_handle` details.
- Syslog diagnostics: hostname is `g_state->device_id` (lock copy,
  UTF-8) on the inverter, falling back to MAC-hex with warn-once, and
  `GRWDisplay` unconditionally on the display. `syslog_client` counters
  (`resolve_failed`, `send_failed`, `queue_drops`, `dropped_*`,
  `gated`, plus `poll_failures` / `wifi_disconnects` / `mqtt_disconnects`
  forwarded via syslog) are exposed via `GET /syslog_status` (both
  projects, no new endpoints). Gated/backoff/socket-retry logging is
  throttled; `syslog task started` / `syslog config updated` logs include
  the hostname. Socket() failures retry forever with throttled logging.
- Bump both `DISPLAY_VERSION` (`display/main/ui_common.h`) and
  `ESPGROWATT_VERSION` (`main/config.h`) to `1.3.0-rc1` (RC suffix;
  do not use bare `1.3.0` or `1.2.17`), and the six `main/web_ui.c`
  header versions and the mockup header. Final `1.3.0` is pending
  `.231` verification (`.232` must not receive RC builds).

## 1.2.16 — 2026-12-27

- Display: replace the MQTT header icon with `LV_SYMBOL_LOOP` (0xF079).
  In `display/main/ui.c` `make_header()` (home only), `g_ui.mqtt_icon`
  now renders `LV_SYMBOL_LOOP` instead of the v1.2.15
  `LV_SYMBOL_ENVELOPE` (0xF0E0) — the circular/loop symbol, better
  suited to MQTT's publish/subscribe loop. The Wi-Fi icon
  (`LV_SYMBOL_WIFI`, 0xF1EB), 24×24 sizing, non-clickable handling, and
  the `refresh_home()` colour logic (`COL_OK` green when
  `mqtt_mon_connected()`, `COL_BAD` red when down, no text) are unchanged.
  Mockup (`display/ui/lcd_monitor_mockup.html`): the MQTT envelope SVG is
  replaced with a circular-arrows loop SVG, keeping the green (`ok`) /
  red (`bad`) status states. The mockup header now shows v1.2.16.
- Bump both `DISPLAY_VERSION` (`display/main/ui_common.h`) and
  `ESPGROWATT_VERSION` (`main/config.h`) to `1.2.16`, and the six
  `main/web_ui.c` header versions and the mockup header.

## 1.2.15 — 2026-12-27

- Display: replace the Wi-Fi / MQTT text pills in the home header with
  icon-only status indicators. In `display/main/ui.c` `make_header()`
  (home only), the two `label()` calls are replaced by `LV_SYMBOL_WIFI`
  (0xF1EB) and `LV_SYMBOL_ENVELOPE` (0xF0E0 — the only messaging symbol
  in the LVGL symbol font, standing in for MQTT), each rendered with
  `&lv_font_montserrat_16`, sized 24×24, centred, and non-clickable.
  `refresh_home()` in `display/main/ui_home.c` now sets only the icon
  colour (no text): `COL_OK` (green) when `wifi_app_connected()` /
  `mqtt_mon_connected()`, `COL_BAD` (red) when down — the same green/red
  states as the former pills. The handles are renamed
  `g_ui.wifi_pill` / `g_ui.mqtt_pill` to `g_ui.wifi_icon` /
  `g_ui.mqtt_icon` in `ui_state.h` / `ui_state.c`. Mockup
  (`display/ui/lcd_monitor_mockup.html`): `headerHome()` replaces the
  `.pill` text spans with `.hdr-icon` SVG glyphs (Wi-Fi arcs / envelope),
  green (`ok`) when connected, red (`bad`) when down. Clock, brand/version,
  device dots, and the Settings button are unchanged. The mockup header now
  shows v1.2.15.
- Bump both `DISPLAY_VERSION` (`display/main/ui_common.h`) and
  `ESPGROWATT_VERSION` (`main/config.h`) to `1.2.15`, and the six
  `main/web_ui.c` header versions and the mockup header.

## 1.2.14 — 2026-12-27

- Display: make the Controls-tab Ping and Restart buttons look and behave
  like the other six command buttons. In `display/main/ui_device.c`
  `build_controls()`, extend the 2-column LVGL grid (`LV_LAYOUT_GRID`,
  `LV_GRID_FR(1)` x 2) from 3 to 4 rows, add Ping at row 3 column 0 and
  Restart at row 3 column 1, both with `LV_GRID_ALIGN_STRETCH` via the
  same `button()` helper and `COL_TEXT` foreground. Ping uses `COL_CARD2`
  (same as Start/Stop/Poll); Restart uses the dark red `0x3a1b1b` (same as
  Output off / Reboot inverter ESP), not the bright red `COL_BAD`. Remove
  the separate `action_row()` call and the `lv_obj_set_size()` calls
  (120×44 / 140×44) for Ping/Restart. Keep the `ctrl_ping_btn` /
  `ctrl_restart_btn` assignments, the `ask_ping` / `ask_restart` handlers,
  the dialog behaviour, the info panel / status line, and the grid's
  `flex_grow(1)` layout. Mockup (`display/ui/lcd_monitor_mockup.html`):
  merge the separate Ping/Restart `.ctrl` div into the same 2-column
  grid as the six command buttons (4th row), with the status line moved
  below the grid.
- Bump both `DISPLAY_VERSION` (`display/main/ui_common.h`) and
  `ESPGROWATT_VERSION` (`main/config.h`) to `1.2.14`, and the six
  `main/web_ui.c` header versions and the mockup header. Mockup
  (`display/ui/lcd_monitor_mockup.html`) now shows v1.2.14.

## 1.2.13 — 2026-12-27

- Display: fix Settings page overflow/stretch seen in v1.2.12 (cards
  rendered full-height instead of 110 px). Root cause in
  `display/main/ui_setup.c`: `settings_card()` set `lv_obj_set_height(card,
  110)` and a 36 px button, but the parent `grid` (row-wrap) and `body`
  (column) used default flex alignment, so LVGL stretched flex items to
  the row/container height, overriding the 110 px. Fix: in
  `build_settings_main()` set grid height explicitly to `226` (2 rows ×
  110 + 6 pad_row), set `lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_START,
  LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START)` and the same on `body`;
  in `settings_card()` add `lv_obj_set_flex_grow(card, 0)` and START
  flex_align on the card (and its 36 px button) — the full-width
  Devices card inherits these via `settings_card()`. In `field_btn()`
  and the Edit-device grid, set flex_align START and flex_grow(0),
  and replace the flex_grow(1) auto-size with an explicit grid height
  of `204`
  (3 rows × 64 + 2×6) so the 64 px field height is respected. The
  MQTT / Syslog field grids and the Syslog `level_grid` (78 px)
  get the same START / no-grow discipline. No behaviour, navigation
  targets, text, or font sizes changed.
- Bump both `DISPLAY_VERSION` (`display/main/ui_common.h`) and
  `ESPGROWATT_VERSION` (`main/config.h`) to `1.2.13`, and the six
  `main/web_ui.c` header versions and the mockup header. Mockup
  (`display/ui/lcd_monitor_mockup.html`) now shows v1.2.13.

## 1.2.12 — 2026-12-27

- Display: redesign the Settings landing page (`build_settings_main()` in
  `display/main/ui_setup.c`) so all five sections fit in `BODY_H` (428 px)
  with no overflow or scroll. The page is now a 2-column row-wrap grid of
  compact 110 px cards (Montserrat 14 title + single-line status,
  dot-truncated, + 36 px button, pad 6 / pad_row 6): Wi-Fi + MQTT Broker
  side by side, Syslog + Home display side by side, Devices full-width
  below. Total: 3 rows × 110 + 2 × 6 pad_row + 2 × 6 pad_all = 354 px.
  All navigation targets preserved (`setup_nav` to
  `SETUP_WIFI`/`SETUP_MQTT`/`SETUP_SYSLOG`/`SETUP_HOME_COUNT`/`SETUP_DEVICES`).
- Display: Edit-device page — removed the fixed 160 px grid height that
  clipped 5 `field_btn()` calls (3 rows). The grid is now flex-grow /
  auto-sized to 3 rows of 64 px fields (204 px total), with the toggle
  (44 px) and `ACTION_H` (52 px) row fitting within 336 px ≤ 428 px.
  `field_btn()` height reduced 72 → 64 px (44 px touch target preserved).
  No field removed: Name, Growatt prefix, JK-BMS prefix, Command PIN,
  IP address, plus the enabled toggle and Delete/Save/Cancel actions.
- Display: `SETUP_SYSLOG` — level selector is now a 2-column grid of
  36 px buttons (2 rows × 36 + 6 pad_row = 78 px) instead of four
  full-width 44 px buttons. Total: 160 + 8 + 44 + 8 + 78 + 8 + 52 + 20
  = 376 px ≤ 428 px. Behaviour unchanged (`toggle_syslog_enabled`,
  `set_syslog_level`, `save_syslog`).
- Bump both `DISPLAY_VERSION` (`display/main/ui_common.h`) and
  `ESPGROWATT_VERSION` (`main/config.h`) to `1.2.12`, and the six
  `main/web_ui.c` header versions and the mockup header. Mockup
  (`display/ui/lcd_monitor_mockup.html`) now shows the 2-column
  Settings cards, the 64 px Edit-device grid, and a 2-column
  Syslog level selector.

## 1.2.11 — 2026-12-27

- Display: ping and restart of devices from the display. New
  `display/main/device_ping.c` / `.h` worker task (PSRAM stack, 16 KiB,
  priority 6, `MALLOC_CAP_SPIRAM`) queues requests from the LVGL task and
  never blocks `net_task` or `mqtt_mon_poll()`. Ping uses the lwIP
  `esp_ping_new_session` internal thread (ICMP Echo, `SOCK_RAW`,
  4 s timeout, `count=1`) and reports reachable / RTT / loss.
  Restart connects TCP to `<ip>:1234`, sends `PIN <stored pin>`, waits
  for `PIN accepted`, sends `RESET`, waits for `Resetting...`, then
  closes. Handles no IP, invalid IP, no PIN, Wi-Fi not connected,
  OTA/paused, and already-busy. Results publish via
  `device_ping_poll_result()` on the 400 ms LVGL tick.
- Display: new `ip` field (`DISPLAY_IP_LEN` 16) on
  `display_device_cfg_t`, persisted in NVS `lcdmon` as `d%d_ip`, validated
  as IPv4 dotted-quad (empty allowed) in `settings_valid_ip()`, exposed
  as `FIELD_DEVICE_IP` in the Edit-device UI. Invalid stored IPs are
  cleared on load. Controls tab gains Ping and Restart buttons and an
  IP/status line; Restart uses a red confirmation dialog (reusing
  `dialog_ok()`).
- Inverter: enable PSRAM (`CONFIG_SPIRAM=y`, OCT, 80 MHz, `USE_MALLOC`,
  `XIP_FROM_PSRAM`) in `sdkconfig.defaults` so `syslog_client_init()`
  allocations (queue, work buffers, 6 KiB task stack) succeed — the
  syslog task previously failed deterministically and `GET /syslog_status`
  reported `sent=0`. `main/syslog_client.c` now logs
  `largest_free_internal` / `largest_free_psram` on allocation failures
  to distinguish SPIRAM-disabled from fragmentation.
- Bump both `DISPLAY_VERSION` (`display/main/ui_common.h`) and
  `ESPGROWATT_VERSION` (`main/config.h`) to `1.2.11`, and the six
  `main/web_ui.c` header versions and the mockup header. Mockup adds the
  IP field and Ping/Restart buttons in Controls.

## 1.2.10 — 2026-12-27

- Fix display MQTT intermittent failure in `display/main/mqtt_mon.c` only:
  `MQTT_EVENT_DISCONNECTED` now reuses the existing `s_next_retry_ms`
  backoff mechanism with a fixed 5 s disconnect backoff (no
  `s_start_failures` increment), so `mqtt_mon_poll()` does not retry
  `start_client()` immediately while Wi-Fi is still reconnecting
  (`esp_wifi_connect()` on disconnect is immediate by design).
  `mqtt_mon_poll()` also defers `start_client()` until Wi-Fi has been
  connected for 3 s (`WIFI_STABLE_MS`, tracked from the first poll that
  sees `wifi_app_connected()`), and `reset_start_backoff()` clears both
  backoff and Wi-Fi stability tracking on successful start, pause, or
  apply. `record_start_failure()` and the `start_client()` logs now
  include `heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)`
  (`largest_free_internal`) alongside `free_internal`/`free_heap`, so
  future captures show whether the largest contiguous internal block,
  not total free, constrains the upstream 6,144-byte MQTT worker task.
  No change to `buffer.size` (8192), `s_payload[6144]`, or the upstream
  task stack, and no change to the inverter MQTT client. The
  `display/patches/mqtt_client_psram.patch` is still not applied (no
  clean component override in ESP-IDF 5.5.6); documented only.
  Bump both `DISPLAY_VERSION` (`display/main/ui_common.h`) and
  `ESPGROWATT_VERSION` (`main/config.h`) to `1.2.10`, and the six
  `main/web_ui.c` header versions and the mockup header.

## 1.2.9 — 2026-12-27

- Replace the home header `"n / pages"` indicator with one 16×16 circular
  dot per enabled device (config order, `enabled && growatt[0]`), keyed by
  device slot index in `home_state.device_dots`. Dots are filled by
  `state_color(model_view_state())` — green `LIVE`, amber `STALE`, red
  `FAULT` / `OFFLINE` — and get a 2 px `COL_TEXT` border when their device
  is on the current home page; `refresh_home()` updates fill and border
  every 400 ms tick. Tapping a dot jumps to the page containing that device
  (`enabled_index / settings_home_count()`) without opening the card.
  No `"n / pages"` label remains; dots are shown even on single pages.
  Bump both `DISPLAY_VERSION` (`display/main/ui_common.h`) and
  `ESPGROWATT_VERSION` (`main/config.h`) to `1.2.9`, and the six
  `main/web_ui.c` header versions and the mockup header.

## 1.2.8 — 2026-12-27 (`add9f10`, `6d58357`)

- Fix syslog stack-overflow boot loop in both projects: remove stack-local `record[2048]` / `sd[512]` / `msg[352]` from `syslog_client_log_v()`; heap-allocate work buffers once in `syslog_client_init()` via `syslog_alloc_work_buffers()` (PSRAM, `MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT`) and reuse under `syslog_lock_queue()`; write directly into the 256-byte queue entry (`SYSLOG_QUEUE_LEN 256`, `s_work_msg` = `SYSLOG_QUEUE_LEN - 160` = 96 B, `s_work_sd` = 512 B) with explicit truncation handling.
- Port `ota_finalize` to the inverter: `esp_ota_begin()`, `esp_ota_end()`, and `esp_ota_set_boot_partition()` now run from a 16 KiB internal-DRAM finalizer task (blocking, 30 s timeout, abort on timeout); `esp_ota_write()` stays on the httpd task. Inverter `web_ui_init()` sets only `stack_size = 32768` with no `MALLOC_CAP_SPIRAM`.
- Add Syslog Settings card to the inverter Web UI (between MQTT and Wi-Fi): `renderSyslog()` / `saveSyslog()` fetch `GET /syslog_status` and save via `POST /syslog_config`; no reboot.
- `6d58357`: correct `SYSLOG_QUEUE_LEN` to 256 B (32 × 256 B) in v1.2.8 docs and code comments.

## 1.2.7 — 2026-12-27

- Bump both `ESPGROWATT_VERSION` and `DISPLAY_VERSION` to `1.2.7` for consistency. Inverter: Syslog Settings card. Display: header/mockup version only, no UI change.

## 1.2.6 — 2026-12-27

- Bump both versions to `1.2.6` for consistency. Display already had an `ota_finalize` task; inverter gains one (see 1.2.8 entry for final implementation). Syslog build fix in both `syslog_client.c`: `sd` work buffer raised 192 → 512 B, Msg ID format changed `MSG-%06u` → `MSG-%06lu`; queue entry remains 256 B.

## 1.2.5 — 2026-12-27 (`454d0c7`)

- Add RFC 5424 Structured Data to syslog in both projects: real Proc ID (last two MAC bytes as 4 hex digits, never `-`), monotonic `MSG-%06lu` Msg ID, and one `[syslog@32473 level="..." tag="..." host="..." port="..."]` element before the MSG. Previously emitted `- - -` with no Structured Data.

## 1.2.4 — 2026-12-27 (`34ce651`)

- Fix `syslog_scrub()` infinite loop in both projects: only redact a key immediately followed by `=`, advance past the redacted value instead of rescanning from the message start; bounded iteration cap (32). Guard the inverter `settings_load()` syslog-host migration with the app_state mutex (created before `settings_load()`, `app_state_mutex_created()` guard).

## 1.2.3 — 2026-12-27

- Fix syslog RFC 5424 severity/priority mapping: DEBUG `<15>1`, INFO `<14>1`, WARN `<12>1`, ERROR `<11>1` (facility 1), unknown levels default to WARN. Previously hardcoded `<10>1` for every message.

## 1.2.2 — 2026-12-27

- Change syslog default host from `logs.arctosweblabs.gr` to `10.0.0.2` in both projects; migrate a stored legacy default host on first boot after the update (only when exactly the legacy default; custom hosts untouched). Display adds `POST /syslog_config` (no PIN, LAN only, port 1–65535) alongside `GET /syslog_status`.

## 1.2.1 — 2026-12-27

- Forward INFO/DEBUG to syslog (default level INFO=1) alongside WARN/ERROR, via `syslog_client_info()` / `syslog_client_debug()`; throttled `parse_metrics()` / `refresh_home()` diagnostics. Inverter: `POST /syslog_config` / `GET /syslog_status`.

## 1.2.0 — 2026-12-27 (`3362de3`)

- Add RFC 5424 UDP syslog (`SYSLOG_ENABLED=1`) to both projects. Fix syslog `s_started` race: set `s_started` before `xTaskCreateWithCaps()` and no longer exit on `!s_started`. Fix display OTA begin on PSRAM httpd task by moving `esp_ota_begin()` into the internal-DRAM `ota_finalize` task. Move version display from footer to the right side of the header menu on all six inverter pages (`/version` driven).

## 1.1.21 — 2026-12-27 (`e90d75b`)

- Fix `%.0f%%` int-format bug in display `parse_metrics()` / `refresh_home()`: `(int)lroundf(...)` passed to `%.0f%%` (expects `double`) printed `0%` always and corrupted the following `metrics_ms` value. Use `%d%%` with the integer argument.

## 1.1.20 — 2026-12-27

- Diagnostic logging only: log `LoadPercent` / `Epv1_today_H` / `Eop_dischrToday_H` and computed self-sufficiency with `metrics_ms` in `parse_metrics()`, and log `metrics_fresh`, snapshot `load_pct` / `today_kwh` / `load_today_kwh` and computed `ss` in `refresh_home()`.

## 1.1.19 — 2026-12-27

- Display: `grid_today_kwh` sums `Eac_chrToday_H` + `Eac_dischrToday_H` for total grid import today; `refresh_home()` shows `-` instead of frozen values when metrics are older than `METRICS_STALE_MS` (60 s).

## 1.1.18 — 2026-12-27

- Display view 1 only: remove AVG CELL / CELL DIFF / MIN-MAX health strip (views 2/3 keep `home_health_row()`).

## 1.1.17 — 2026-12-27

- Display view 1 redesign: current SOLAR/CONSUMPTION/GRID (W), today SOLAR/CONSUMPTION/GRID TODAY (kWh), and BATTERY (SOC icon + power) / SELF-SUFFICIENCY / LOAD% (coloured blue/green/red by `LoadPercent`).

## 1.1.16 — 2026-12-26 (`317624e`)

- Display: clear `s_started` on MQTT disconnect, log subscriptions/metrics; mark P0/P1 done (`77ab5bf`).

## 1.1.15 — 2026-12-26 (`32dfe92`)

- Display: add compact extra/flow/health to view 3, retain SOC, fix cell tiles / Welcome (P1-4).

## 1.1.14 — 2026-12-26 (`cc27edd`, `1ddb69a`)

- Inverter: add `FAILSAFE_OUTPUT` (Wi-Fi failsafe re-enable on STA failure only, `holding[0] == 0x0100`, throttled 30 s), cut AP retry reboot from 30 minutes to 5 minutes. Lock `g_state` / `s_write_*` in httpd handlers and `settings_save_*()`.

## 1.1.13 — 2026-12-26 (`54168c4`)

- Both: add 15 s task watchdog fed only by a dedicated high-priority heartbeat task. Inverter: `ENABLE_WRITE_TEST=1`, stamp six page footers.

## 1.1.12 — 2026-12-26 (`b9d15ee`, `733cbbc`)

- Inverter: fix broker connect — init after `settings_load`, preserve credentials, MQTT 3.1.0. Display: bounds-check `selected`/`edit_slot`, fix `model_enqueue_topic` lengths.

## 1.1.11 — 2026-12-26 (`16e615c`)

- Display: enable bootloader rollback, fix `ota_finalize` timeout.

## 1.1.10 — 2026-12-26 (`bd24123`)

- Inverter: JK notify timeout, MQTT enabled gate, publish-lock fixes (P1-9/P1-10).

## 1.1.9 — 2026-12-26 (`bd24123`)

- Inverter: JK notify timeout, MQTT enabled gate (P1-9).

## 1.1.8 — 2026-12-26 (`e8b3d80`)

- Inverter: defer MQTT until Wi-Fi ready, fix double-init crash-loop (P1-8).

## 1.1.7 — 2026-12-26 (`beb3391`)

- Inverter: validate MQTT topic prefixes on `POST /mqtt_config` (reject empty/colliding, warn on bare defaults), add warning/suggestion fields to `GET /mqtt_status`, flag default `test1234` password (P1-5).

## 1.1.6 — 2026-12-26 (`7e4b4c6`)

- Inverter: explicit MQTT reconnect/backoff (5 s → 10 s → 30 s), retained offline JK state (P1-3).

## 1.1.5 — 2026-12-26 (`1ddb69a`)

- Both: lock `g_state` / settings in httpd/UI handlers, protect `s_write_*` with a single lock (P1-2).

## 1.1.4 — 2026-12-26 (`d132671`)

- Inverter: write echo/header-scan protection, global 900 ms gap, partial-chunk staleness handling (P1-1).

## 1.1.3 — 2026-12-26 (`54168c4`)

- Both: 15 s task watchdog heartbeat (P0-5).

## 1.1.2 — 2026-12-26 (`256fa8a`)

- Inverter: enforce `ENABLE_WRITE_TEST` on write paths (P0-4).

## 1.1.1 — 2026-12-26 (`581b2fa`)

- Inverter: bounds-check `modbus_transaction`, fix `url_decode` OOB (P0-3).

## 1.1.0 — 2026-12-26 (`8e5cf1e`)

- Inverter: truncate JK cell display to `cell_count`; bump version to 1.1.0. Display: home-count paging, swipe fix, reversal, circular paging (`e40d761`).

## 1.0.11 — 2026-12-26 (`9946720`)

- Display: fix httpd/MQTT startup failures, em dash glyph.

## 1.0.9 — 2026-12-26 (`f2578a3`)

- Display: add OTA, show assigned STA IP.

## 1.0.8 — 2026-12-26 (`1e7cd6f`)

- Display: reserve detail/info/more heights to stop clipping in view 1.

## 1.0.7 — 2026-12-26 (`d36bdcc`)

- Display: enrich single-device home screen, fix spacing.

## 1.0.1 — 2026-12-26 (`039e685`)

- Display: colour battery charging green / discharging red.

## 1.0.0 — 2026-12-26 (`e755189`)

- Display: introduce `v1.0.0` version in header (gray).

## Pre-1.0.0 display work — 2025/2026-12-25

- Display: stop 0% SOC on non-SOC JK messages (`70414e4`); banner alignment fixes (`392b268`, `e9f7034`, `a759bd7`); stale threshold ~1 min (`4e95fef`); boot-loop fixes — move model queue to PSRAM (`b3d7202`), guard queue mutex takes (`7717701`), decouple MQTT callback from LVGL (`24486c9`); dot animation work (`62432a3`, `5f5fd64`, `106a210`); refactor P1–P4 into `logic.c` / per-screen structs (`7e091b3`, `0100d9a`, `46a5acf`, `f9ff06f`, `e7303e2`, `bab88ec`, `57b98a7`, `7863e38`, `927a82c`, `de1165f`).

## Documentation audit

- `b78c7b9`: audit documentation against code and add project-manager delegation rules.
- `5ccd2af` / `0adeff7`: add distribution expert / Git expert delegation and commit policy.
