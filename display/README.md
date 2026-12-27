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

The home header shows the display firmware version as `ESPGrowatt v1.2.8`
(`DISPLAY_VERSION` in `main/ui_common.h`). The boot log prints
`LCD monitor v1.2.8 ready`. Bump `DISPLAY_VERSION` on every display firmware
change, mirroring the inverter's `ESPGROWATT_VERSION` (both are `1.2.8`).

v1.2.8 fixes a stack-overflow boot loop in both projects: `syslog_client_log_v()`
previously built the record in a stack-local `record[2048]` (plus `sd[512]`
and `msg[352]`) on the ~4 KiB main-task stack. The buffers are now allocated
once in `syslog_client_init()` via `syslog_alloc_work_buffers()` with
`heap_caps_malloc()` (PSRAM, `MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT`, matching the
queue allocation) and reused under `syslog_lock_queue()`; the record is written
directly into the 256-byte queue entry (`SYSLOG_QUEUE_LEN 256`, `s_work_msg`
is `SYSLOG_QUEUE_LEN - 160` (96 B) and `s_work_sd` is 512 B) with explicit
truncation handling. Queue capacity, Structured Data, scrubbing,
and severity mapping are unchanged. No `CONFIG_MAIN_TASK_STACK_SIZE` change.

v1.2.7 bumps the display version for consistency only: the inverter adds a
Syslog card to its Web UI Settings page, so the display header/mockup
version is bumped to match, with no display UI change.

v1.2.6 bumps the display version for consistency only: the display already
had an `ota_finalize` task, so its OTA behaviour is unchanged. The same
release ports `ota_finalize` to the inverter (see `docs/ota.md`): the
inverter's `esp_ota_begin()`, `esp_ota_end()`, and
`esp_ota_set_boot_partition()` now run from a 16 KiB internal-DRAM
finalizer task created early in `app_main()` before `web_ui_init()`,
while `web_ui_init()` sets only `stack_size = 32768` (internal DRAM) and
does not set `MALLOC_CAP_SPIRAM` — unlike the display httpd task.

v1.2.5 changes the syslog RFC 5424 format so Sloggo decodes Structured Data
(see `## Syslog (v1.2.5)` below): `syslog_client_log_v()` no longer emits
`... - - - ...`. It now emits a real Proc ID (last two MAC bytes as 4 hex
digits, never `-`), a monotonic Msg ID (`MSG-%06lu`, incremented under the
queue lock), and one Structured Data element
`[syslog@32473 level="..." tag="ESPGrowattDisplay" host="10.0.0.2" port="5514"]`
before the MSG.

v1.2.4 fixes the `syslog_scrub()` infinite loop in both projects (see
`## Syslog (v1.2.5)` below): the old code rescanned the message from its
start after a redaction, re-found the same key and `=` and redacted the same
value forever, hanging on messages such as `wifi=HomePinNet mqtt=192.168.8.200`
or `name=MyPinDevice hw=123456789012`. The fixed scrub only redacts a key
immediately followed by `=`, advances monotonically past the redacted value
(`val_end`), and never rescans from the message start; a bounded iteration
cap is a final safety net. The v1.2.3 severity/priority mapping is preserved.

v1.2.3 fixes the syslog RFC 5424 severity/priority mapping: `syslog_client_log_v()`
no longer hardcodes `<10>1` (facility 1, severity 2 / `critical`) for every
message. The priority is now computed from the level as `(1 << 3) + severity`
(facility 1): DEBUG -> `<15>1` (severity 7), INFO -> `<14>1` (severity 6),
WARN -> `<12>1` (severity 4), ERROR -> `<11>1` (severity 3); unknown levels
default to WARN (`<12>1`). The level filter, `syslog_scrub()`, the drop-oldest
queue, and `syslog_client_get_config()` were unchanged in v1.2.3.

v1.2.2 changes the syslog default host to `10.0.0.2` and migrates a stored
`logs.arctosweblabs.gr` host on first boot after the update (only when the
stored value is exactly the legacy default; custom hosts are untouched).
v1.2.1 forwards INFO/DEBUG to syslog (default INFO=1, throttled
`parse_metrics`/`refresh_home` diagnostics) alongside WARN/ERROR. v1.2.0 fixes two bugs: `esp_ota_begin()` now runs from the internal-DRAM
`ota_finalize` task (via `ota_finalize_begin_ota()`), not the PSRAM-backed
httpd task, because with `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y` it
freezes caches and asserts a DRAM stack pointer; and the syslog worker
sets `s_started` before `xTaskCreateWithCaps()` and no longer exits on
`!s_started`, fixing a boot-loop crash.

