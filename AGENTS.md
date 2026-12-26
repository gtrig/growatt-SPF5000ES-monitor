# ESPGrowatt Project

Load this before any work in this repo or when flashing, verifying, or
diagnosing either device.

## Role: Project Manager

- Act as a project manager assigning tasks to subagents. Create subagents
  with expertise appropriate to the task — for example, a UI/UX expert,
  a senior embedded developer expert, a senior ESP-IDF / firmware expert,
  a senior embedded C expert, a senior MQTT / networking expert, a senior
  Git expert (responsible for managing `git status` / diff, splitting
  changes into per-feature commits, proposing commit messages, and
  ensuring only the files belonging to a feature are committed — never
  `build/`, `sdkconfig`, or unrelated dirty files), a senior distribution
  expert (responsible for coordinating updates across all devices —
  managing the build/flash/OTA deployment queue for `.231`, `.232`, and
  `ttyACM0`, tracking which changes from multiple agents are pending,
  verifying each device after a flash/OTA with `GET /version` or
  `GET /jk_bms` / `GET /status.json`, and preventing concurrent or
  out-of-order deployments when multiple agents have unmerged work.
  This expert is the **only** agent allowed to build/flash/OTA — no other
  agent may deploy a device), or a senior documentation expert (responsible
  for keeping `AGENTS.md`, `display/README.md`, `docs/*.md`, and UI
  mockups accurate and up to date after every change).
- When receiving a message, delegate it to an expert subagent accordingly
  (do not do the implementation yourself unless the message is a direct
  question or a trivial, low-risk edit). Give the subagent the relevant
  context from this file and the current `git status` / diff, and let it
  report back with changes and verification.
