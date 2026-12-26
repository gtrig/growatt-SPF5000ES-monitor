# ESPGrowatt LCD monitor

Standalone Waveshare ESP32-S3-Touch-LCD-7 firmware. The panel is 800×480
with a GT911 touch controller. This project lives beside the inverter
firmware and does not change `main/`.

The approved layout is in [`ui/lcd_monitor_mockup.html`](ui/lcd_monitor_mockup.html).

## Version

The home header shows the display firmware version as `ESPGrowatt v1.1.3`
(`DISPLAY_VERSION` in `main/ui_common.h`). The boot log prints
`LCD monitor v1.1.3 ready`. Bump `DISPLAY_VERSION` on every display firmware
change, mirroring the inverter's `ESPGROWATT_VERSION`.

## What it does

* Boots the RGB panel, then Wi-Fi station mode
* On first boot (`first_boot` = no saved Wi-Fi SSID or no saved MQTT host),
  walks through Wi-Fi (scan), one shared MQTT broker, and up to four saved
  devices. After setup, the Settings gear opens the `SETUP_MAIN` landing
  page showing the current Wi-Fi, broker, and device count; each can be
  edited directly without re-running the first-setup wizard and without a
  Wi-Fi scan. Broker edits commit only on “Save broker” and Wi-Fi edits
  commit only on “Join network”; in first-boot mode those actions advance
  to the next wizard step (MQTT / devices), and in post-setup mode they
  return to `SETUP_MAIN`. Back from `SETUP_MAIN` returns to Home.
* Each device has a name, Growatt prefix, optional JK-BMS prefix, command
  PIN, and an enabled flag. Enabled Growatt prefixes must be unique, and
  enabled JK prefixes must be unique. An empty JK prefix means no BMS.
* Subscribes to `<growatt>/#` and `<jk>/#` for every enabled device
* Shows an all-devices overview, then a device dashboard with Overview,
  Inverter, Battery, and Controls. The overview uses a full-page layout
  for one device, two tall columns for two devices, and a filled grid for
  three or four devices. In v1.1.0 the home screen pages enabled devices
  by the `home_count` setting (1, 2, or 4 per page, default 4): `home_page_count()`
  in `logic.c` computes `ceil(configured / count)` pages, and the view
  per page is selected from the number of cards on that page (1 → view 1,
  2 → view 2, ≥3 → view 3). Swiping left/right on a home card pages
  through the remaining devices (with a header "n / pages" indicator),
  and the last partial page uses the view for its card count. In v1.1.1
  the card disables LVGL gesture bubbling (so gesture events reach the
  card) and tracks press/release: a dominant-horizontal movement beyond
  40 px pages, while a tap opens the device, with `swipe_suppress_click`
  suppressing the trailing click after a swipe. In v1.1.2 the swipe
  direction was reversed: a swipe LEFT (negative `dx` / `LV_EVENT_GESTURE_LEFT`)
  now goes to the next page and a swipe RIGHT to the previous page, and
  `home_page_step()` animates the newly rebuilt home body sliding in from
  +/-160 px to x=0 over 300 ms (ease-out) instead of an instant rebuild.
  In v1.1.3 home paging is circular: `home_page_step()` applies `delta`
  modulo `pages` via the pure `home_next_page()` helper in `logic.c`, so
  swiping past the last page wraps to page 0 and swiping past the first
  page wraps to the last page. The animation uses the raw swipe delta
  (not the wrapped page difference), preserving slide direction on wraps.
  The `swipe_suppress_click` lifecycle, the "n / pages" indicator, and the
  v1.0.8/v1.1.0/v1.1.1/v1.1.2 height fixes are preserved.
* Overview uses the same solar / grid / inverter / load / battery power-flow
  map as the web dashboard. The battery node, home battery power, and the
  Battery tab use green for charging and red for discharging.
* Home views are selected by the number of cards on the current page (the
  `home_count` setting slices enabled devices into pages): one card uses
  view 1 (full-page single card), two use view 2 (two tall columns), and
  three or four use view 3 (filled grid). View 1 shows SOLAR TODAY / LOAD TODAY /
  BATTERY, the AVG CELL / CELL DIFF / MIN-MAX health strip, and a GRID /
  INVERTER / ENERGY TOTAL detail row, plus `info` (inverter temperature)
  and `more` (output/charge/BMS age) as single-line CLIP rows. The green
  flow-story and bottom status lines were removed from view 1 in v1.0.7.
  In v1.0.8 the detail row reserves an explicit 80 px height (min 72) for
  its caption/value/sub-label content and `info`/`more` are fixed at 20 px,
  so the GRID/INVERTER/ENERGY TOTAL sub-labels and the info/more rows no
  longer clip at the card bottom; the extra and health rows flex-grow to
  absorb the remaining free space and the card's 12 px bottom padding is
  the internal bottom margin. Views 2 and 3 keep their flow/note rows.
