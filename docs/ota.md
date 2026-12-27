# OTA

> **Detailed source for OTA.** This file is the single source for the
> OTA upload/finalizer/pop-up implementation. `AGENTS.md`,
> `display/README.md`, and `docs/README.md` contain only summaries of
> this section — do not duplicate OTA paragraphs there; update this
> file first and keep the summaries in sync.

Dual partitions `ota_0` / `ota_1` (see `partitions.csv`, `sdkconfig.defaults`).

## Upload

`POST /ota` with the `.bin` firmware as the body. The request needs `Content-Length`. A device PIN must already be set, and the request must send header `X-ESPGrowatt-Pin`.

Handler (`ota_handler` in `web_ui.c`):

1. Get next update partition (`esp_ota_get_next_update_partition`).
2. `polling_pause()` (halts UART/Modbus activity without saving polling off) and `syslog_client_pause(true)` before `ota_finalize_begin_ota()` (which runs `esp_ota_begin()` from the internal-DRAM `ota_finalize` task, blocking with a 30 s timeout; on timeout the pending state is cleared and the handle is aborted).
3. Read chunks with `httpd_req_recv`, retry receive timeouts, and require the full `Content-Length`; `esp_ota_write()` runs on the httpd task.
4. `ota_finalize_begin()` (which runs `esp_ota_end()` / `esp_ota_set_boot_partition()` from the internal-DRAM finalizer task, blocking with a 30 s timeout; on timeout the pending state is cleared and the handle is aborted), then `esp_restart()`.

On begin/write/end/incomplete failure: abort, `polling_resume()`, `syslog_client_pause(false)`, return error text. `ota_finalize_start()` is created early in `app_main()` before `web_ui_init()`; `web_ui_init()` sets only `stack_size = 32768` (internal DRAM) and does not set `MALLOC_CAP_SPIRAM`.
After startup finishes, `esp_ota_mark_app_valid_cancel_rollback()` confirms the
new image. A crash during startup can roll back to the previous slot.
HTTP OTA writes only the app image, so a device whose bootloader was not
reflashed with rollback enabled will not roll back until that bootloader
is installed.

## Display

The display has dual `ota_0` / `ota_1` partitions (3 MB each) plus
`otadata`, in `display/partitions.csv` (nvs 0x9000/0x4000, `phy_init`
0xf000/0x1000, `otadata` 0xd000/0x2000, `ota_0` 0x10000/0x300000,
`ota_1` 0x310000/0x300000; total ≤ 8 MB). The ~1.6 MB display firmware
fits in a 3 MB OTA partition. `GET /version` and `POST /ota` are served
by `display/main/ota_http.c`, mirroring `web_ui.c`. The display has no
global device PIN, so display OTA is unauthenticated (LAN only) and
`POST /ota` stops MQTT polling (`mqtt_mon_pause_polling()`) before
`ota_finalize_begin_ota()` (which runs `esp_ota_begin()` from the
internal-DRAM `ota_finalize` task), then `esp_ota_end()` /
`esp_ota_set_boot_partition()` (also run from `ota_finalize`, not the
PSRAM-backed httpd task) and reboots. After startup,
`esp_ota_mark_app_valid_cancel_rollback()` confirms the new image, and
the boot log reports the running partition. Display bootloader rollback
is now enabled (v1.1.11): `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y` is
set in `display/sdkconfig.defaults` (matching the root project), so a
failed boot rolls back to the previous slot. It was not enabled before
v1.1.11 — do not claim rollback was previously enabled for the display.

