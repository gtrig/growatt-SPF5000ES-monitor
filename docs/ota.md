# OTA

> **Detailed source for OTA.** This file is the single source for the
> OTA upload/finalizer/pop-up implementation. `AGENTS.md`,
> `display/README.md`, and `docs/README.md` contain only summaries of
> this section — do not duplicate OTA paragraphs there; update this
> file first and keep the summaries in sync.

Dual partitions `ota_0` / `ota_1` (see `partitions.csv`, `sdkconfig.defaults`).

## Upload (inverter)

`POST /ota` with the `.bin` firmware as the body. The request needs
`Content-Length`. A device PIN must already be set, and the request
must send header `X-ESPGrowatt-Pin`.

Handler (`ota_handler` in `web_ui.c`):

1. Get next update partition (`esp_ota_get_next_update_partition`).
2. `polling_pause()` (halts UART/Modbus activity without saving polling
   off) and `syslog_client_pause(true)` before `ota_finalize_begin_ota()`
   (which runs `esp_ota_begin()` from the internal-DRAM `ota_finalize`
   task, blocking with a 30 s timeout; on timeout the pending state is
   cleared and the handle is aborted).
3. Read chunks with `httpd_req_recv`, retry receive timeouts, and
   require the full `Content-Length`; `esp_ota_write()` runs on the
   httpd task.
4. `ota_finalize_begin()` (which runs `esp_ota_end()` /
   `esp_ota_set_boot_partition()` from the internal-DRAM finalizer
   task, blocking with a 30 s timeout; on timeout the pending state is
   cleared and the handle is aborted), then `esp_restart()`.

On begin/write/end/incomplete failure: abort, `polling_resume()`,
`syslog_client_pause(false)`, return error text. `ota_finalize_start()`
is created early in `app_main()` before `web_ui_init()`; `web_ui_init()`
sets only `stack_size = 32768` (internal DRAM) and does not set
`MALLOC_CAP_SPIRAM`. After startup finishes,
`esp_ota_mark_app_valid_cancel_rollback()` confirms the new image.
A crash during startup can roll back to the previous slot. HTTP OTA
writes only the app image, so a device whose bootloader was not
reflashed with rollback enabled will not roll back until that bootloader
is installed.

## Display

The display has dual `ota_0` / `ota_1` partitions (3 MB each) plus
`otadata`, in `display/partitions.csv` (nvs 0x9000/0x4000,
`phy_init` 0xf000/0x1000, `otadata` 0xd000/0x2000, `ota_0`
0x10000/0x300000, `ota_1` 0x310000/0x300000; total ≤ 8 MB). The ~1.6 MB
display firmware fits in a 3 MB OTA partition. `GET /version` and
`POST /ota` are served by `display/main/ota_http.c`, mirroring
`web_ui.c`. The display has no global device PIN, so display OTA is
unauthenticated (LAN only) and `POST /ota` stops MQTT polling
(`mqtt_mon_pause_polling()`) before `ota_finalize_begin_ota()` (which
runs `esp_ota_begin()` from the internal-DRAM `ota_finalize` task),
then `esp_ota_end()` / `esp_ota_set_boot_partition()` (also run from
`ota_finalize`, not the PSRAM-backed httpd task) and reboots. After
startup, `esp_ota_mark_app_valid_cancel_rollback()` confirms the new
image, and the boot log reports the running partition. Display
bootloader rollback is enabled: `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`
is set in `display/sdkconfig.defaults`, so a failed boot rolls back to
the previous slot. On a 30 s `ota_finalize_begin()` timeout, pending
handle/partition state is cleared and the handle is aborted via
`esp_ota_abort()`.