* Growatt metrics older than 60 seconds (`METRICS_STALE_MS`) are stale and
  JK-BMS data older than 60 seconds (`JK_FRESH_MS`) is stale on the display.
  The inverter's own JK-BMS `online` flag still uses 15 s.
* Controls send PIN-protected MQTT commands to the selected device:
  polling start/stop, poll now, output on/off, and reboot. Output and
  reboot ask for a stronger confirm. The Inverter tab sets output source
  priority. The Battery tab switches JK-BMS charge, discharge, and
  emergency mode.
* Wi-Fi, broker, devices, and PINs are stored in NVS namespace `lcdmon`
* The `SETUP_MAIN` Settings landing page shows the current home display
  count ("Show <n> per page") alongside the assigned STA IP, and opens
  `SETUP_HOME_COUNT` to change `home_count` (1, 2, or 4) — saved
  immediately to NVS `lcdmon`.
* The `SETUP_MAIN` Settings landing page shows the assigned STA IP
  (`wifi_app_ip()`) as `Wi-Fi: <SSID> - <IP>` when connected (plain ASCII
  hyphen; the em dash U+2014 is not in the Montserrat 14 glyph range), and
  `No IP` when not connected. The inverter Settings page likewise shows
  `wifi-current`/`wifi-sta` with the assigned IP in STA and AP modes.
* In v1.0.11, `ota_http.c` increased the httpd task stack to 32768 (matching
  `main/web_ui.c`) and allocated it in PSRAM (`MALLOC_CAP_SPIRAM`), since
  the `net_task` stack was likewise allocated in PSRAM in `main.c` for the
  same internal-heap reason, fixing `net_task` never running and hence no
  MQTT polling.
  free internal heap at boot is only ~15 KiB — below even a 16 KiB internal
  stack — so the default internal allocation failed with
  `ESP_ERR_HTTPD_TASK` and `httpd_start` failed every boot, leaving
  `GET /version`/`POST /ota` unreachable. It also logs the `esp_err_t` from
  `httpd_start()` and URI registration.
  MQTT `ERROR`/`DISCONNECTED`/init/start failures are likewise logged in
  `mqtt_mon.c` for serial diagnosis.
* Dual OTA partitions (introduced in v1.0.9): `nvs` 0x9000/0x4000 (shrunk from
  0x6000 to fit `otadata` before `phy_init`), `phy_init` 0xf000/0x1000,
  `otadata` 0xd000/0x2000, `ota_0` 0x10000/0x300000 and
  `ota_1` 0x310000/0x300000 (3 MB each, `ota_0`/`ota_1` aligned to
  0x10000 as required for app partitions). The current firmware (~1.6 MB)
  fits in a 3 MB OTA partition. `GET /version` returns
  `version`/`ui`/`partition`/`offset`/`size`; `POST /ota` (Content-Length
  required, no global device PIN on the display — LAN only) stops MQTT
  polling before `esp_ota_begin()`, then `esp_ota_end()` /
  `esp_ota_set_boot_partition()` and reboots. After startup,
  `esp_ota_mark_app_valid_cancel_rollback()` confirms the new image.
  Do not flash the root inverter build to `ttyACM0`.

## Build

```bash
source /home/gtrig/esp/esp-idf/export.sh
cd /home/gtrig/Projects/Personal/Arduino/ESPGrowatt/display
idf.py build
```

## Flash

First install only:

```bash
idf.py -p /dev/ttyACM0 flash
```

Subsequent updates are via OTA over the LAN (build from `display/`,
`curl -T display/build/ESPGrowattDisplay.bin http://<display-ip>/ota`,
then verify with `GET /version`). Do not flash the root inverter build
to `ttyACM0` and do not OTA the display from a different project.

Use the serial port that enumerates for the Waveshare board. After the
first flash, complete setup on the touchscreen. The broker address and
port are whatever the inverters already publish to. Each device PIN is
the PIN configured on that inverter.

## Settings stored on the panel

| Key | Meaning |
|---|---|
| `wifi_ssid`, `wifi_pass` | Station credentials |
| `mqtt_host`, `mqtt_port`, `mqtt_user`, `mqtt_pass`, `mqtt_tls` | Shared broker |
| `home_count` | Devices per home page: 1, 2, or 4 (default 4) |
| `dN_name`, `dN_g`, `dN_jk`, `dN_pin`, `dN_en` | Device slot `N` from 0 to 3 |

Defaults before the first save: MQTT port 1883, TLS off, `home_count` 4,
and one enabled device named `Inverter 1` with prefixes `growatt` and
`jk-bms`. The inverter recovery-AP broker is not baked in.
