# OTA

Dual partitions `ota_0` / `ota_1` (see `partitions.csv`, `sdkconfig.defaults`).

## Upload

`POST /ota` with the `.bin` firmware as the body. The request needs `Content-Length`. A device PIN must already be set, and the request must send header `X-ESPGrowatt-Pin`.

Handler (`ota_handler` in `web_ui.c`):

1. Get next update partition (`esp_ota_get_next_update_partition`).
2. `polling_pause()` (halts UART/Modbus activity without saving polling off) before `esp_ota_begin()`.
3. Read chunks with `httpd_req_recv`, retry receive timeouts, and require the full `Content-Length`.
4. `esp_ota_end()`, `esp_ota_set_boot_partition()`, then `esp_restart()`.

On begin/write/end/incomplete failure: abort, `polling_resume()`, return error text.
After startup finishes, `esp_ota_mark_app_valid_cancel_rollback()` confirms the
new image. A crash during startup can roll back to the previous slot.
HTTP OTA writes only the app image, so a device whose bootloader was not
reflashed with rollback enabled will not roll back until that bootloader
is installed.

## Display (v1.1.3)

The display now has dual `ota_0` / `ota_1` partitions (3 MB each) plus
`otadata`, in `display/partitions.csv` (kept `nvs` offset 0x9000 — size
shrunk 0x6000→0x4000 to fit `otadata` 0xd000/0x2000 before `phy_init`
0xf000/0x1000, and `ota_0`/`ota_1` aligned to 0x10000/0x310000; total
≤ 8 MB). The ~1.6 MB display firmware
fits in a 3 MB OTA partition. `GET /version` and `POST /ota` are served
by `display/main/ota_http.c`, mirroring `web_ui.c`. The display has no
global device PIN, so display OTA is unauthenticated (LAN only) and
`POST /ota` stops MQTT polling (`mqtt_mon_pause_polling()`) before
`esp_ota_begin()`, then `esp_ota_end()` / `esp_ota_set_boot_partition()`
and reboots. After startup, `esp_ota_mark_app_valid_cancel_rollback()`
confirms the new image, and the boot log reports the running partition.
First install is still `idf.py -p /dev/ttyACM0 flash` from `display/`;
do not flash the root inverter build to `ttyACM0`. In v1.0.11, `ota_http.c`
increased the httpd task stack to 32768 (matching `main/web_ui.c`) and
allocated it in PSRAM (`MALLOC_CAP_SPIRAM`), since free internal heap at
boot is only ~15 KiB — below even a 16 KiB internal stack — so the default
internal allocation failed with `ESP_ERR_HTTPD_TASK`; it also logs the
`esp_err_t` from `httpd_start()` and URI registration, so a failure is
diagnosable from the serial log; MQTT error/disconnect/start failures are
likewise logged in `mqtt_mon.c`. In v1.1.0 the home screen pages enabled
devices by the `home_count` NVS setting (1, 2, or 4 per page, default 4),
with left/right swipe paging. In v1.1.1, swipe paging was fixed: the home
card disables gesture bubbling so LVGL gesture events reach the card, and
press/release tracking pages only on a dominant-horizontal movement beyond
40 px, distinguishing a swipe from a tap. In v1.1.2 the swipe direction
was reversed (left swipe -> next page, right swipe -> previous page) and
`home_page_step()` animates the rebuilt home body sliding in from +/-160 px
to x=0 over 300 ms ease-out. In v1.1.3 home paging is circular:
`home_page_step()` applies `delta` modulo `pages` via `home_next_page()`
in `logic.c`, wrapping last -> first and first -> last, while preserving
the swipe animation direction, `swipe_suppress_click`, and the
"n / pages" indicator.

## Inspect

`GET /version` returns `{"version": ..., "ui": ..., "partition": ...,
"offset": ..., "size": ...}` for the running partition.

## Known issues

OTA over the Wi-Fi AP is unreliable: `curl` uploads of ~847 KB can return
`exit 55`/`52`/`56`, `OTA end failed`, and the device may reboot or stay
on `ota_0`/`ota_1`. Retry repeatedly — do not assume a code bug.