`esp_ota_begin()`, `esp_ota_end()` / `esp_ota_set_boot_partition()` run
from the internal-DRAM `ota_finalize.c` task (16 KiB internal stack,
created early in `app_main()` before LVGL/net_task), not from the
PSRAM-backed httpd task, because with `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`
`esp_ota_begin()` -> `esp_ota_get_state_partition()` /
`esp_ota_invalidate_inactive_ota_data_slot()` -> `esp_mmu_map()` ->
`esp_cache_freeze_caches_disable_interrupts()` asserts a DRAM stack
pointer (as does `esp_image_verify()` for `esp_ota_end()`). `ota_http.c`
calls `ota_finalize_begin_ota()` (blocking, 30 s timeout) before the
upload loop; `mqtt_mon_pause_polling()` clears `s_started`/`s_connected`
and destroys the client, so no MQTT activity occurs during
begin/finalize. `esp_ota_write()` still runs in the httpd task. If
`ota_finalize_begin()` times out waiting (30 s) for the finalizer, it
clears `s_pending_handle`/`s_pending_partition` and aborts the handle via
`esp_ota_abort()`; `ota_finalize_begin_ota()` on timeout clears
`s_pending_begin_partition` and returns `ESP_ERR_TIMEOUT`; `ota_finalize_task()`
checks the `xSemaphoreGive()` return and logs failure.

The display httpd task stack is 32768 bytes and allocated in PSRAM
(`MALLOC_CAP_SPIRAM`), since free internal heap at boot is only ~15 KiB.
The inverter httpd task (`main/web_ui.c` `web_ui_init()`) is different:
it sets only `stack_size = 32768` (internal DRAM) and does not set
`MALLOC_CAP_SPIRAM`, so the inverter's `ota_finalize` task is required
for the freeze-sensitive `esp_ota_begin()` / `esp_ota_end()` /
`esp_ota_set_boot_partition()` calls. `httpd_start()` and
URI-registration `esp_err_t`s are logged, and MQTT
`ERROR`/`DISCONNECTED`/init/start failures are likewise logged in
`mqtt_mon.c`. In v1.2.1, selected OTA events (upload,
`ota_finalize_begin_ota`, end, httpd start, finalize OK / free_internal)
are also forwarded to syslog via `syslog_client_info()` (default INFO=1).

The LVGL adapter task (16 KiB) is moved to PSRAM (`stack_in_psram = true`
in `main.c`), freeing enough internal heap for the upstream MQTT worker
task (6,144-byte internal-DRAM stack, plain `xTaskCreate` /
`xTaskCreatePinnedToCore`, no `MALLOC_CAP_SPIRAM`). `mqtt_mon.c` logs
free internal/heap before `esp_mqtt_client_init()`/`esp_mqtt_client_start()`
and backs off 5 s -> 10 s -> 30 s on repeated failures instead of retrying
every 500 ms. The upstream `WithCaps` patch is stored at
`display/patches/mqtt_client_psram.patch` but is not applied by default
(no clean component override exists for the IDF mqtt component).

`POST /ota` shows a centred, non-dismissible OTA popup while the upload
is in progress: `ota_http.c` sets `ui_set_ota_updating(true)` (flag only,
no LVGL access from the httpd task) before `ota_finalize_begin_ota()`,
after `mqtt_mon_pause_polling()`. The 400 ms LVGL tick in `ui.c` renders a
full-screen dim overlay with a centred panel. The panel is centred with
flex alignment `LV_FLEX_ALIGN_CENTER` (main/cross/place). The warning
is a separate red (`COL_BAD`) `DO NOT TURN OFF` label on its own line,
separate from "The device is updating." and "The device will reboot
automatically". The overlay absorbs touches and blocks navigation until
the flag is cleared on an OTA abort/failure or the device reboots (fresh
boot resets the flag). A progress bar under the text lines shows the
upload percentage: `ota_http.c` sets a flag-only `ui_set_ota_progress()`
counter after each successful `esp_ota_write()` (computed as
`received * 100 / Content-Length`, clamped 0..100), and
`ui_set_ota_finalizing()` while `ota_finalize_begin()` runs, holding the
bar at 100% with a "Verifying firmware..." status. The 400 ms LVGL tick
updates the bar (`lv_bar_set_value`, 560x260 panel) from the volatile
counters, never from the httpd task; aborts reset them via
`ota_popup_abort()`.