## Syslog (v1.2.5)

The display sends RFC 5424 UDP syslog to Sloggo (no TLS/auth, no VPN).
Compile-time flag `SYSLOG_ENABLED` (1, `display/main/ui_common.h`; documented
in `display/sdkconfig.defaults` — no Kconfig option). Runtime config is in
NVS `lcdmon`: `syslog_enabled` (default true), `syslog_host`
(`10.0.0.2`), `syslog_port` (5514), `syslog_tag`
(`ESPGrowattDisplay`), `syslog_level` (default INFO=1 in v1.2.1).
The `SETUP_SYSLOG` page in `ui_setup.c` (host/port/tag fields, enable toggle,
level buttons) saves via `settings_save()` and refreshes the worker with
`syslog_client_update_config()`. v1.2.2 also adds `POST /syslog_config`
(`?host=&port=&tag=&enabled=&level=`, no PIN — LAN only, like
`GET /syslog_status`) in `ota_http.c`, which updates `settings_get()`,
persists via `settings_save()`, and calls `syslog_client_update_config()`.
It validates `port` 1–65535. `settings_init()` migrates a stored
`logs.arctosweblabs.gr` host to `10.0.0.2` on first boot after the update
only when the stored value is exactly the legacy default.

Severity: the RFC 5424 priority is computed from the level in
`syslog_client_log_v()` as `(1 << 3) + severity` (facility 1): DEBUG ->
`<15>1` (severity 7), INFO -> `<14>1` (severity 6), WARN -> `<12>1` (severity
4), ERROR -> `<11>1` (severity 3); unknown levels default to WARN (`<12>1`).
This replaces the pre-v1.2.3 hardcoded `<10>1` (severity 2 / `critical`) for
every message.