`esp_ota_begin()`, `esp_ota_end()` / `esp_ota_set_boot_partition()` run
from the internal-DRAM `ota_finalize.c` task (16 KiB internal stack,
created early in `app_main()` before LVGL/net_task), not from the
PSRAM-backed httpd task, because with
`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y` `esp_ota_begin()` ->
`esp_mmu_map()` -> `esp_cache_freeze_caches_disable_interrupts()` asserts
a DRAM stack pointer (as does `esp_image_verify()` for `esp_ota_end()`).
`ota_http.c` calls `ota_finalize_begin_ota()` (blocking, 30 s timeout)
before the upload loop; `mqtt_mon_pause_polling()` clears
`s_started`/`s_connected` and destroys the client, so no MQTT activity
occurs during begin/finalize. `esp_ota_write()` still runs in the
httpd task. If `ota_finalize_begin()` times out waiting (30 s) for the
finalizer, it clears `s_pending_handle`/`s_pending_partition` and
aborts the handle via `esp_ota_abort()`; `ota_finalize_begin_ota()` on
timeout clears `s_pending_begin_partition` and returns `ESP_ERR_TIMEOUT`;
`ota_finalize_task()` checks the `xSemaphoreGive()` return and logs
failure.

The display httpd task stack is 32768 bytes and allocated in PSRAM
(`MALLOC_CAP_SPIRAM`), since free internal heap at boot is only ~15 KiB.
The inverter httpd task (`main/web_ui.c` `web_ui_init()`) is different:
it sets only `stack_size = 32768` (internal DRAM) and does not set
`MALLOC_CAP_SPIRAM`. `httpd_start()` and URI-registration `esp_err_t`s
are logged, and MQTT `ERROR`/`DISCONNECTED`/init/start failures are
likewise logged in `mqtt_mon.c`. Selected OTA events (upload,
`ota_finalize_begin_ota`, end, httpd start, finalize OK / free_internal)
are forwarded to syslog via `syslog_client_info()`.

The LVGL adapter task (16 KiB) is moved to PSRAM (`stack_in_psram = true`
in `main.c`), freeing enough internal heap for the upstream MQTT worker
task (6,144-byte internal-DRAM stack, plain `xTaskCreate` /
`xTaskCreatePinnedToCore`, no `MALLOC_CAP_SPIRAM`). `mqtt_mon.c` logs
free internal/heap before `esp_mqtt_client_init()`/`esp_mqtt_client_start()`
and backs off 5 s -> 10 s -> 30 s on repeated failures instead of
retrying every 500 ms. The upstream `WithCaps` patch is stored at
`display/patches/mqtt_client_psram.patch` but is not applied by default
(no clean component override exists for the IDF mqtt component).

`POST /ota` shows a centred, non-dismissible OTA popup while the upload
is in progress: `ota_http.c` sets `ui_set_ota_updating(true)` (flag only,
no LVGL access from the httpd task) before `ota_finalize_begin_ota()`,
after `mqtt_mon_pause_polling()`. The 400 ms LVGL tick in `ui.c` renders a
full-screen dim overlay with a centred panel. The overlay absorbs touches
and blocks navigation until the flag is cleared on an OTA abort/failure
or the device reboots (fresh boot resets the flag). A progress bar under
the text lines shows the upload percentage: `ota_http.c` sets a
flag-only `ui_set_ota_progress()` counter after each successful
`esp_ota_write()` (computed as `received * 100 / Content-Length`,
clamped 0..100), and `ui_set_ota_finalizing()` while
`ota_finalize_begin()` runs, holding the bar at 100% with a "Verifying
firmware..." status. The 400 ms LVGL tick updates the bar
(`lv_bar_set_value`, 560x260 panel) from the volatile counters, never
from the httpd task; aborts reset them via `ota_popup_abort()`.

First install is `idf.py -p /dev/ttyACM0 flash` from `display/`; do not
flash the root inverter build to `ttyACM0`.

## Display OTA slowness (1.3.0-rc10)