First install is `idf.py -p /dev/ttyACM0 flash` from `display/`; do not
flash the root inverter build to `ttyACM0`.

## Inspect

`GET /version` returns `{"version": ..., "ui": "1.2.8", "partition": ...,
"offset": ..., "size": ...}` for the running partition (both projects
bumped together to 1.2.8 in v1.2.8 — the syslog stack overflow is fixed
in both projects: heap-allocated scratch buffers, no `record[2048]` on the
main-task stack; both projects bumped together to 1.2.7 in v1.2.7 — the display version is bumped for
consistency only, no display OTA/UI change; the inverter adds a Syslog
card to Settings in v1.2.7; both projects bumped together to 1.2.6 in
v1.2.6 — the display version is bumped for
consistency only, as the display already had an `ota_finalize` task; the
inverter gains `ota_finalize` in v1.2.6; v1.2.5 bumped both to 1.2.5;
v1.2.4 bumped both to 1.2.4; v1.2.3 bumped both to 1.2.3; v1.2.2
bumped both to 1.2.2; v1.2.1 bumped both to 1.2.1; v1.2.0 bumped both to
1.2.0). v1.2.4 fixes the `syslog_scrub()` infinite loop in both projects
(only redacts a key immediately followed by `=`, advances past the redacted
value instead of rescanning from the message start) and guards the inverter
`settings_load()` migration with the app_state mutex. v1.2.5 adds Structured
Data to the syslog record (real Proc ID, monotonic `MSG-%06lu` Msg ID, and
one `[syslog@32473 ...]` element before the MSG, so Sloggo decodes
`procId`/`msgId`/`structuredData` instead of `-`/`-`/`-`). The 1.2.6 syslog build fix (both `main/syslog_client.c` and `display/main/syslog_client.c`)
raises the `sd` work buffer 192 → 512 B, changes the Msg ID
format to `MSG-%06lu`, and does not grow the queue entry, which remains
256 B (`SYSLOG_QUEUE_LEN 256`). In v1.2.8 the `record[2048]` stack buffer is removed:
the record is written directly into the 256-byte queue entry via
`snprintf(s_queue[s_queue_tail], SYSLOG_QUEUE_LEN, ...)` with explicit
truncation handling, and all intermediate buffers are heap-allocated once
via `syslog_alloc_work_buffers()` in `syslog_client_init()` (`s_work_msg` is
`SYSLOG_QUEUE_LEN - 160` (96 B), `s_work_sd` is 512 B) and reused under
`syslog_lock_queue()`. v1.2.3 fixes the syslog
RFC 5424 severity/priority mapping (DEBUG `<15>1`, INFO `<14>1`, WARN
`<12>1`, ERROR `<11>1`, facility 1). v1.2.2 changes the syslog default host to `10.0.0.2`
and migrates a stored legacy `logs.arctosweblabs.gr` host on first boot
after the update.

## Known issues

OTA over the Wi-Fi AP is unreliable: `curl` uploads of ~847 KB can return
`exit 55`/`52`/`56`, `OTA end failed`, and the device may reboot or stay
on `ota_0`/`ota_1`. Retry repeatedly — do not assume a code bug.

Display OTA: `curl -T` sends PUT and the display `POST /ota` handler
rejects it with `405 Method Not Allowed`; use
`curl -X POST --data-binary @display/build/ESPGrowattDisplay.bin`.
POST uploads have stalled after ~64 KB to ~790 KB (server closing the
connection / `exit 56`), and a full upload can reset the device while
`GET /version` still reports the previous partition — i.e. the new image
did not mark valid and rolled back. The flaky link (intermittent
`GET /version` timeouts, ping 20-66% loss) is the most likely cause;
retry and confirm the partition swap before declaring success.
