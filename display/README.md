# ESPGrowatt LCD monitor

Standalone Waveshare ESP32-S3-Touch-LCD-7 firmware. The panel is 800×480
with a GT911 touch controller. This project lives beside the inverter
firmware and does not change `main/`.

The approved layout is in [`ui/lcd_monitor_mockup.html`](ui/lcd_monitor_mockup.html).

> **Summary of display behaviour.** This README is a summary; OTA
> implementation detail lives in `docs/ota.md`, MQTT topic/payload
> detail in `docs/mqtt.md`, and boot/config detail in
> `docs/architecture.md` / `docs/configuration.md`. Do not duplicate
> those paragraphs here — update the linked doc first, then keep this
> summary in sync.

## Version

The home header shows the display firmware version as `ESPGrowatt v1.3.0`
(`DISPLAY_VERSION` in `main/ui_common.h`). The boot log prints
`LCD monitor v1.3.0 ready`. Bump `DISPLAY_VERSION` on every display firmware
change, mirroring the inverter's `ESPGROWATT_VERSION` (both are `1.3.0`).
The syslog queue is 32 × 256 B (`SYSLOG_QUEUE_LEN 256`, `s_work_msg`
`SYSLOG_QUEUE_LEN - 160` = 96 B, `s_work_sd` 512 B) with heap-allocated
work buffers and no `record[2048]` on the main-task stack.

## Syslog

The display sends RFC 5424 UDP syslog to Sloggo (no TLS/auth, no VPN).
Compile-time flag `SYSLOG_ENABLED` (1, `display/main/ui_common.h`;
documented in `display/sdkconfig.defaults` — no Kconfig option). Runtime
config is in NVS `lcdmon`: `syslog_enabled` (default true), `syslog_host`
(`10.0.0.2`), `syslog_port` (5514), `syslog_tag` (`ESPGrowattDisplay`),
`syslog_level` (default INFO=1). The `SETUP_SYSLOG` page in `ui_setup.c` (host/port/tag fields, enable
toggle, a 2-column grid of 36 px level buttons — 2 rows × 36 + 6 pad_row
= 78 px, 376 px total) saves via
`settings_save()` and refreshes the worker with
`syslog_client_update_config()`. `POST /syslog_config`
(`?host=&port=&tag=&enabled=&level=`, no PIN — LAN only) in `ota_http.c`
updates `settings_get()`, persists via `settings_save()`, and calls
`syslog_client_update_config()`. It validates `port` 1–65535.
`settings_init()` migrates a stored `logs.arctosweblabs.gr` host to
`10.0.0.2` on first boot only when the stored value is exactly the
legacy default.

Severity: the RFC 5424 priority is computed from the level in
`syslog_client_log_v()` as `(1 << 3) + severity` (facility 1):
DEBUG -> `<15>1` (severity 7), INFO -> `<14>1` (severity 6),
WARN -> `<12>1` (severity 4), ERROR -> `<11>1` (severity 3);
unknown levels default to WARN (`<12>1`).