The `1.3.0-rc9` display OTA took ~4 m 17 s to upload 1,683,568 bytes
(~6.5 kB/s; the first attempt aborted at 379,983 bytes in ~127 s at
~1.75 kB/s, `OTA receive ended early`, with ping RTT 1,081–1,400 ms and
33% loss to 192.168.8.230). The root cause is a weak Wi-Fi link, not
flash writes: 1,440-byte chunks arrived every ~200–300 ms, so
`httpd_req_recv()` was starved by a 4 KiB buffer and a low-priority
(httpd 3, below `net_task` 5) httpd task, while the 400 ms LVGL tick
kept refreshing the home/device screens under the OTA popup. `PS_NONE`
was already set, `mqtt_mon_pause_polling()` and `syslog_client_pause(true)`
already stop MQTT/syslog traffic, and `device_ping` already gates on
`mqtt_mon_is_paused()`, so no other Wi-Fi traffic competes during
`ota_handler()`.

1.3.0-rc10 therefore (display only; inverter unchanged except the
version bump):
- `display/main/wifi_app.c`: log STA RSSI via `esp_wifi_sta_get_ap_info()`
  on `IP_EVENT_STA_GOT_IP` (the `WIFI_EVENT_STA_CONNECTED` event carries
  no RSSI) and `wifi_event_sta_disconnected_t.rssi` on disconnect, with
  SSID/BSSID/channel; expose `wifi_app_rssi()` for the OTA start log.
- `display/main/ota_http.c`: raise `config.task_priority` from 3 to 8
  (above `net_task` at 5, below the watchdog heartbeat at 11), enlarge the
  static receive buffer from 4096 to 8192 bytes, keep `recv`/`send`
  timeouts at 120 s. Log `elapsed_ms`/`bps` after each `esp_ota_write()`
  and total `duration`/`avg_bps` at `OTA end OK`, plus `wifi_connected`/
  `rssi`/`ip` at OTA start, so a slow OTA can be told apart between
  TCP/RTT/loss and flash-write latency.
- `display/main/ui.c` / `ui_flow.c`: the 400 ms `on_tick` skips
  clock/home/device refreshes while the OTA popup is active (popup-only
  refresh via `refresh_ota_popup()`), and the 40 ms `on_flow` timer is
  paused via the new `ui_ota_updating()` getter. The popup and its
  flag-only progress updates are preserved.
- The inverter's `main/web_ui.c` OTA handler is unchanged except the
  header version bump.

Expected throughput on a healthy link is ~60–100 kB/s (1.68 MB in
~17–28 s) vs ~1.75–6.5 kB/s on the weak-link measurements above. A
slow OTA now reports `OTA received ... elapsed=... bps=...` in the
serial log and syslog, so the next diagnosis is RSSI + bps, not a
flash-write guess.

## Deferred health marking (1.3.0-rc9)