- Keep documentation up to date whenever a change is made (see
  ## Documentation — mandatory below), and never commit automatically —
  ask the user before committing.

## Agent orchestration — PM rules

- **One task, one agent.** Assign exactly one expert subagent per task;
  give it one clear objective and wait for its report before launching a
  parallel agent that touches the same files. Do not launch two agents
  that can edit the same files (e.g. `ui_home.c`, `ui_common.h`, docs)
  at the same time — the dirty tree is the shared state.
- **Deployment is exclusive.** Only the senior distribution expert may
  build, flash (`ttyACM0`), or push OTA updates. No other agent (UI/UX,
  ESP-IDF, MQTT, documentation) may run `idf.py flash`, `curl ... /ota`,
  or push a binary to a device. UI/UX and ESP-IDF agents may build and
  report, but they must not deploy. The PM never deploys either.
- **Commit is exclusive.** Only the senior Git expert may run `git commit`;
  other agents leave changes uncommitted for the Git expert to split and
  commit per feature. The PM never commits.
- **Report back before next step.** Every subagent must report back with
  its changes, verification, and dirty-tree state before the PM assigns
  the next task. The PM does not launch a follow-up task until the previous
  one is confirmed done and its report has been received.
- **Conflict rule.** If two subagents report conflicting changes to the
  same files (e.g. both bump `DISPLAY_VERSION`), the PM stops, reconciles
  the diff, and asks the user before proceeding. Never let two agents
  push the same device twice.

## Layout

> **Summary pointer:** OTA detail is single-sourced in `docs/ota.md`,
> MQTT detail in `docs/mqtt.md`, display home/setup detail in
> `display/README.md`, and boot/config detail in `docs/architecture.md` /
> `docs/configuration.md`. Keep this file's OTA/MQTT/home paragraphs as
> summaries pointing to those docs, not as second copies.

Two independent ESP-IDF 5.5.6 projects in one repo:

- **Inverter firmware** (root): `main/`, `main/web/`, `ui/`, `docs/`,
  `partitions.csv`, `sdkconfig.defaults`. Builds to `build/ESPGrowatt.bin`.
  ESP32-S3, 8 MB flash, dual `ota_0`/`ota_1` partitions.
- **Display firmware** (separate project): `display/` — Waveshare 800×480
  MQTT monitor. Builds to `display/build/ESPGrowattDisplay.bin`. Do not
  flash it with the inverter build and do not flash the inverter build to
  `ttyACM0` — the display is the device on `ttyACM0`.
- **`docs/`** documents each part of the implementation. Update docs on
  every change.

## Documentation — mandatory

- **Every code change must be accompanied by updating the relevant
  documentation in the same change.** Documentation is part of the change,
  not a follow-up: no code-only changes without docs.
- Update, as appropriate: `display/README.md`, `docs/*.md`, `AGENTS.md`
  itself, `README.md`, and the UI mockups (`ui/` and
  `display/ui/lcd_monitor_mockup.html`).
- **Documentation must never go stale after a change.** Before finishing,
  re-check the touched docs against the current code (versions, endpoints,
  partitions, stale thresholds, settings flow, home-screen views, Wi-Fi
  behaviour, build/flash workflow). If a claim in a doc contradicts the
  code, fix the doc in the same change; do not invent features that are
  not in code.
- Version bumps (`ESPGROWATT_VERSION` in `main/config.h`,
  `DISPLAY_VERSION` in `display/main/ui_common.h`) must be reflected in
  `docs/configuration.md`, `docs/web-ui.md`, `display/README.md`, and
  `AGENTS.md` in the same change.

## Inverter devices

- `.231` and `.232` are the production inverter devices on the home LAN
  (STA Wi-Fi). Both run the same firmware, have device PINs set, and are
  updated via OTA only.
- Recovery AP (only when STA fails or no STA config): `ESPGrowatt-Test` /
  `test1234` at `192.168.4.1`, channel 1. This is **not** the device PIN —
  `test1234` is the AP password and the default MQTT password, only.
  **Insecure default:** change both on first setup; do not change the AP
  password without hardware testing. P1-5 (v1.1.7) flags the default MQTT
  password via `mqtt_password_is_default()` and warns on bare
  `growatt`/`jk-bms` topic prefixes (see `GET /mqtt_status` `warnings` /
  `suggested_*` fields) — existing .231/.232 deployments are warned, not
  silently broken.
- HTTP: `GET /version`, `GET /status.json`, `GET /jk_bms`,
  `GET /jk_bms_scan`, `GET /wifi_status`, `GET /mqtt_status`. State-changing
  requests require `X-ESPGrowatt-Pin` (device PIN, 4–31 chars, set via
  `POST /pin`).
- TCP debug on port 1234 (no serial cable): `PING`, `STATUS`, `REGISTERS`,
  `LOG`, `HEAP`, `UPTIME`, `POLL`, `RESET`, `HELP`.
- Verify an update with `GET /version` — it returns
  `{"version": "<git-describe>", "ui": "<ESPGROWATT_VERSION>", "partition":
  "ota_0|ota_1", "offset": ..., "size": ...}`. OTA swaps `ota_0`/`ota_1`
  and reboots; `curl` exit 56/55/52/56 is expected because the device
  restarts mid-upload — retry, don't assume a code bug. OTA over the AP is
  unreliable; prefer the LAN IPs.

## Display

- Waveshare 800×480 LCD + GT911 touch, LVGL. Boot: settings, model,
  LCD/LVGL, Wi-Fi STA, MQTT monitor. Wi-Fi is STA-only: no AP fallback
  and no 30-minute reboot — on disconnect, `wifi_app.c` reconnects
  immediately (see Wi-Fi section).
- NVS namespace `lcdmon`: `wifi_ssid`, `wifi_pass`,
  `mqtt_host`/`mqtt_port`/`mqtt_user`/`mqtt_pass`/`mqtt_tls`, `home_count`
  (1, 2, or 4 devices per home page; default 4), `dN_*` (up to
  4 device slots: name, Growatt prefix, JK-BMS prefix, PIN, enabled).
  Enabled Growatt prefixes and JK prefixes must be unique.
- Subscribes to `<growatt>/#` and `<jk>/#` per enabled device; Growatt
  metrics older than 60 s (`METRICS_STALE_MS`) and JK data older than
  60 s (`JK_FRESH_MS`) are stale on the display. (The inverter's own
  JK-BMS `online` flag still uses 15 s.) Controls send PIN-protected
  MQTT commands.
- Partitions (`display/partitions.csv`): `nvs` 0x9000/0x4000, `phy_init`
  0xf000/0x1000, `otadata` 0xd000/0x2000, `ota_0` 0x10000/0x300000,
  `ota_1` 0x310000/0x300000 (3 MB each, total ≤ 8 MB; ~1.6 MB firmware
  fits). Do not flash the root build to `ttyACM0` and do not OTA the
  display from a different project.
- Build and flash **only** from `display/`: `cd display && idf.py build &&
  idf.py -p /dev/ttyACM0 flash` for the first install. Subsequent updates
  are via OTA: `POST /ota` on the display (Content-Length required, no
  global device PIN — LAN only; stops MQTT polling before
  `esp_ota_begin()`, then `esp_ota_end()` / `esp_ota_set_boot_partition()`
  and reboots; `GET /version` returns `version`/`ui`/`partition`/`offset`/
  `size`). `esp_ota_begin()`/`esp_ota_write()` run in the httpd task;
  `esp_ota_end()`/`esp_ota_set_boot_partition()` run in the internal-DRAM
  `ota_finalize.c` task (16 KiB internal stack, created early in
  `app_main()` before LVGL/net_task), because `esp_image_verify()` ->
  `esp_mmu_map()` -> `esp_cache_freeze_caches_disable_interrupts()` asserts
  a DRAM stack pointer and the PSRAM httpd stack fails it. Before
  finalize, `mqtt_mon_pause_polling()` clears `s_started`/`s_connected`
  and destroys the client, so no MQTT activity occurs during finalize.
  After startup, `esp_ota_mark_app_valid_cancel_rollback()` confirms the
  new image. Display rollback is now enabled (v1.1.11): `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`
  is set in `display/sdkconfig.defaults` (matching the root project), so a
  failed boot of a new image rolls back to the previous slot. It was not
  enabled before v1.1.11. `ota_finalize_begin()` also clears
  `s_pending_handle`/`s_pending_partition` and aborts the handle via
  `esp_ota_abort()` on a 30 s wait timeout, and checks `xSemaphoreGive()`
  in `ota_finalize_task()`. The httpd task stack is 32768 bytes, allocated in PSRAM
  (`MALLOC_CAP_SPIRAM`, matching `main/web_ui.c`), and `httpd_start()` /
  URI-registration `esp_err_t`s are logged, as are MQTT
  `ERROR`/`DISCONNECTED`/init/start failures in `mqtt_mon.c`.
- The home header shows the display version as `ESPGrowatt v1.1.15`
  (`DISPLAY_VERSION` in `display/main/ui_common.h`); the boot log prints
  `LCD monitor v1.1.15 ready`. Bump `DISPLAY_VERSION` on every display
  firmware change, mirroring the inverter's `ESPGROWATT_VERSION`.
- LVGL memory pool (P1-6 evaluation, documentation only): `CONFIG_LV_MEM_SIZE=65536`
  (64 KiB) is the implicit default, not set in `display/sdkconfig.defaults`.
  Screens are rebuilt via `lv_obj_clean()`, so peak live objects are one
  screen at a time; no overflow evidence justifies raising it. See
  `display/README.md` "LVGL memory pool" and `docs/configuration.md`.
  A raise would be a separate `display/sdkconfig.defaults` change plus
  a `DISPLAY_VERSION` bump.
- **P0-5 (v1.1.13 display, v1.1.3 inverter) task watchdog:** `watchdog_init()`
  in both `main/main.c` and `display/main/main.c` initializes `esp_task_wdt`
  with a 15 s timeout (`WATCHDOG_TIMEOUT_MS`), subscribes idle tasks on both
  cores (`idle_core_mask=0x3`), and triggers a panic on timeout. A dedicated
  high-priority `watchdog_heartbeat_task` (priority 11) adds itself via
  `esp_task_wdt_add()` and calls `esp_task_wdt_reset()` every 1000 ms. The
  watchdog is fed only from this task — never from polling, httpd, LVGL,
  MQTT, or Wi-Fi tasks that may block. Both `sdkconfig.defaults` set `CONFIG_ESP_TASK_WDT_EN=y` and
  `CONFIG_ESP_TASK_WDT_INIT=n` so the manual init is the sole startup init
  (runtime timeout/panic are set in `watchdog_init()`; `CONFIG_ESP_TASK_WDT_PANIC`
  / `CONFIG_ESP_TASK_WDT_TIMEOUT_S` depend on `CONFIG_ESP_TASK_WDT_INIT`); if `esp_task_wdt_init()`
  returns `ESP_ERR_INVALID_STATE`, the code reconfigures to the 15 s /
  panic behaviour.
- **P0-2 (v1.1.12) bounds-checks and model-queue safety:** `g_ui.selected`
  and `g_ui.edit_slot` are validated (`0 <= index < DISPLAY_MAX_DEVICES`)
  before every `settings_get()->devices[...]` access in `ui_device.c`
  (`build_device`/`build_inverter`/`build_battery`/`ask_cmd_id`/`dialog_ok`,
  plus `refresh_device`/`ask_bms`), `ui_flow.c` (`update_flow`), and
  `ui_setup.c` (`edit_slot`/`save_device`/`delete_device`). `build_home()`
  resets `g_ui.selected`/`g_ui.edit_slot` to -1 when returning home;
  `clear_ptrs()` intentionally preserves them because `show_screen()` runs
  it after `open_device()`/`edit_slot()` set them. `model_enqueue_topic()`
  now stores the truncated lengths actually copied, so `model_apply_topic()`
  no longer drops messages on a length mismatch; `model_init()` checks both
  `xSemaphoreCreateMutex()` results and bails crash-safely (resetting device
  state, making `model_lock()`/`model_unlock()` no-ops if a mutex fails).
- **Home paging (`home_count`):** the home screen pages enabled devices
  by `home_count` (1, 2, or 4, default 4): `home_page_count()`/
  `home_view_for_page()` in `logic.c` compute `ceil(configured / count)`
  pages, and the view per page is 1 (single), 2 (dual), or 3 (grid) from
  the number of cards on that page. `SETUP_MAIN` shows "Show <n> per page"
  and opens `SETUP_HOME_COUNT` to change it. Swiping on a home card moves
  between pages, tracking `home_state.home_page` (reset in `clear_ptrs()`),
  with a header page indicator "n / pages" and the swipe suppressing the
  trailing card click. The last partial page uses the view for its card
  count. The card disables LVGL gesture bubbling (`gesture_bubble=0`) so
  gesture events reach the card itself; `home_press()`/`home_release()` in
  `ui_home.c` track the press point and page only on a dominant-horizontal
  release movement beyond 40 px (above the 10 px scroll limit, below
  LVGL's 50 px gesture threshold, which also resets on slow drags). A
  swipe sets `swipe_suppress_click` (consumed by `open_device()`) and the
  next card press clears a stale flag, so a truncated release does not
  swallow the next tap. Swipe LEFT (negative `dx` / `LV_EVENT_GESTURE_LEFT`)
  goes to the next page and swipe RIGHT (positive `dx` /
  `LV_EVENT_GESTURE_RIGHT`) to the previous page. Paging is circular:
  `home_page_step()` applies `delta` modulo `pages` via the pure
  `home_next_page()` helper in `logic.c`, so swiping past the last page
  wraps to page 0 and past the first page wraps to the last. `rebuild_home_body()`
  safety-clamps a stale `home_page` after a settings/device change. Unit
  tests cover the wrap in `display/tests/logic_test.c` (`home_next_page`
  cases). `home_page_step()` animates the newly rebuilt home body:
  `animate_home_page()` slides it in from `+/-160 px`
  (`home_page_anim_exec` on `lv_obj_set_x`, 300 ms,
  `lv_anim_path_ease_out`, `early_apply`) to `x=0`, using the raw swipe
  delta (not the wrapped page difference) so a wrap still slides in from
  the side the finger swiped away from (+160 px for next, -160 px for
  previous). The animation is non-blocking and does not alter the
  `swipe_suppress_click` lifecycle.
- **View 1 (single-device home, `home_fill_card`/`refresh_home`):** SOLAR/
  LOAD/BATTERY metrics (108 px, captions Montserrat 14, subs Montserrat
  16, values Montserrat 28, SOC text Montserrat 16), SOLAR TODAY/LOAD TODAY/
  BATTERY power (values Montserrat 28, captions Montserrat 14), and
  AVG CELL/CELL DIFF/MIN-MAX (values Montserrat 28, MIN/MAX Montserrat 20,
  captions Montserrat 14), plus `info` (inverter temperature) and `more`
  (output/charge/BMS age) as single-line CLIP rows (Montserrat 16). There
  is no GRID/INVERTER/ENERGY TOTAL detail row in view 1, and no green
  flow-story or bottom status lines. `info`/`more` are fixed at 20 px, with
  6 px `pad_row` and extra/health flex-grow absorbing remaining space; the
  12 px card pad-bottom is the internal bottom margin. View 2 keeps its
  flow/note rows and Montserrat 12/14 metrics captions/subs. View 3 (P1-4)
  is the compact 204 px grid: extra/flow/health rows in 36 px form with
  Montserrat 14 values, a 24 px title and 48 px metrics, and no
  info/more/note tail.
- **OTA popup and progress:** `POST /ota` shows a centred, non-dismissible
  OTA popup while the upload is in progress. `ota_http.c` sets
  `ui_set_ota_updating(true)` (flag only, no LVGL access from the httpd
  task) before `esp_ota_begin()`, after `mqtt_mon_pause_polling()`. The
  400 ms LVGL tick in `ui.c` renders a full-screen dim overlay with a
  centred panel (560×260) reading "The device is updating." (Montserrat
  24, `COL_TEXT`), a separate red (`COL_BAD`) `DO NOT TURN OFF` label on
  its own line, and "The device will reboot automatically" (Montserrat 16,
  `COL_TEXT`), with flex alignment `LV_FLEX_ALIGN_CENTER` (main/cross/
  place). A progress bar under the text lines shows the upload percentage:
  `ota_http.c` sets a flag-only `ui_set_ota_progress()` counter after each
  successful `esp_ota_write()` (computed as `received * 100 / Content-Length`,
  clamped 0..100), and `ui_set_ota_finalizing()` while `ota_finalize_begin()`
  runs, holding the bar at 100% with a "Verifying firmware..." status. The
  LVGL tick renders/updates the bar (`lv_bar_set_value`) from the volatile
  counters, never from the httpd task. Aborts reset the counters via
  `ota_popup_abort()`. The overlay absorbs touches and blocks navigation
  until the flag is cleared on an OTA abort/failure or the device reboots
  (fresh boot resets the flag). The panel border stays `COL_WARN`.
- **MQTT startup:** the upstream MQTT worker task allocates a 6,144-byte
  internal-DRAM stack (plain `xTaskCreate`/`xTaskCreatePinnedToCore`, no
  `MALLOC_CAP_SPIRAM`), so the LVGL adapter task (16 KiB) is moved to PSRAM
  (`stack_in_psram = true`) in `display/main/main.c`, freeing enough
  internal heap for the MQTT worker. The upstream `WithCaps` variant
  (`xTaskCreatePinnedToCoreWithCaps` / `xTaskCreateWithCaps` with
  `MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT`) is stored at
  `display/patches/mqtt_client_psram.patch` but is not applied by default:
  no clean local component override exists for the IDF mqtt component, so
  patching `$IDF_PATH` is not reproducible. `display/main/mqtt_mon.c` logs
  `esp_get_free_internal_heap_size()`/`esp_get_free_heap_size()` before
  `esp_mqtt_client_init()`/`esp_mqtt_client_start()` and, on failure, backs
  off 5 s -> 10 s -> 30 s (capped) instead of retrying every 500 ms;
  successful start, pause, resume, and settings apply reset the backoff.
  The `ota_finalize` internal-DRAM task, the OTA popup/progress, and
  `net_task`/httpd PSRAM stacks are unchanged.
- `SETUP_MAIN` (Settings landing page) shows the assigned STA IP via
  `wifi_app_ip()`: `Wi-Fi: <SSID> - <IP>` when connected (plain ASCII
  hyphen, since the em dash U+2014 is not in the Montserrat 14 glyph
  range 0x20-0x7F/0xB0/0x2022), `No IP` when not connected.

## Versioning

- The user-visible inverter version is `ESPGROWATT_VERSION` in `main/config.h`
  (currently `1.1.8`). It is also stamped into all six page footers in
  `main/web_ui.c` and returned as `ui` by `GET /version`; `main/web/app.js`
  overwrites `.fw-version` from `/version` at runtime. Bump it (and
  `docs/configuration.md` / `docs/web-ui.md`) whenever firmware or UI changes.
  **P1-8 (v1.1.8, inverter only):** fix the `.231` crash-loop (30 panics in
  45 s, `StoreProhibited`, `PC: 0x403837f2`, `EXCVADDR: 0x008c1ec0`, before
  `esp_ota_mark_app_valid_cancel_rollback()`, so no rollback). Root cause:
  `app_main()` called `mqtt_client_init()`/`mqtt_client_start()` before Wi-Fi
  STA had an IP — the upstream MQTT worker then failed with
  `esp-tls: Host is unreachable`, disconnected, and the reconnect path
  re-created the client while the worker was still connecting. v1.1.8 defers
  MQTT until Wi-Fi STA is connected (IP event) or AP fallback: `app_main()`
  no longer calls init/start; it marks a start pending and `mqtt_client_service()`
  (polling task) starts it only when `mqtt_client_wifi_ready()` (STA IP or AP
  mode). `mqtt_client_start()` itself guards re-entry (already connected) and
  defers when Wi-Fi is not ready, and the Wi-Fi IP handler only notifies
  (`mqtt_client_notify_wifi_ready()`). Double-init is removed from `app_main`;
  `mqtt_client_init()`/`start()`/`stop()` are serialized by a new `s_mqtt_mutex`
  (also protecting publish topic-prefix snapshots and the `connected` flag),
  and `mqtt_client_service()` consumes pending/reconnect flags under a
  `s_mqtt_state_mux` spinlock. Backoff (5 s -> 10 s -> 30 s), `ENABLE_WRITE_TEST`,
  and the 15 s watchdog are unchanged. `.232` was not touched; do not flash
  `.231` with this build until verified via `ttyACM0` first.
  **P1-5 (v1.1.7, inverter only):** `POST /mqtt_config` in `main/web_ui.c` now
  validates effective topic prefixes before any mutation via
  `mqtt_validate_topic_prefixes()` in `main/mqtt_client_app.c` (empty prefixes
  and Growatt/JK collisions rejected with `400 Bad Request`; bare defaults
  `growatt`/`jk-bms` warned via `mqtt_log_topic_prefix_warning()`, not
  rejected, so existing .231/.232 deployments are not broken silently).
  `GET /mqtt_status` returns `default_growatt_topic`/`default_jk_topic`/
  `both_default_topics`/`suggested_growatt_topic`/`suggested_jk_topic`/
  `default_mqtt_password`/`warnings`; `mqtt_suggest_unique_prefix()` suggests
  `growatt-<device_id>` (when set and alphanumeric) else `growatt-<STA MAC
  hex>`. `settings_load()` in `main/settings.c` and `mqtt_client_init()` log
  the same warnings. The default MQTT password `test1234` is flagged via
  `mqtt_password_is_default()`, not removed. Display: STA-only (no AP
  fallback, no 30-minute reboot — `wifi_app.c` calls `esp_wifi_connect()`
  immediately on disconnect); inverter fallback is STA -> AP with 8 retries
  every 2 s then a 30-minute reboot. This is an inverter-only change — it
  does not touch the display firmware or `DISPLAY_VERSION`.
  **P1-3 (v1.1.6, inverter only):** `main/mqtt_client_app.c` now has explicit
  MQTT reconnect/backoff mirroring display `mqtt_mon.c`: `MQTT_EVENT_DISCONNECTED`
  (and `MQTT_EVENT_ERROR`) and `esp_mqtt_client_init()`/`esp_mqtt_client_start()`
  failures schedule a restart with 5 s -> 10 s -> 30 s backoff, consumed by
  `mqtt_client_service()`; success / `mqtt_client_stop()` / `mqtt_client_init()`
  clear the backoff. The restart respects `mqtt_enabled` (client `enabled`) and
  defers during `polling_is_paused()` (OTA / `polling_pause()`). Retained JK
  state is no longer suppressed when the BMS is offline/stale (> 15 s):
  `mqtt_client_publish_jk_bms()` always publishes retained `status`
  (`online`/`offline`), `binary_sensor/jk-bms_online_status/state`,
  `binary_sensor/jk-bms_jk_fresh/state`, charging/discharging/balancing and
  switch states (OFF when stale), and only publishes sensor/number/legacy
  topics when fresh. This is an inverter-only change — it does not touch the
  display firmware or `DISPLAY_VERSION`.
  **P1-2 (v1.1.5 inverter, v1.1.14 display):** httpd handlers in `main/web_ui.c`
  (`wifi_config`, `mqtt_config`, `device_id`, `mqtt_status`, `poll_interval`,
  `jk_bms_connect`/`scan_connect`, `jk_bms_scan`, `jk_config`,
  `write_holding_setting`, `toggle`, `holding_write_allowed`, redirect
  handlers) take `app_state_take_lock()` / `app_state_give_lock()` around
  direct `g_state` reads/writes and release before calling
  `settings_save_*()` or `mqtt_client_init()`/`start()`/`stop()`.
  `settings_save_*()` in `main/settings.c` snapshots `g_state` under the
  same lock before writing NVS; `device_pin_store()`/`device_pin_is_set()`/
  `device_pin_matches()` and `polling_start()`/`polling_stop()` also take
  the lock, and `mqtt_client_init()` reads `g_state` under the lock.
  In `main/state.c`, `s_write_pending`/`s_write_done`/`s_write_async` are
  only read/written under `s_write_mutex` (via `write_lock()` /
  `write_unlock()` / `write_is_pending()` / `write_is_done()`), with the
  Modbus write done outside the lock, and `xSemaphoreCreateMutex()` returns
  are checked in `app_state_init()`. Display: `settings.c` creates a
  settings mutex in `settings_init()` (checked), `settings_save()`
  snapshots `s_cfg` under it and releases before NVS I/O, and
  `ui_setup.c` guards `entry_done()`/`join_wifi()`/`save_broker()`/
  `toggle_tls()`/`save_device()`/`delete_device()` writes with the same
  lock; `load_str()` now truncates stored strings into a scratch buffer
  (mirroring `main/settings.c`).
  **P1-1 (v1.1.4, inverter only):** `modbus_write_single_register()` in
  `main/growatt_modbus.c` now uses `read_write_response_scan()` with the
  same header-scan / TX-echo discard protection as reads — stray bytes
  are discarded, the first matching frame is treated as TX echo, and the
  second matching frame is validated (slave, function, address, value,
  CRC). The global 900 ms `MIN_COMMAND_GAP_MS` gap is tracked in
  `modbus_client_t.last_request_tick` by `modbus_wait_for_gap()` /
  `modbus_record_request()` on every TX (reads, writes, raw captures), so
  the first read, reads after a write, and writes after a read wait for
  the gap; `poll_once()` in `main/main.c` no longer uses a local
  `last_request_ms` / `wait_for_gap()`, and `inverter_write_service()` in
  `main/state.c` calls `modbus_wait_for_gap()` instead of a fixed 900 ms
  delay. `modbus_write_multiple_registers()` no longer delays 200 ms
  between sequential writes (each single write enforces the gap itself).
  On any chunk failure in `poll_once()`, `poll_chunk_failed()` clears
  `input_valid`/`holding_valid`, sets `modbus_online` false, records
  `last_error`, and increments `failure_count` (input 45-89, input 90-97,
  holding 0-44, holding 45-89, holding 90-112 — not just the first chunk).
  This is an inverter-only change — it does not touch the display firmware
  or `DISPLAY_VERSION`.
  **P0-5 (v1.1.3, both projects):** task watchdog — `watchdog_init()` /
  `watchdog_heartbeat_task()` in `main/main.c` (and `display/main/main.c`)
  initialize `esp_task_wdt` at 15 s, subscribe idle tasks on both cores,
  and panic on timeout; fed only by the high-priority heartbeat task.
  **P0-4 (v1.1.2, inverter only):** `ENABLE_WRITE_TEST` is now enforced.
  `inverter_write_holding()` / `inverter_write_holding_async()` in
  `main/state.c` and the MQTT `command/toggle` / `command/output` paths in
  `main/mqtt_client_app.c` check `ENABLE_WRITE_TEST`; when 0, writes are
  blocked and logged clearly, and when 1 they are allowed (PIN still
  required for HTTP via `write_holding_setting()`, PIN token still required
  for MQTT). `modbus_write_single_register()`, `modbus_write_holding_register()`,
  `modbus_write_multiple_registers()` and all `modbus_set_*()` helpers in
  `main/growatt_modbus.c` also return `MB_ERR_INVALID_PARAMS` when
  `ENABLE_WRITE_TEST` is 0, so writes are blocked unless
  `ENABLE_WRITE_TEST=1`. This is an inverter-only change — it does not touch
  the display firmware or `DISPLAY_VERSION`.
  **P0-3 (v1.1.1, inverter only):** `modbus_transaction()` in
  `main/growatt_modbus.c` now validates `client`/`out` and `count` (1..48)
  and checks `byte_count == count*2` (and `<=96`) before reading data into
  `data[96]`/`full_response[3+96+2]`; `append_raw()` only counts a byte when
  the whole `"%02x "` entry was written, and `format_hex()` guards
  `out_size < 4`. `url_decode_inplace()` in `main/web_ui.c` only reads
  `r[1]`/`r[2]` when both exist (`*r`, `*(r+1)`, and `*(r+2)` non-null), so a
  trailing `%` is left untouched. The OTA handler's dead
  `received != expected` check was removed, and `esp_ota_end()` failure
  does not call `esp_ota_abort()` again (the handle is already freed).
  This is an inverter-only fix — it does not touch the display firmware
  or `DISPLAY_VERSION`.
  The display version is `DISPLAY_VERSION` in `display/main/ui_common.h`
  (currently `1.1.15`); bump it on every display firmware change and
  reflect it in `display/README.md`, `docs/ota.md`, `docs/README.md`, and
  `AGENTS.md`. v1.1.15 (P1-4, UI-1/UI-7/UI-5) fixes view 3: it now reuses
  view 2's extra/flow/health rows in compact form (36 px rows, Montserrat
  14 values, 24 px title, 48 px metrics, no info/more/note tail — the 204 px
  grid row cannot fit view 2's 52/56 px rows); `update_flow()` retains the
  last good SOC on stale instead of clearing the arc to 0; Battery cell
  tiles are 44 px and hide tiles beyond `cell_count`; and `go_back()` on
  Welcome is a no-op (preserving `first_boot`). v1.1.14 (P1-2) adds the
  settings mutex / locked `settings_save()` and `ui_setup.c` guards
  described above. v1.1.13 (P0-5)
  adds the same 15 s task watchdog as v1.1.3 above (display heartbeat
  priority 11, above `ota_finalize` at 6 and `net_task` at 5).
- `git describe` (`<sha>-dirty` if uncommitted) is the `version` field in
  `/version`; a dirty build means uncommitted changes were flashed.

## Commit policy

- **Delegate git work to the Git expert subagent.** The PM must not run
  `git commit` directly; the Git expert inspects `git status` / `git diff`,
  splits dirty changes into per-feature commits, and reports back.
- **Do not commit automatically.** Do not run `git commit` just because a
  change was made, a build succeeded, or a device was flashed.
- When a feature is ready — built, verified on hardware (OTA / `ttyACM0`),
  and its docs are updated — **ask the user** whether to commit, and only
  commit after they say yes.
- Before asking, report what changed (`git status --short`, `git diff --stat`)
  and propose a commit message; commit only the files belonging to that
  feature. Never include unrelated dirty files, `build/`, or `sdkconfig` in
  a commit.
- A clean, committed tree is the baseline for the next version bump:
  `git describe` shows `<sha>` (not `-dirty`) only after a commit.

## Hardware / protocol

- UART1: TX GPIO 17, RX GPIO 18, 9600 8N1, slave 1, CRC-16 Modbus, ≥900 ms
  between commands, max 45 words/request. `MODBUS_SWAP_TX_RX=1` is software
  compensation for the HW-027 wiring — do not swap the RS-232 wires and
  software at the same time.
- JK-BMS is **BLE only** (no Modbus RTU/CAN): service `0xFFE0`,
  characteristic `0xFFE1`, command header `AA 55 90 EB`, response
  `55 AA EB 90`, 300-byte frames, CRC = sum8. `0x96` settings, `0x97`
  device info, `0x02` cell info streams. Cell parsing is limited to
  `cell_count` from the settings frame; trailing slots are zeroed and
  `GET /jk_bms` / the JK-BMS page only show the reported count so unused
  cells (0.000 V) never win MIN.
- Persistence: NVS namespace `settings` — survives reboot/power loss.
  Defaults come from `config.h` if no stored value.

## Wi-Fi

- Dual-mode: if STA config is enabled with non-empty SSID/password,
  `wifi_monitor_task` retries STA up to `STA_RECONNECT_MAX` (8) times
  every `STA_RECONNECT_GAP_MS` (2000 ms) before falling back to the
  recovery AP. A later disconnect after a successful join is retried the
  same way. After the AP fallback, the device reboots after
  `AP_STA_RETRY_REBOOT_MS` (30 minutes) to try the configured Wi-Fi again
  (intentional AP mode with no STA config does not reboot). If no STA
  setup, start AP. `POST /wifi_config` sets STA SSID/password +
  `enabled` and reboots; `GET /wifi_status` reports mode/STA state/IP.
- **Display divergence (P1-5 documentation):** the display is STA-only —
  `wifi_app.c` calls `esp_wifi_connect()` immediately on
  `WIFI_EVENT_STA_DISCONNECTED`, with no AP fallback, no retry counter /
  gap, and no 30-minute reboot. The inverter fallback is STA -> AP with
  8 retries every 2 s, then a 30-minute reboot. Do not copy the inverter
  AP-fallback behaviour to the display.

## Build / flash workflow

```bash
source /home/gtrig/esp/esp-idf/export.sh
cd /home/gtrig/Projects/Personal/Arduino/ESPGrowatt
idf.py build
# Inverters: OTA (PIN required)
curl -X POST -H "X-ESPGrowatt-Pin: <pin>" --data-binary @build/ESPGrowatt.bin http://192.168.8.231/ota
curl -X POST -H "X-ESPGrowatt-Pin: <pin>" --data-binary @build/ESPGrowatt.bin http://192.168.8.232/ota
# Display: separate project, first install via ttyACM0, subsequent updates via OTA
cd display && idf.py build && idf.py -p /dev/ttyACM0 flash
# Display OTA: curl -X POST --data-binary @display/build/ESPGrowattDisplay.bin http://<display-ip>/ota
# (use POST, not `curl -T`: -T sends PUT and the display rejects it with 405)
# (no PIN — verify with GET /version; do not flash the root build to ttyACM0)
```

Always verify with `GET /version` after an OTA and `GET /jk_bms` /
`GET /status.json` before declaring success. Do not flash the root build
to `ttyACM0` (that device is the display) and do not OTA the display from
a different project.
