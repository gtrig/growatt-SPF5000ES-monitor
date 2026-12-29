# Architecture

## Overview

ESP32-S3, ESP-IDF 5.5.6, native C. Replaces the octal-ip WiFi-F dongle
as the factory dongle: the inverter's USB-A port is RS-232 (SP3232), not
USB/TTL, so the ESP talks RS-232 via an HW-027 MAX3232 module over UART1.

## Modules

| File | Role |
|---|---|
| `main/main.c` | `app_main`, UART init, Wi-Fi AP, polling task, NimBLE host + JK-BMS tasks, MQTT auto-start; watchdog ISR flag |
| `main/boot_diag.c/.h` | Boot diagnostics (partition/ota_state, `boot_count`, `rollback_count`, deferred health marking, last-panic record, RTC breadcrumb, syslog boot-report replay) |
| `main/panic_capture.c` | `__wrap_esp_panic_handler()` — stores last panic in `.rtc_noinit` RAM only (no syslog/locks/heap/NVS); NVS persist is deferred to `boot_diag_init()` |
| `main/syslog_client.c/.h` | RFC 5424 UDP syslog; 32 × 256 B PSRAM queue; worker starts after `settings_load` and `init_wifi` |
| `main/state.c/.h` | Shared `app_state_t`, `g_state`, polling control (`s_polling_enabled`, `s_poll_requested`), mutex, log ring |
| `main/settings.c/.h` | NVS persistence (see [persistence.md](persistence.md)) |
| `main/error_log.c/.h` | Named Growatt and JK-BMS error text, SNTP clock, and the last 5 errors kept in NVS |
| `main/growatt_modbus.c/.h` | Modbus RTU TX/RX, CRC-16, raw capture, write helpers |
| `main/growatt_decode.c/.h` | `growatt_state_t`, status text, output/charge config, battery type text |
| `main/jk_bms_ble.c/.h` | JK-BMS BLE only (NimBLE scan/connect/GATT/parse, `jk_bms_host_task`, `jk_bms_ble_task`). 1.3.2-rc6: `jk_bms_trend_update()` fills provisional `time_to_full_h` / `time_to_empty_h` from ≥2 samples when a slope exists and data is fresh; `trend_valid` remains the strict confidence flag (≥10 samples, ≥300 s, \|slope\| ≥ 0.1 %/h). 1.3.2-rc9: MQTT publishes those hour fields whenever JK is fresh. 1.3.2-rc10: provisional hours require \|slope\| ≥ 0.1 %/h; non-finite or > 1000 h results stay -1 |
| `main/mqtt_client_app.c/.h` | `esp_mqtt_client` wrapper (publish status/metrics, JK-BMS, holding; subscribe commands). 1.3.2-rc9: ETA topics publish provisional or strict hours whenever JK is fresh; `-1` / `-1` when there is no estimate. 1.3.2-rc10: MQTT publish rejects non-finite / > 1000 h values |
| `main/web_ui.c/.h` | HTTP server handlers (dashboard, status.json, poll, write, controls, MQTT, Settings, JK-BMS, OTA). Serves `/app.css`, `/app.js`, and `/i18n.js`. Dashboard HTML puts the Inverter power flow graph first after the header; the connection banner sits under that card; the three summary cards sit at the bottom of the flow card. 1.3.2-rc8: `max_open_sockets=10`, `lru_purge_enable=true`; 120 s OTA timeouts unchanged; httpd stack 32768 internal |
| `main/web/i18n.js` | Web UI English/Greek strings. Header language select has no visible Language label and persists `espgrowatt_lang` in a cookie. Greek strings keep the English word inverter |
| `main/tcp_debug.c/.h` | TCP debug server on port 1234. 1.3.2-rc8: client `SO_RCVTIMEO` 60 s; idle/stuck client is closed. Command set unchanged |
| `main/config.h` | Pins, baud, AP defaults, `MODBUS_SWAP_TX_RX`, `ENABLE_WRITE_TEST` |
| `sdkconfig.defaults` | Custom dual-OTA partition table, NimBLE BLE-only. 1.3.2-rc8: `CONFIG_LWIP_MAX_SOCKETS=20`, `CONFIG_LWIP_TCPIP_TASK_STACK_SIZE=4096` |

## Boot sequence (inverter, `main/main.c` `app_main()`)

1. `esp_netif_init()`, `esp_event_loop_create_default()`,
   `nvs_flash_init()` (on failure, erase and retry; settings fall back
   to defaults if it still fails)