Structured Data: the record is
`<priority>1 <timestamp> <hostname> <tag> <procId> <msgId> <structuredData> <msg>`,
e.g. `<14>1 2026-12-27T08:40:49Z aabbccddeeff ESPGrowattDisplay d34e MSG-000001
[syslog@32473 level="info" tag="ESPGrowattDisplay" host="10.0.0.2" port="5514"]
Hello, world`. Proc ID is the last two MAC bytes as 4 hex digits
(never `-`), Msg ID is a monotonic `MSG-%06lu` counter incremented
under the queue lock, and the single Structured Data element uses the
`name@32473` form with `level` as a human-readable name
(`debug`/`info`/`warn`/`error`), the configured `tag`/`host`/`port`,
escaping `"`/`\`/`]` in values per RFC 5424. Delivery: a bounded
PSRAM queue (32 x 256 B, drop-oldest) drained by a dedicated low-priority
task (PSRAM stack 6 KiB) using non-blocking `sendto()` (100 ms
`SO_SNDTIMEO`). Enqueue never blocks `net_task`, `mqtt_mon_poll()`, LVGL,
or the httpd task. The worker gates on `wifi_app_connected()` and
pauses on OTA (`mqtt_mon_is_paused()` / `syslog_client_pause()`). Backoff
on send/resolve failure: 5 s -> 10 s -> 30 s (capped). Forwarding is
INFO and above by default via `syslog_client_info()` /
`syslog_client_debug()` helpers — selected high-value events (watchdog,
running partition, net_task, LCD ready, SNTP, Wi-Fi scan/STA IP, MQTT
connected/subscribe_all/paused, `parse_metrics` / `refresh_home`
diagnostics throttled to once per 10 s per device, OTA begin/end/httpd,
finalize) — not every MQTT message. DEBUG (0) is available via the
`SETUP_SYSLOG` page. No Wi-Fi/MQTT passwords, device PINs, or MQTT
payloads are sent (the client scrubs `password=/passwd=/pin=/token=`
values and the default password `test1234`). `GET /syslog_status`
(no PIN, LAN only) reports `enabled`, `compile_enabled`, `host`,
`port`, `tag`, `level`, `sent`, `dropped`, `queued`.

## What it does

- Boots the RGB panel, then Wi-Fi station mode (STA-only: no AP fallback,
  no 30-minute reboot — on `WIFI_EVENT_STA_DISCONNECTED`, `wifi_app.c`
  calls `esp_wifi_connect()` immediately, with no retry counter or gap.
  The inverter instead falls back STA -> AP with 8 retries every 2 s
  (`STA_RECONNECT_MAX`/`STA_RECONNECT_GAP_MS`), then reboots after 5
  minutes (`AP_STA_RETRY_REBOOT_MS`). See `docs/configuration.md` and
  `docs/mqtt.md`.)
- On first boot (`first_boot` = no saved Wi-Fi SSID or no saved MQTT host),
  walks through Wi-Fi (scan), one shared MQTT broker, and up to four saved
  devices. After setup, the Settings gear opens the `SETUP_MAIN` landing
  page (v1.2.13) showing the current Wi-Fi, broker, syslog, home display
  and device count as a 2-column grid of compact 110 px cards (Montserrat
  14 title + single-line, dot-truncated status + 36 px button, pad 6 /
  pad_row 6; Wi-Fi + MQTT side by side, Syslog + Home display side by
  side, Devices full-width; 354 px total, no scroll). The grid is an
  explicit 226 px container with flex_align START and flex_grow(0)
  (as are the cards and body), so cards stay 110 px
  instead of stretching to the container height; each can be edited
  directly without re-running the first-setup wizard and without a Wi-Fi
  scan. Broker edits commit only on "Save broker" and Wi-Fi edits commit
  only on "Join network"; in first-boot mode those actions advance to the
  next wizard step (MQTT / devices), and in post-setup mode they return
  to `SETUP_MAIN`. Back from `SETUP_MAIN` returns to Home.
- Each device has a name, Growatt prefix, optional JK-BMS prefix, command
  PIN, and an enabled flag. Enabled Growatt prefixes must be unique, and
  enabled JK prefixes must be unique. An empty JK prefix means no BMS.
- Subscribes to `<growatt>/#` and `<jk>/#` for every enabled device
  (enabled prefixes must be unique — see `settings_prefixes_unique()`)
- Shows an all-devices overview, then a device dashboard with Overview,
  Inverter, Battery, and Controls. The overview uses a full-page layout
  for one device, two tall columns for two devices, and a filled grid for
  three or four devices.
