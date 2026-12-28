# Architecture

## Overview

ESP32-S3, ESP-IDF 5.5.6, native C. Replaces the octal-ip WiFi-F dongle
as the factory dongle: the inverter's USB-A port is RS-232 (SP3232), not
USB/TTL, so the ESP talks RS-232 via an HW-027 MAX3232 module over UART1.

## Modules

| File | Role |
|---|---|
| `main/main.c` | `app_main`, UART init, Wi-Fi AP, polling task, NimBLE host + JK-BMS tasks, MQTT auto-start; watchdog ISR flag |
| `main/boot_diag.c/.h` | Boot diagnostics (partition/ota_state, `boot_count`, `rollback_count`, deferred health marking, last-panic record) |
| `main/panic_capture.c` | `__wrap_esp_panic_handler()` — records last panic in NVS before the original handler reboots |
| `main/state.c/.h` | Shared `app_state_t`, `g_state`, polling control (`s_polling_enabled`, `s_poll_requested`), mutex, log ring |
| `main/settings.c/.h` | NVS persistence (see [persistence.md](persistence.md)) |
| `main/error_log.c/.h` | Named Growatt and JK-BMS error text, SNTP clock, and the last 5 errors kept in NVS |
| `main/growatt_modbus.c/.h` | Modbus RTU TX/RX, CRC-16, raw capture, write helpers |
| `main/growatt_decode.c/.h` | `growatt_state_t`, status text, output/charge config, battery type text |
| `main/jk_bms_ble.c/.h` | JK-BMS BLE only (NimBLE scan/connect/GATT/parse, `jk_bms_host_task`, `jk_bms_ble_task`) |
| `main/mqtt_client_app.c/.h` | `esp_mqtt_client` wrapper (publish status/metrics, JK-BMS, holding; subscribe commands) |
| `main/web_ui.c/.h` | HTTP server handlers (dashboard, status.json, poll, write, controls, MQTT, Settings, JK-BMS, OTA) |
| `main/tcp_debug.c/.h` | TCP debug server on port 1234 |
| `main/config.h` | Pins, baud, AP defaults, `MODBUS_SWAP_TX_RX`, `ENABLE_WRITE_TEST` |
| `sdkconfig.defaults` | Custom dual-OTA partition table, NimBLE BLE-only |

## Boot sequence (inverter, `main/main.c` `app_main()`)

1. `esp_netif_init()`, `esp_event_loop_create_default()`,
   `nvs_flash_init()` (on failure, erase and retry; settings fall back
   to defaults if it still fails)
2. `app_state_init()` — defaults, then `settings_load()` (NVS over
   defaults), then checked `xSemaphoreCreateMutex()` for
   `app_state` / `s_write_*`; `boot_diag_init()` (1.3.0-rc9: running/next
   partition, `ota_state`, `boot_count`, `rollback_count`, persisted
   `last_panic`) and `error_log_init()` / `watchdog_init()` (15 s task
   watchdog, `watchdog_heartbeat_task` priority 13; heartbeat logs reset
   deltas / diagnostics, `esp_task_wdt_isr_user_handler()` sets a deferred
   flag only — no re-entering `esp_task_wdt_print_triggered_tasks()` in ISR
   context) follow
3. CRC self-test (`01 03 00 00 00 01` -> `0x0A84`)
4. `init_uart()`, `init_wifi()` — if STA is enabled and an SSID is stored,
   retry that join `STA_RECONNECT_MAX` (8) times every
   `STA_RECONNECT_GAP_MS` (2000 ms) before the recovery AP (via
   `wifi_monitor_task`, started next). After a successful join, a later
   disconnect is retried the same way. The recovery AP reboots after
   `AP_STA_RETRY_REBOOT_MS` (5 minutes). With no STA config, stay on
   the AP. SNTP starts after STA gets an IP (`error_clock_start()`).
5. `wifi_scan_init()` and `wifi_monitor_task` (priority 8) — STA
   reconnect / AP fallback and 5-minute AP retry reboot
6. `web_ui_init()`, `tcp_debug_start()`
7. `polling_task` (reads input 0-97 and holding 0-112 in Modbus chunks;
   calls `mqtt_client_service()` / `inverter_write_service()`)
8. NimBLE host task (`nimble_port_init()` /
   `nimble_port_freertos_init(jk_bms_host_task)`) + `jk_bms_ble_task`
   (6144-byte stack, priority 8)
9. MQTT auto-start deferred until Wi-Fi STA has an IP (or AP fallback):
   `app_main()` marks a start pending only; `mqtt_client_service()`
   (polling task) calls `mqtt_client_start()` when `mqtt_client_wifi_ready()`.