2. `app_state_init()` — defaults, then checked
   `xSemaphoreCreateMutex()` for `app_state`, then `settings_load()`
   (NVS over defaults), then `mqtt_client_init()`, then checked
   `xSemaphoreCreateMutex()` for `s_write_*`
3. `boot_diag_init()` (running/next partition, `ota_state`,
   `boot_count`, `rollback_count`, persisted `last_panic`,
   previous-boot RTC breadcrumb; serial log only), then
   `error_log_init()`, `watchdog_init()` (15 s task watchdog,
   `watchdog_heartbeat_task` priority 13; heartbeat logs reset
   deltas / diagnostics and refreshes the RTC breadcrumb;
   `esp_task_wdt_isr_user_handler()` sets a deferred flag only — no
   re-entering `esp_task_wdt_print_triggered_tasks()` in ISR
   context), then `ota_finalize_start()` (16 KiB internal-DRAM stack)
4. CRC self-test (`01 03 00 00 00 01` -> `0x0A84`)
5. `init_uart()`, `init_wifi()` — `init_wifi()` does not wait for STA
   IP. If STA is enabled and an SSID is stored, `wifi_monitor_task`
   (started after syslog) retries that join `STA_RECONNECT_MAX` (8)
   times every `STA_RECONNECT_GAP_MS` (2000 ms) before the recovery
   AP. After a successful join, a later disconnect is retried the
   same way. The recovery AP reboots after `AP_STA_RETRY_REBOOT_MS`
   (5 minutes). With no STA config, stay on the AP. SNTP starts
   after STA gets an IP (`error_clock_start()`).
6. `syslog_client_init()` — syslog still starts only after
   `settings_load` and `init_wifi`. `app_main()` does not enqueue the
   boot report here. The worker later calls `boot_diag_syslog_report()`
   on the first ungated loop (`mqtt_client_wifi_ready()` true and not
   paused; AP mode counts as ready), before draining later queued
   messages. Then `wifi_scan_init()` and `wifi_monitor_task`
   (priority 8) — STA reconnect / AP fallback and 5-minute AP retry
   reboot
7. `web_ui_init()`, `tcp_debug_start()`
8. `polling_task` (16384-byte stack, priority 10; reads input 0-97
   and holding 0-112 in Modbus chunks; calls `mqtt_client_service()` /
   `inverter_write_service()`; updates the RTC breadcrumb with
   `polling` / `poll_off` / `modbus`)
9. NimBLE host task (`nimble_port_init()` /
   `nimble_port_freertos_init(jk_bms_host_task)`) + `jk_bms_ble_task`
   (8192-byte stack, priority 8)
10. MQTT auto-start deferred until Wi-Fi STA has an IP (or AP fallback):
   `app_main()` marks a start pending only; `mqtt_client_service()`
   (polling task) calls `mqtt_client_start()` when `mqtt_client_wifi_ready()`.