- Home views are selected by the number of cards on the current page (the
  `home_count` setting slices enabled devices into pages): one card uses
  view 1 (full-page single card), two use view 2 (two tall columns), and
  three or four use view 3 (filled grid). `home_page_count()` in `logic.c`
  computes `ceil(configured / count)` pages (1, 2, or 4 per page, default
  4). Swiping left/right on a home card pages through the remaining
  devices, and the last partial page uses the view for its card count. The
  home header shows one 16×16 circular dot per enabled device (config
  order, `enabled && growatt[0]`), filled by `model_view_state()` via
  `state_color()`: green for `LIVE`, amber for `STALE`, red for `FAULT` /
  `OFFLINE`. Dots whose enabled-order index falls on the current page
  (`page_start <= enabled_index < page_start + page_count`) get a 2 px
  `COL_TEXT` border; other dots have no border. `refresh_home()` updates
  fill and border every 400 ms tick. Tapping a dot jumps directly to the
  page containing that device (`enabled_index / settings_home_count()`,
  rebuild + refresh + slide animation) without opening the device card.
  The dots are shown on every page, including single-page layouts; there
  is no `"n / pages"` indicator anymore. The card disables LVGL gesture
  bubbling so gesture events reach the card, and tracks press/release:
  a dominant-horizontal movement beyond 40 px pages, while a tap opens
  the device, with `swipe_suppress_click` suppressing the trailing click
  after a swipe. Swipe LEFT (negative `dx` / `LV_EVENT_GESTURE_LEFT`)
  goes to the next page and a swipe RIGHT to the previous page. Paging
  is circular: `home_page_step()` applies `delta` modulo `pages` via the
  pure `home_next_page()` helper in `logic.c`, so swiping past the last
  page wraps to page 0 and swiping past the first page wraps to the last
  page. The animation uses the raw swipe delta (not the wrapped page
  difference), preserving slide direction on wraps. `home_page_step()`
  animates the newly rebuilt home body sliding in from +/-160 px to x=0
  over 300 ms (ease-out) instead of an instant rebuild.
- Panic-flow audit (1.3.0-rc9): no log inside `portENTER_CRITICAL` / lock
  holds in `display/main/syslog_client.c`, `model.c`, `settings.c`,
  `ota_http.c`, `boot_diag.c` or `panic_capture.c`; the panic handler is
  ISR-safe (RAM-only) and defers NVS persistence to boot. The display's
  `GET /version` unreachable on `192.168.8.230` is an ARP-incomplete /
  network issue, not a panic loop. In 1.3.0-rc9, `health_check_task()` in
  `display/main/boot_diag.c` never returns — after `boot_diag_mark_valid()`
  (15 s time-based) it calls `vTaskDelete(NULL)` exactly once, and a failed
  `esp_ota_mark_app_invalid_rollback_and_reboot()` persists health and
  leaves the device running instead of aborting.
- Home header status icons (v1.3.0-rc9): the former Wi-Fi / MQTT text pills
  are now icon-only, non-clickable status indicators. Wi-Fi uses
  `LV_SYMBOL_WIFI` (0xF1EB) and MQTT uses `LV_SYMBOL_LOOP` (0xF079), the
  circular/loop symbol for the publish/subscribe loop, replacing the
  v1.2.15 `LV_SYMBOL_ENVELOPE` envelope, each rendered at Montserrat 16
  in a 24×24 box. `refresh_home()` recolours them every 400 ms —
  `COL_OK` (green) when `wifi_app_connected()` / `mqtt_mon_connected()`,
  `COL_BAD` (red) when down — with no text change. Clock, brand/version,
  device dots, and the Settings button are unchanged.
- Overview uses the same solar / grid / inverter / load / battery
  power-flow map as the web dashboard. The battery node, home battery
  power, and the Battery tab use green for charging and red for
  discharging.