10. `boot_diag_start_health_check()` (1.3.0-rc9): deferred health check
    marks valid only after the first successful poll + MQTT connect, or
    a graceful no-inverter poll timeout (`poll_failures > 0`, no panic
    since boot, MQTT connected), or a 60 s fallback (health_ok=false calls
    `esp_ota_mark_app_invalid_rollback_and_reboot()`). The task never
    returns — `vTaskDelete(NULL)` after marking exactly once (rc8
    returned and aborted, `IllegalInstruction` pc `0x40383e8c`); a
    failed rollback leaves the device running instead of rebooting.
    No immediate `esp_ota_mark_app_valid_cancel_rollback()` in `app_main()`.
    During OTA, `polling_task` no longer calls `mqtt_client_service()`
    (`mqtt_client_pause_polling()` gates it, JK-BMS BLE defers scans).
     **Panic-flow audit (1.3.0-rc9):** `app_main()` order is
     `boot_diag_init()` → `watchdog_init()` → `ota_finalize_start()` →
     `init_uart()` → `init_wifi()` → `syslog_client_init()` →
     `polling_task` → `jk_bms_ble_task` → `mqtt_client_mark_start_pending()`
     → `boot_diag_start_health_check()`. The rc8 panic loop was a
     lock-held `ESP_LOG` in `mqtt_client_service()`, fixed by unlocking
     before logging (see `docs/mqtt.md`); no other `portENTER_CRITICAL`/
     mutex section in `polling_task`, `poll_once()`, `wifi_monitor_task()`
     or `jk_bms_ble.c` logs inside its critical section.
    `polling_task` subscribes to the TWDT and feeds it every loop
    iteration; Modbus reads are non-blocking (`uart_get_buffered_data_len()`
    + `uart_read_bytes(..., 0)` + `vTaskDelay(1)`) and flush via
    `modbus_flush_input_bounded()` (100 ms / 64-byte cap), so a missing
    inverter times out gracefully (MB_ERR_TIMEOUT, `modbus_online=false`,
    `failure_count++`) instead of starving the idle task / TWDT. The
    first poll is delayed 2 s for Wi-Fi/MQTT/HTTP readiness.

## Boot sequence (display, `display/main/main.c` `app_main()`)

1. `nvs_flash_init()` (erase on `ESP_ERR_NVS_NO_FREE_PAGES` /
   `ESP_ERR_NVS_NEW_VERSION_FOUND`), then `settings_init()`,
   `model_init()`, `mqtt_mon_init()`, `boot_diag_init()` (1.3.0-rc9:
   `boot_count` / `rollback_count` / `last_panic`), `watchdog_init()`
   (15 s, priority 11)
2. `ota_finalize_start()` — created **early**, before LVGL / `net_task`
   exhaust internal heap, because `esp_ota_end()` /
   `esp_ota_set_boot_partition()` need a 16 KiB internal-DRAM stack
3. LCD / LVGL: `waveshare_esp32_s3_rgb_lcd_init()`, backlight on,
   `esp_lv_adapter_init()` (16 KiB LVGL adapter task, `stack_in_psram=true`),
   register display / touch, `esp_lv_adapter_start()`, `ui_start()`
   under the LVGL lock
4. `wifi_app_start()` (STA-only, immediate reconnect on disconnect) and
   `ota_http_start()` (httpd task stack 32768 bytes, PSRAM)
5. `net_task` (16384 bytes, PSRAM via `xTaskCreateWithCaps`) —
   `mqtt_mon_poll()` + `model_process_queue()` every 500 ms
6. `boot_diag_start_health_check()` (1.3.0-rc9: 15 s time-based deferred
   health marking), `LCD monitor v1.3.0-rc9 ready`

## Polling control

Centralized in `state.c`: `s_polling_enabled` / `s_poll_requested`.
`polling_start()` / `polling_stop()` persist via `settings_save_polling()`.
`polling_pause()` / `polling_resume()` halt UART for OTA and raw diagnostics
without writing NVS. HTTP: `POST /poll_start`, `POST /poll_stop`,
`POST /poll` (request once), all PIN-protected. TCP: `START`, `STOP`,
`POLL` after `PIN`, and `POLLING` without a PIN. OTA pauses polling
before `esp_ota_begin()`.

## State

`app_state_t` (state.h):

- `growatt` (`growatt_state_t`: `input[128]` for 0-97, `holding[113]` for 0-112, `poll_successes`, `poll_failures`, `last_poll_duration_ms` — diagnostic counters exposed via `GET /status.json`)
- `modbus` (`modbus_client_t`)
- `jk_bms` (`jk_bms_ble_t` with `jk_bms_state_t` — cell voltages, SOC, temps, errors)
- `mqtt_client` (`mqtt_client_t`) + `mqtt_host/user/password/topic/jk_bms_topic`
- `wifi_ssid/password/channel/max_sta/enabled`
- `poll_interval_ms` (persisted, default `POLL_INTERVAL_MS` = 5000)
- `device_id` (persisted header name, empty by default)
- `device_pin` (persisted control PIN, empty until set)
- Log ring `log_lines[32]`, mutex.

## Include-path note

`mqtt_client_app.h` is included as `<mqtt_client.h>` for the IDF header;
the local wrapper is `mqtt_client_app.h`/`mqtt_client_app.c`.