11. `boot_diag_start_health_check()` (1.3.0-rc9): deferred health check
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
     `boot_diag_init()` → `error_log_init()` → `watchdog_init()` →
     `ota_finalize_start()` → CRC self-test → `init_uart()` →
     `init_wifi()` → `syslog_client_init()` → `wifi_scan_init()` →
     `wifi_monitor_task` → `web_ui_init()` → `tcp_debug_start()` →
     `polling_task` → `jk_bms_ble_task` →
     `mqtt_client_mark_start_pending()` → `boot_diag_start_health_check()`.
     Syslog still starts only after `settings_load` and `init_wifi`.
     `init_wifi()` does not wait for STA IP. The 1.3.2-rc5 boot report
     is emitted by the syslog worker on the first ungated loop
     (`mqtt_client_wifi_ready()` true and not paused; AP mode counts
     as ready), before draining later queued messages, so it is not
     sitting in the drop-oldest queue during the Wi-Fi wait. Early
     `syslog_client_*` calls (watchdog init, CRC, Wi-Fi join) still
     happen before syslog start and can increment `dropped_not_started`.
     After the `.231` OTA of `1.3.2-rc5`, device counters showed
     syslog sending after boot; collector content was not readable,
     so the boot_diag syslog lines were not observed on the collector.
     After the later `.231` OTA of `1.3.2-rc6`, `GET /version`
     returned `ui` `1.3.2-rc6`, `partition` `ota_0`, `boot_count`
     2525, `health_ok` true. An extra reboot then raised
     `boot_count` to 2526. HTTP later recovered after an earlier
     reset window. Around 11:07–11:09 HTTP/TCP-debug accepted then
     RST while ping and MQTT continued; at 11:14 HTTP recovered
     without a reboot on the same rc6 boot (`boot_count` 2526).
     The stall matches lwIP socket / httpd session exhaustion;
     exact occupancy was not dumped. After that rc6 recovery
     snapshot, `.231` later answered `GET /version` with `ui`
     `1.3.2-rc8`, `partition` `ota_1`, `boot_count` 2527. This
     PM session did not run that OTA. Shortly after,
     `/version` timed out once, then the device was on
     `boot_count` 2528. That rc8 snapshot `GET /version` succeeded: `ui`
     `1.3.2-rc8`, `partition` `ota_1`, `boot_count` 2528,
     `health_ok` true. Concurrent 8× `GET /version` all returned
     HTTP 200. A long soak of the socket fix was not run. The
     extra reboot 2527 → 2528 was later identified from syslog as
     `reset=interrupt watchdog(5)`. Current source
     is `1.3.3`. After rc10 verification on `.231` (`ui`
     `1.3.2-rc10`, `ota_1`, `boot_count` 2535), final `1.3.2`
     was deployed. Source `1.3.3` was OTA'd to `.231`, then
     `.232`, then display `.230`.
     Live `.231` `GET /version` (2026-12-29 15:29):
     `version` `v1.1.14-20-g3e58de0`, `ui` `1.3.3`,
     `partition` `ota_0`, `boot_count` 2554, `rollback_count` 3,
     `ota_state` 2, `health_ok` true, `health_reason`
     `first successful poll + MQTT connected`,
     `last_panic_count` 0. First final boot was 2551. During
     the 120 s hold `boot_count` rose 2551 → 2552; later
     rechecks found 2553, then 2554 between 15:26 and 15:27.
     From 15:27 through 15:29 `boot_count` stayed 2554,
     `health_ok` true, `ota_state` 2. The extra reboots
     2551 → 2554 are unexplained; `last_panic_count` stayed 0.
     `.232` `GET /version`: `ui` `1.3.3`,
     `ota_0`, `boot_count` 32, `health_ok` true, `version`
     `v1.1.14-20-g3e58de0`. A 60 s hold kept 32.
     After the earlier rc9 OTA, boots 2530–2534 were
     interrupt-watchdog resets. Historical IWDT reboots remain a
     known open issue; the interrupt-off path is not proven.
     HTTP `last_panic_count` stays 0 because IWDT does not persist
     the NVS panic record. The 1.3.2 tree is committed as
     `c1f3e3d`.
     The rc8 panic loop was a lock-held `ESP_LOG` in
     `mqtt_client_service()`, fixed by unlocking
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
4. `wifi_app_start()` (STA-only, immediate reconnect on disconnect),
   `device_ping_init()`, `syslog_client_init()` (after `settings_init()`
   and `wifi_app_start()`), then `ota_http_start()` (httpd task stack
   32768 bytes, PSRAM)
5. `net_task` (16384 bytes, PSRAM via `xTaskCreateWithCaps`) —
   `mqtt_mon_poll()` + `model_process_queue()` every 500 ms
6. `boot_diag_start_health_check()` (1.3.0-rc9: 15 s time-based deferred
   health marking). Source boot log is
   `LCD monitor v1.3.3 ready`. Source
   `DISPLAY_VERSION` is `1.3.3`. Live display `.230` currently
   reports `ui` `1.3.3`, `ota_1`, `boot_count` 708,
   `health_ok` true, `version` `v1.1.14-20-g3e58de0-dirty`.
   LCD layout was not visually confirmed.
   LCD layout was not visually confirmed.
   View 1 shows load % under CONSUMPTION and an ETA FULL /
   ETA EMPTY / ETA block from MQTT ETA topics + the 60 s
   `estimate_valid` gate; views 2/3 keep `soc_sub`. Inverter
   source `1.3.3` publishes those topics whenever JK is
   fresh, including provisional hours, and rejects absurd hours.
   Display `battery_estimate_minutes()` rejects non-finite /
   `> 1000` h MQTT values.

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
- `jk_bms` (`jk_bms_ble_t` with `jk_bms_state_t` — cell voltages, SOC, temps, errors, trend hour fields / `trend_valid`)
- `mqtt_client` (`mqtt_client_t`) + `mqtt_host/user/password/topic/jk_bms_topic`
- `wifi_ssid/password/channel/max_sta/enabled`
- `poll_interval_ms` (persisted, default `POLL_INTERVAL_MS` = 5000)
- `device_id` (persisted header name, empty by default)
- `device_pin` (persisted control PIN, empty until set)
- Log ring `log_lines[32]`, mutex.

## Include-path note

`mqtt_client_app.h` is included as `<mqtt_client.h>` for the IDF header;
the local wrapper is `mqtt_client_app.h`/`mqtt_client_app.c`.
