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

## Inspect

`GET /version` returns `{"version": ..., "ui": ..., "partition": ...,
"offset": ..., "size": ...}` for the running partition.

## Known issues

OTA over the Wi-Fi AP is unreliable: `curl` uploads of ~847 KB can return
`exit 55`/`52`/`56`, `OTA end failed`, and the device may reboot or stay
on `ota_0`/`ota_1`. Retry repeatedly — do not assume a code bug.