- View 1 shows three rows: Row 1 (current W, 108 px) SOLAR /
  CONSUMPTION / GRID (`pv_w` / `load_w` / `ac_in`); Row 2 (today kWh,
  flex-grow) SOLAR TODAY / CONSUMPTION TODAY / GRID TODAY
  (`today_kwh` / `load_today_kwh` / `grid_today_kwh`, displayed as
  `%.1f kWh`; `grid_today_kwh` is total grid import today:
  `Eac_chrToday_H` (registers 56-57) + `Eac_dischrToday_H`
  (registers 64-65)); Row 3 (108 px) BATTERY (SOC icon + power) /
  SELF-SUFFICIENCY (`today_kwh / load_today_kwh * 100`, capped 0–100,
  `%`, `-` if `load_today_kwh == 0` or the snapshot is stale) / LOAD%
  (`LoadPercent`, `%d%%`, blue `COL_GRID` `< 20%`, green `COL_OK`
  `20–80%`, red `COL_BAD` `> 80%`, `-`/`COL_MUTED` when the snapshot is
  stale). `refresh_home()` guards current/today/LOAD% rows with a
  freshness check (`metrics_valid` and `now - metrics_ms <=
  METRICS_STALE_MS`, 60 s) instead of bare `metrics_valid`, so a stale
  snapshot shows `-` instead of a frozen old LOAD% / kWh; SOC retains
  its last good value greyed on stale. View 1 has no AVG CELL / CELL
  DIFF / MIN-MAX health strip, no GRID / INVERTER / ENERGY TOTAL detail
  row, and no flow-story / bottom status lines; view 2 keeps its
  flow/note rows. Values are Montserrat 28, captions Montserrat 14,
  with 6 px `pad_row`. `info` (inverter temperature) / `more`
  (output/charge/BMS age) as single-line CLIP rows are fixed at 20 px
  and the card's 12 px bottom padding remains the internal bottom margin.
  View 3 is the compact 204 px grid: it reuses view 2's extra/flow/health
  rows in 36 px form with Montserrat 14 values, a 24 px title and 48 px
  metrics, and drops the info/more/note tail. Views 2/3 keep their
  SOLAR/LOAD/BATTERY metrics (with subs) and Montserrat 12/14 metrics
  captions/subs.
- `POST /ota` shows a centred, non-dismissible OTA popup while the upload
  is in progress: `ota_http.c` sets `ui_set_ota_updating(true)` (flag only,
  no LVGL access from the httpd task) before `ota_finalize_begin_ota()`,
  after `mqtt_mon_pause_polling()`. The 400 ms LVGL tick in `ui.c` renders a
  full-screen dim overlay with a centred panel. The overlay absorbs touches,
  blocking navigation, until the flag is cleared on an OTA abort/failure
  or the device reboots (fresh boot resets the flag). The panel is centred
  with flex alignment `LV_FLEX_ALIGN_CENTER`. The warning is a separate
  red (`COL_BAD`) `DO NOT TURN OFF` label on its own line, separate from
  "The device is updating." (Montserrat 24, `COL_TEXT`) and "The device
  will reboot automatically" (Montserrat 16, `COL_TEXT`). The panel
  border remains `COL_WARN`. A progress bar under the text lines shows
  the upload percentage: `ota_http.c` sets a flag-only
  `ui_set_ota_progress()` counter after each successful `esp_ota_write()`
  (computed as `received * 100 / Content-Length`, clamped 0..100), and
  `ui_set_ota_finalizing()` while `ota_finalize_begin()` runs, holding
  the bar at 100% with a "Verifying firmware..." status. The 400 ms LVGL
  tick updates the bar (`lv_bar_set_value`, 560×260 panel) from the
  volatile counters, never from the httpd task; aborts reset them via
  `ota_popup_abort()`. In 1.3.0, the 400 ms tick skips clock/home/device
  refreshes while the OTA popup is active (popup-only refresh) and the
  40 ms flow timer is paused via `ui_ota_updating()`, so LVGL redraws do
  not compete with `httpd_req_recv()`. The httpd task priority is raised
  from 3 to 8 (above `net_task` at 5) and the receive buffer enlarged from
  4 KiB to 8 KiB, with `recv`/`send` timeouts kept at 120 s. `wifi_app.c`
  logs STA RSSI on `IP_EVENT_STA_GOT_IP` / `WIFI_EVENT_STA_DISCONNECTED`
  and `ota_http.c` logs `elapsed_ms`/`bps` after each `esp_ota_write()` and
  total duration/average bps at `OTA end OK`; see `docs/ota.md`.