`esp_ota_mark_app_valid_cancel_rollback()` is **not** called from `app_main()`
after startup. `boot_diag_start_health_check()` creates a health-check task
that marks the running image valid only after the first successful poll and
MQTT connect (inverter), or 15 s after startup (display). If neither is met, a 60 s fallback calls
`esp_ota_mark_app_invalid_rollback_and_reboot()` (health_ok=false,
`health_reason` recorded in NVS) instead of marking the image valid.
**1.3.0-rc9:** the health-check task never returns — it calls
`vTaskDelete(NULL)` after `boot_diag_mark_valid()` (exactly once, guarded by
`s_mark_valid_done`). Returning from the task in rc8 aborted it
(`FreeRTOS: Task "health_check" should not return`, `IllegalInstruction`
pc `0x40383e8c` via `panic_abort`). On the inverter, a graceful no-inverter
poll timeout (`poll_failures > 0`, `failure_count` increasing, `Response
timeout (raw=0 bytes)`, MQTT connected) is health evidence, not a crash:
it marks valid only when no panic was captured since boot
(`boot_diag_panic_ram_get()` generation unchanged). If the rollback in
`boot_diag_mark_valid(false)` fails (`ESP_ERR_OTA_ROLLBACK_INVALID_STATE`
/ "Rollback is not possible", e.g. already on `ota_0`), it logs a warning,
persists health, and leaves the device running — no reboot, no abort.
A panic before health marking rolls back. `boot_diag_init()` logs
running/next partition, `ota_state` (including `PENDING_VERIFY`
explicitly), `boot_count`, `rollback_count` (detected when the running
partition differs from the last recorded one and the previous boot did
not mark valid), and the persisted `last_panic` record before marking.
In 1.3.0-rc9 the IWDT timeout is raised to 3000 ms (was 800 ms with
SPIRAM) so a legit 900 ms gap + 1000 ms response poll completes
before the interrupt watchdog fires. The panic handler stores the
record in `.rtc_noinit`
(volatile RAM only; normal `.bss` is cleared on reboot — the rc4 RAM
record was lost before `boot_diag_init()` could read it). `boot_diag_init()`
persists it to NVS (generation dedup) and logs it before any health
marking. A no-inverter Modbus timeout is a recoverable timeout, not a
panic: `read_header_scan()` / `read_exact()` poll non-blockingly
(`uart_read_bytes(..., 0)` + `vTaskDelay(10)`) and return after
`MODBUS_RESPONSE_TIMEOUT_MS`. `esp_ota_end()` frees the handle via its
cleanup path on success and failure, so the finalizer must not call
`esp_ota_abort()` after `end()`; `esp_ota_set_boot_partition()` failures
after a successful `end()` are logged and do not abort either.

**Panic-flow audit (1.3.0-rc9):** every OTA failure path in `ota_handler()`
resumes polling, MQTT, JK-BMS and syslog before returning; the success
path does not resume before `esp_restart()`. `mqtt_client_pause_polling()`
releases the handle under `mqtt_lock` and clears pending/started/reconnect
state; `mqtt_client_service()` and publish helpers are no-ops/refused
while paused. `ota_finalize.c` uses a short-lived request semaphore and
never logs inside a critical section. The `1.3.0-rc6` panic was a
`mqtt_client_service()` lock-held log, not an OTA path (see `docs/mqtt.md`).

## Inspect

`GET /version` returns `{"version": ..., "ui": "1.3.0", "partition": ...,
"offset": ..., "size": ..., "boot_count": ..., "rollback_count": ..., "ota_state": ...,
"health_ok": ..., "health_reason": ..., "last_panic_count": ..., "last_panic_reason": ...,
"last_panic_task": ..., "last_panic_pc": ..., "last_panic_uptime_ms": ...}` for the
running partition (both projects are versioned `1.3.0`). `GET /status.json`
(inverter) adds `boot_count`, `rollback_count`, `ota_state`, `mark_valid_done`,
`health_ok`, `health_reason`, and `last_panic_*` fields.

## Known issues

OTA over the Wi-Fi AP is unreliable: `curl` uploads of ~847 KB can
return `exit 55`/`52`/`56`, `OTA end failed`, and the device may reboot
or stay on `ota_0`/`ota_1`. Retry repeatedly — do not assume a code bug.

Display OTA: `curl -T` sends PUT and the display `POST /ota` handler
rejects it with `405 Method Not Allowed`; use
`curl -X POST --data-binary @display/build/ESPGrowattDisplay.bin`.
POST uploads have stalled after ~64 KB to ~790 KB (server closing the
connection / `exit 56`), and a full upload can reset the device while
`GET /version` still reports the previous partition — i.e. the new image
did not mark valid and rolled back. The flaky link (intermittent
`GET /version` timeouts, ping 20-66% loss) is the most likely cause;
retry and confirm the partition swap before declaring success. In
1.3.0, slowness on a weak link (RTT ~1 s, 33% loss, ~1.75–6.5 kB/s)
is mitigated by raising the httpd task priority, enlarging the receive
buffer, and pausing LVGL refreshes during OTA (see above); diagnose
further uploads with the new `OTA received ... elapsed_ms/bps` and
`wifi_app_rssi()` logs, and expect ~60–100 kB/s on a healthy link.