Structured Data (v1.2.5): the record is now
`<priority>1 <timestamp> <hostname> <tag> <procId> <msgId> <structuredData> <msg>`,
e.g. `<14>1 2026-12-27T08:40:49Z aabbccddeeff ESPGrowattDisplay d34e MSG-000001
[syslog@32473 level="info" tag="ESPGrowattDisplay" host="10.0.0.2" port="5514"]
Hello, world`. Proc ID is the last two MAC bytes as 4 hex digits (never `-`),
Msg ID is a monotonic `MSG-%06lu` counter incremented under the queue lock,
and the single Structured Data element uses the `name@32473` form with
`level` as a human-readable name (`debug`/`info`/`warn`/`error`), the
configured `tag`/`host`/`port`, escaping `"`/`\`/`]` in values per RFC 5424.
The pre-v1.2.5 form used `-` for both Proc ID and Msg ID and had no
Structured Data, so Sloggo stored `procId`/`msgId` as `-` and `structuredData`
as `-`. `syslog_client_get_config()` and `GET /syslog_status` are unchanged.
The 1.2.6 build fix (mirroring `main/syslog_client.c`) raised the `sd`
work buffer 192 → 512 B and changed the Msg ID format to `MSG-%06lu`
(matching the `uint32_t` `s_msg_id`); the queue entry was not grown and
remains 256 B (`SYSLOG_QUEUE_LEN 256`). In v1.2.8 the `record[2048]` stack
buffer is removed: the record is written directly into the 256-byte queue
entry via `snprintf(s_queue[s_queue_tail], SYSLOG_QUEUE_LEN, ...)` with
explicit truncation handling (negative return → empty entry; `written >=
SYSLOG_QUEUE_LEN` → enforce NUL termination at the last byte), and all
intermediate buffers (`s_work_msg` `SYSLOG_QUEUE_LEN - 160` (96 B),
`s_work_sd` 512 B, `ts`/`hostname`/`tag`/`host`/`tag_esc`/`host_esc`/
`proc_id`/`msg_id`) are heap-allocated once in `syslog_client_init()` via
`syslog_alloc_work_buffers()` and reused under `syslog_lock_queue()`.

Scrubbing (v1.2.4): `syslog_scrub()` runs before the level check in
`syslog_client_log_v()`, so it must never hang. The pre-v1.2.4 scrub
rescanned from the message start after a redaction and could loop forever
on `pin` substrings followed by `=` (e.g. `wifi=HomePinNet`, `name=MyPinDevice`).
The v1.2.4 scrub only redacts a key immediately followed by `=`, advances
monotonically past the redacted value (`val_end`), and never rescans from
the message start; a bounded iteration cap (32) is a final safety net. The
level filter, drop-oldest queue, and `syslog_client_get_config()` are
unchanged. Delivery: a bounded PSRAM queue (32 x 256 B, drop-oldest) drained by a
dedicated low-priority task (PSRAM stack 6 KiB) using non-blocking `sendto()`
(100 ms `SO_SNDTIMEO`). Enqueue never blocks `net_task`, `mqtt_mon_poll()`,
LVGL, or the httpd task. The worker gates on `wifi_app_connected()` and
pauses on OTA (`mqtt_mon_is_paused()` / `syslog_client_pause()`). Backoff
on send/resolve failure: 5 s -> 10 s -> 30 s (capped). Forwarding in v1.2.1 is INFO and above by default via
`syslog_client_info()` / `syslog_client_debug()` helpers — selected
high-value events (watchdog, running partition, net_task, LCD ready,
SNTP, Wi-Fi scan/STA IP, MQTT connected/subscribe_all/paused,
`parse_metrics` / `refresh_home` diagnostics throttled to once per
10 s per device, OTA begin/end/httpd, finalize) — not every MQTT
message. DEBUG (0) is available via the `SETUP_SYSLOG` page. No
Wi-Fi/MQTT passwords, device PINs, or MQTT payloads are sent (the
client scrubs `password=/passwd=/pin=/token=` values and the
default password `test1234`). `GET /syslog_status` (no PIN,
LAN only) reports `enabled`, `compile_enabled`, `host`, `port`, `tag`,
`level`, `sent`, `dropped`, `queued`.

## What it does

* Boots the RGB panel, then Wi-Fi station mode (STA-only: no AP fallback,
  no 30-minute reboot — on `WIFI_EVENT_STA_DISCONNECTED`, `wifi_app.c`
  calls `esp_wifi_connect()` immediately, with no retry counter or gap.
  The inverter instead falls back STA -> AP with 8 retries every 2 s
  (`STA_RECONNECT_MAX`/`STA_RECONNECT_GAP_MS`), then reboots after 30
  minutes (`AP_STA_RETRY_REBOOT_MS`). See `docs/configuration.md` and
  `docs/mqtt.md`.)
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
  (enabled prefixes must be unique — see `settings_prefixes_unique()`;
  the inverter's new `POST /mqtt_config` prefix validation in v1.1.7
  (P1-5) does not change the display, which already enforces uniqueness)
* Shows an all-devices overview, then a device dashboard with Overview,
  Inverter, Battery, and Controls. The overview uses a full-page layout
  for one device, two tall columns for two devices, and a filled grid for
  three or four devices.
* Home views are selected by the number of cards on the current page (the
  `home_count` setting slices enabled devices into pages): one card uses
  view 1 (full-page single card), two use view 2 (two tall columns), and
  three or four use view 3 (filled grid). `home_page_count()` in `logic.c`
  computes `ceil(configured / count)` pages (1, 2, or 4 per page, default
  4). Swiping left/right on a home card pages through the remaining
  devices (with a header "n / pages" indicator), and the last partial page
  uses the view for its card count. The card disables LVGL gesture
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
* Overview uses the same solar / grid / inverter / load / battery power-flow
  map as the web dashboard. The battery node, home battery power, and the
  Battery tab use green for charging and red for discharging.
* View 1 (v1.1.19) shows three rows: Row 1 (current
  W, 108 px) SOLAR / CONSUMPTION / GRID (`pv_w` / `load_w` / `ac_in`);
  Row 2 (today kWh, flex-grow) SOLAR TODAY / CONSUMPTION TODAY / GRID TODAY
  (`today_kwh` / `load_today_kwh` / `grid_today_kwh`, displayed as
  `%.1f kWh`; `grid_today_kwh` is total grid import today:
  `Eac_chrToday_H` (registers 56-57) + `Eac_dischrToday_H`
  (registers 64-65), per V0.26 counters 56-59 + 64-67 — not
  `Eac_dischrToday_H` alone (pass-through only) and not
  `Eop_dischrToday_H` (total output)); Row 3 (108 px) BATTERY
  (SOC icon + power, moved from Row 1 / the old extra row, reusing the
  `batt_icon`/`batt_fill`/`batt_nub` logic extracted from `home_metrics()`)
  / SELF-SUFFICIENCY (`today_kwh / load_today_kwh * 100`, capped 0–100, `%`,
  `-` if `load_today_kwh == 0` or the snapshot is stale) / LOAD% (`LoadPercent`,
  `%d%%`, blue `COL_GRID` `< 20%`, green `COL_OK` `20–80%`, red `COL_BAD`
  `> 80%`, `-`/`COL_MUTED` when the snapshot is stale). `refresh_home()`
  guards current/today/LOAD% rows with a freshness check (`metrics_valid`
  and `now - metrics_ms <= METRICS_STALE_MS`, 60 s) instead of bare
  `metrics_valid`, so a stale snapshot shows `-` instead of a frozen old
  LOAD% / kWh; SOC retains its last good value greyed on stale. v1.1.18 removes the
  AVG CELL / CELL DIFF / MIN-MAX health strip from View 1 only (`home_fill_card`
  view 1 no longer creates it, and `refresh_home` guards `avg_cell`/`delta`/
  `minmax` with `!single_view`); views 2/3 keep the shared `home_health_row()`
  and its refresh. `info` (inverter temperature) / `more`
  (output/charge/BMS age) as single-line CLIP rows are unchanged, and View 1
  still has no GRID / INVERTER / ENERGY TOTAL detail row and no flow-story /
  bottom status lines; view 2 keeps its flow/note rows. View 3 (P1-4) is the
  compact 204 px grid: it reuses view 2's extra/flow/health rows in 36 px
  form with Montserrat 14 values, a 24 px title and 48 px metrics, and
  drops the info/more/note tail (the 204 px row cannot fit view 2's 52/56 px
  rows). Rows 1 and 3 are 108 px (120x38 battery icon, SOC text Montserrat 16),
  Row 2 flex-grows; values are Montserrat 28, captions
  Montserrat 14, with 6 px `pad_row`. `info`/`more`
  (Montserrat 16) stay fixed at 20 px and the card's 12 px bottom padding
  remains the internal bottom margin. Views 2/3 keep their SOLAR/LOAD/BATTERY
  metrics (with subs) and Montserrat 12/14 metrics captions/subs.
* `POST /ota` shows a centred, non-dismissible OTA popup while the upload
  is in progress: `ota_http.c` sets `ui_set_ota_updating(true)` (flag only,
  no LVGL access from the httpd task) before `ota_finalize_begin_ota()`,
  after `mqtt_mon_pause_polling()`. The 400 ms LVGL tick in `ui.c` renders a
  full-screen dim overlay with a centred panel. The overlay is created
  last (on top) and absorbs touches, blocking navigation, until the flag
  is cleared on an OTA abort/failure or the device reboots (fresh boot
  resets the flag). The panel is centred with flex alignment
  `LV_FLEX_ALIGN_CENTER` (main/cross/place). The warning is a separate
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
  `ota_popup_abort()`.
* `esp_ota_begin()`, `esp_ota_end()` / `esp_ota_set_boot_partition()` run
  from an internal-DRAM finalizer task (`ota_finalize.c`, 16 KiB internal
  stack, created early in `app_main()` before LVGL/net_task), not from
  the PSRAM-backed httpd task, because with rollback enabled
  `esp_ota_begin()` -> `esp_mmu_map()` -> `esp_cache_freeze_caches_disable_interrupts()`
  asserts a DRAM stack pointer (as does `esp_image_verify()` for
  `esp_ota_end()`). `mqtt_mon_pause_polling()` clears
  `s_started`/`s_connected` and destroys the client, so no MQTT activity
  occurs during begin/finalize. `esp_ota_write()` still runs in the
  httpd task.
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
* The httpd task stack is 32768 bytes and allocated in PSRAM
  (`MALLOC_CAP_SPIRAM`), since the `net_task` stack is likewise allocated
  in PSRAM in `main.c` and free internal heap at boot is only ~15 KiB.
  It also logs the `esp_err_t` from `httpd_start()` and URI registration.
  MQTT `ERROR`/`DISCONNECTED`/init/start failures are likewise logged
  in `mqtt_mon.c` for serial diagnosis.
* `esp_mqtt_client_start()` requires internal heap for the upstream MQTT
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
  `esp_get_free_internal_heap_size()`/`esp_get_free_heap_size()` before
  `esp_mqtt_client_init()`/`esp_mqtt_client_start()` and, on failure,
  backs off 5 s -> 10 s -> 30 s instead of retrying every 500 ms.
* Dual OTA partitions: `nvs` 0x9000/0x4000, `phy_init` 0xf000/0x1000,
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
  Display rollback is now enabled (v1.1.11): `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`
  is set in `display/sdkconfig.defaults`, so a failed boot rolls back to
  the previous slot; it was not enabled before v1.1.11. On a 30 s
  `ota_finalize_begin()` timeout, pending handle/partition state is
  cleared and the handle is aborted via `esp_ota_abort()`. In v1.1.13,
  `watchdog_init()` in `main.c` initializes `esp_task_wdt` with a 15 s
  timeout, subscribes idle tasks on both cores (`idle_core_mask=0x3`),
  and triggers a panic on timeout; a dedicated high-priority
  `watchdog_heartbeat_task` (priority 11, above `ota_finalize` at 6 and
  `net_task` at 5) adds itself via `esp_task_wdt_add()` and resets the
  watchdog every 1000 ms. The watchdog is fed only from this task —
  never from `net_task`, the httpd task, LVGL, or other tasks that may
  block. `display/sdkconfig.defaults` sets `CONFIG_ESP_TASK_WDT_EN=y` and
  `CONFIG_ESP_TASK_WDT_INIT=n` so the manual init is the sole startup init
  (runtime timeout/panic are set in `watchdog_init()`). In v1.1.14 (P1-2),
  `settings.c` creates a settings mutex in `settings_init()` (checked),
  `settings_save()` snapshots `s_cfg` under the mutex and releases before
  NVS I/O, `settings_set_home_count()` locks around its update, and
  `ui_setup.c` guards `entry_done()`, `join_wifi()`, `save_broker()`,
  `toggle_tls()`, `save_device()`, and `delete_device()` writes with the
  same lock. `settings_get()` remains a raw pointer, but only the LVGL
  task may mutate it; `load_str()` now truncates stored strings into a
  scratch buffer (mirroring `main/settings.c`) instead of silently dropping
  oversized values. In v1.1.12,
  `g_ui.selected`/`g_ui.edit_slot` are bounds-checked (`0 <= index <
  DISPLAY_MAX_DEVICES`) before every `settings_get()->devices[...]` access
  in `ui_device.c`/`ui_flow.c`/`ui_setup.c`, `build_home()` resets stale
  selection/edit-slot state on return home, and `model_enqueue_topic()`
  stores truncated lengths (so `model_apply_topic()` does not drop
  messages) while `model_init()` checks `xSemaphoreCreateMutex()` results.
  In v1.1.15 (P1-4, UI-1/UI-7/UI-5), view 3 reuses view 2's extra/flow/health
  rows in compact 36 px form (Montserrat 14 values, 24 px title, 48 px
  metrics, no info/more/note tail); `update_flow()` retains the last good
  SOC on stale instead of clearing the arc to 0; Battery cell tiles are
  44 px and hide tiles beyond `cell_count`; and `go_back()` on Welcome is
  a no-op (preserving `first_boot`). In v1.1.17, view 1 is redesigned
  (see the View 1 bullet above): the SOC icon is extracted into a shared
  helper and the view-1 rows become SOLAR/CONSUMPTION/GRID (W),
  SOLAR/CONSUMPTION/GRID TODAY (kWh), and BATTERY/SELF-SUFFICIENCY/LOAD%.
  In v1.1.18, view 1 drops its AVG CELL / CELL DIFF / MIN-MAX health
  strip only (see the View 1 bullet above); views 2/3 keep `home_health_row()`.
  In v1.1.19, `grid_today_kwh` sums `Eac_chrToday_H` + `Eac_dischrToday_H`
  for total grid import today, and `refresh_home()` shows `-` instead of
  frozen values when metrics are older than `METRICS_STALE_MS` (60 s).
  In v1.1.20 (diagnostic logging only, no behaviour/layout change), 
  `parse_metrics()` logs `LoadPercent` / `Epv1_today_H` / `Eop_dischrToday_H`
  and the computed self-sufficiency percentage with `metrics_ms` on every
  parse, and `refresh_home()` logs `metrics_fresh`, the snapshot
  `load_pct` / `today_kwh` / `load_today_kwh` and computed `ss` before
  setting the SELF-SUFFICIENCY and LOAD% labels, to trace stale/wrong
  home-card values (e.g. 7%/7% vs the 3% implied by 0.1/2.9 kWh) to the
  snapshot rather than a widget mix-up. In v1.1.21, fix a printf-format
  bug that made those 1.1.20 diagnostic logs (and the home-card values)
  misleading: `refresh_home()` and `parse_metrics()` passed `(int)lroundf(...)`
  to `%.0f%%`, which expects a `double`; on Xtensa the integer and float
  arguments live in different registers, so `vsnprintf()`/ESP_LOGI read
  zero/garbage and printed `0%` always, and the mismatched argument
  corrupted the following `metrics_ms` value. The fixes use `%d%%` with
  the integer argument, so SELF-SUFFICIENCY and LOAD% now display the
  rounded percentage and `metrics_ms` prints correctly.
  Do not flash the root inverter build to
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
| `dN_name`, `dN_g`, `dN_jk`, `dN_pin`, `dN_en` | Device slot `N` from 0 to 3 |

Defaults before the first save: MQTT port 1883, TLS off, `home_count` 4,
and one enabled device named `Inverter 1` with prefixes `growatt` and
`jk-bms`. The inverter recovery-AP broker is not baked in.