- `esp_ota_begin()`, `esp_ota_end()` / `esp_ota_set_boot_partition()` run
  from an internal-DRAM finalizer task (`ota_finalize.c`, 16 KiB internal
  stack, created early in `app_main()` before LVGL/net_task), not from
  the PSRAM-backed httpd task, because with rollback enabled
  `esp_ota_begin()` -> `esp_mmu_map()` -> `esp_cache_freeze_caches_disable_interrupts()`
  asserts a DRAM stack pointer (as does `esp_image_verify()` for
  `esp_ota_end()`). `mqtt_mon_pause_polling()` clears
  `s_started`/`s_connected` and destroys the client, so no MQTT activity
  occurs during begin/finalize. `esp_ota_write()` still runs in the
  httpd task.
- Growatt metrics older than 60 seconds (`METRICS_STALE_MS`) are stale and
  JK-BMS data older than 60 seconds (`JK_FRESH_MS`) is stale on the display.
  The inverter's own JK-BMS `online` flag still uses 15 s.
- Controls send PIN-protected MQTT commands to the selected device:
  polling start/stop, poll now, output on/off, and reboot. Output and
  reboot ask for a stronger confirm. The Inverter tab sets output source
  priority. The Battery tab switches JK-BMS charge, discharge, and
  emergency mode.
- Ping and restart via TCP 1234 (v1.2.11): each device may carry an
  optional IPv4 `ip` address, shown and edited in Settings. The Controls
  tab gains Ping and Restart buttons and an IP/status line. `Ping` sends
  one ICMP Echo via the lwIP `esp_ping_new_session` thread (4 s timeout,
  `count=1`) and reports reachable / RTT / loss. `Restart` uses the
  stored device PIN over TCP to `<ip>:1234`: it sends `PIN <pin>`, waits
  for `PIN accepted`, sends `RESET`, waits for `Resetting...`, then closes.
  Restart shows a red confirmation dialog. Both operations run in a
  dedicated PSRAM-stack `device_ping` worker task (16 KiB, priority 6) and
  never block the LVGL task, `net_task`, or `mqtt_mon_poll()`. Results
  appear as a toast / status line (e.g. "Ping: 12 ms", "Restart sent",
  "Unreachable", "No IP configured", "No PIN saved"). The worker defers
  while Wi-Fi is not connected or MQTT polling is paused (OTA). In v1.2.14
  Ping and Restart are in the same 2-column LVGL grid as the six command
  buttons (4th row, columns 0 and 1), using the same `button()` helper and
  `LV_GRID_ALIGN_STRETCH`: Ping uses `COL_CARD2` and Restart uses the dark
  red `0x3a1b1b` (not the brighter `COL_BAD`) like Output off / Reboot
  inverter ESP. The separate `action_row()` / fixed-size buttons are no
  longer used for these two.
- Wi-Fi, broker, devices, and PINs are stored in NVS namespace `lcdmon`
- The `SETUP_MAIN` Settings landing page (v1.2.13) shows the current
  home display count ("Show <n> per page") alongside the assigned STA IP
  as compact 2-column 110 px cards, and opens `SETUP_HOME_COUNT` to
  change `home_count` (1, 2, or 4) — saved immediately to NVS `lcdmon`.
  The Edit-device page uses an explicit 204 px grid (3 rows × 64 px,
  flex_align START, no flex_grow(1)) of fields (336 px total) for all
  five fields (Name, Growatt prefix, JK-BMS prefix, Command PIN,
  IP address), the enabled toggle, and the Delete/Save/Cancel action row.
- The `SETUP_MAIN` Settings landing page shows the assigned STA IP
  (`wifi_app_ip()`) as `Wi-Fi: <SSID> - <IP>` when connected (plain ASCII
  hyphen; the em dash U+2014 is not in the Montserrat 14 glyph range),
  and `No IP` when not connected. The inverter Settings page likewise shows
  `wifi-current`/`wifi-sta` with the assigned IP in STA and AP modes.
- The httpd task stack is 32768 bytes and allocated in PSRAM
  (`MALLOC_CAP_SPIRAM`), since the `net_task` stack is likewise allocated
  in PSRAM in `main.c` and free internal heap at boot is only ~15 KiB.
  It also logs the `esp_err_t` from `httpd_start()` and URI registration.
  MQTT `ERROR`/`DISCONNECTED`/init/start failures are likewise logged
  in `mqtt_mon.c` for serial diagnosis.
- `esp_mqtt_client_start()` requires internal heap for the upstream MQTT
  worker task (6,144-byte internal-DRAM stack, plain
  `xTaskCreate`/`xTaskCreatePinnedToCore`, no `MALLOC_CAP_SPIRAM`). The
  LVGL adapter task (16 KiB) is moved to PSRAM (`stack_in_psram = true`)
  in `main.c`, freeing enough internal heap for the MQTT worker task.
  The upstream `WithCaps` variant
  (`xTaskCreatePinnedToCoreWithCaps` / `xTaskCreateWithCaps` with
  `MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT`) is stored as
  `display/patches/mqtt_client_psram.patch` for
  `components/mqtt/esp-mqtt/mqtt_client.c` but is not applied by default
  — no clean component override exists for the IDF mqtt component, so
  patching `$IDF_PATH` is not reproducible. `mqtt_mon.c` logs
  `esp_get_free_internal_heap_size()` / `heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)`
  (`largest_free_internal`) / `esp_get_free_heap_size()` before
  `esp_mqtt_client_init()`/`esp_mqtt_client_start()` and on failure,
  backs off 5 s -> 10 s -> 30 s instead of retrying every 500 ms.
  v1.2.10: `MQTT_EVENT_DISCONNECTED` reuses the same backoff mechanism
  with a fixed 5 s disconnect backoff (no start-failure increment), so
  `mqtt_mon_poll()` does not retry immediately while Wi-Fi is still
  reconnecting; `mqtt_mon_poll()` also defers `start_client()` until Wi-Fi
  has been connected for 3 s. `reset_start_backoff()` clears backoff and
  Wi-Fi stability tracking on successful start, pause, or apply.
- Dual OTA partitions: `nvs` 0x9000/0x4000, `phy_init` 0xf000/0x1000,
  `otadata` 0xd000/0x2000, `ota_0` 0x10000/0x300000 and
  `ota_1` 0x310000/0x300000 (3 MB each, `ota_0`/`ota_1` aligned to
  0x10000 as required for app partitions). The current firmware (~1.6 MB)
  fits in a 3 MB OTA partition. `GET /version` returns
  `version`/`ui`/`partition`/`offset`/`size`; `POST /ota` (Content-Length
  required, no global device PIN on the display — LAN only) stops MQTT
  polling before `ota_finalize_begin_ota()`, then `esp_ota_end()` /
  `esp_ota_set_boot_partition()` (run from the internal-DRAM
  `ota_finalize` task) and reboots. After startup,
  `esp_ota_mark_app_valid_cancel_rollback()` confirms the new image.
  Display bootloader rollback is enabled: `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`
  is set in `display/sdkconfig.defaults`. On a 30 s
  `ota_finalize_begin()` timeout, pending handle/partition state is
  cleared and the handle is aborted via `esp_ota_abort()`. A 15 s
  task watchdog (`watchdog_init()` in `main.c`, `watchdog_heartbeat_task`
  priority 11, reset every 1000 ms, fed only from that task) runs in the
  display. `settings.c` creates a settings mutex in `settings_init()`
  (checked), `settings_save()` snapshots `s_cfg` under the mutex and
  releases before NVS I/O, `settings_set_home_count()` locks around its
  update, and `ui_setup.c` guards `entry_done()`, `join_wifi()`,
  `save_broker()`, `toggle_tls()`, `save_device()`, and `delete_device()`
  writes with the same lock. `settings_get()` remains a raw pointer, but
  only the LVGL task may mutate it; `load_str()` truncates stored
  strings into a scratch buffer instead of silently dropping oversized
  values. `g_ui.selected`/`g_ui.edit_slot` are bounds-checked
  (`0 <= index < DISPLAY_MAX_DEVICES`) before every
  `settings_get()->devices[...]` access in `ui_device.c`/`ui_flow.c`/
  `ui_setup.c`, `build_home()` resets stale selection/edit-slot state
  on return home, and `model_enqueue_topic()` stores truncated lengths
  while `model_init()` checks `xSemaphoreCreateMutex()` results.
  `update_flow()` retains the last good SOC on stale instead of clearing
  the arc to 0; Battery cell tiles are 44 px and hide tiles beyond
  `cell_count`; and `go_back()` on Welcome is a no-op (preserving
  `first_boot`). Do not flash the root inverter build to
  `ttyACM0`.

## LVGL memory pool

The LVGL memory pool is **64 KiB** (`CONFIG_LV_MEM_SIZE=65536`, the
ESP-IDF / LVGL default — it is **not** set explicitly in
`display/sdkconfig.defaults`). The display does not allocate LVGL
objects persistently: `ui.c` rebuilds screens with `lv_obj_clean()`
on navigation, so peak live objects are one screen's worth (header,
home cards, device detail, or setup page) at a time. No LVGL
out-of-memory / allocation failure was observed in built firmware,
and there is no clear overflow risk justifying a raise. Do not raise
`CONFIG_LV_MEM_SIZE` without profiling `lv_mem_monitor()` on the
worst-case screen (4-card home grid + OTA popup). If a raise is ever
made, set it explicitly in `display/sdkconfig.defaults` and bump
`DISPLAY_VERSION` (and update this section).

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
`curl -X POST --data-binary @display/build/ESPGrowattDisplay.bin http://<display-ip>/ota`
(POST, not `curl -T` — `-T` sends PUT and the display rejects it with 405),
then verify with `GET /version`). Do not flash the root inverter build
to `ttyACM0` and do not OTA the display from a different project.

Use the serial port that enumerates for the Waveshare board. After the
first flash, complete setup on the touchscreen. The broker address and
port are whatever the inverters already publish to. Each device PIN is
the PIN configured on that inverter. The display has no default MQTT
password baked in, and the inverter's default MQTT/AP password
`test1234` is insecure — change it on first setup (see `docs/mqtt.md`
and `docs/configuration.md`; do not change the inverter AP password
without hardware testing).

## Settings stored on the panel

| Key | Meaning |
|---|---|
| `wifi_ssid`, `wifi_pass` | Station credentials |
| `mqtt_host`, `mqtt_port`, `mqtt_user`, `mqtt_pass`, `mqtt_tls` | Shared broker |
| `home_count` | Devices per home page: 1, 2, or 4 (default 4) |
| `dN_name`, `dN_g`, `dN_jk`, `dN_pin`, `dN_en`, `dN_ip` | Device slot `N` from 0 to 3 (`dN_ip` = IPv4 dotted-quad for Ping/Restart, empty allowed; invalid stored values are cleared on load) |

Defaults before the first save: MQTT port 1883, TLS off, `home_count` 4,
and one enabled device named `Inverter 1` with prefixes `growatt` and
`jk-bms`. The inverter recovery-AP broker is not baked in.
