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
  out-of-order deployments when multiple agents have unmerged work),
  or a senior documentation expert (responsible for keeping `AGENTS.md`,
  `display/README.md`, `docs/*.md`, and UI mockups accurate and up to
  date after every change).
- When receiving a message, delegate it to an expert subagent accordingly
  (do not do the implementation yourself unless the message is a direct
  question or a trivial, low-risk edit). Give the subagent the relevant
  context from this file and the current `git status` / diff, and let it
  report back with changes and verification.
- Keep documentation up to date whenever a change is made (see
  ## Documentation — mandatory below), and never commit automatically —
  ask the user before committing.

## Layout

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
  LCD/LVGL, Wi-Fi STA, MQTT monitor.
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
- Build and flash **only** from `display/`: `cd display && idf.py build &&
  idf.py -p /dev/ttyACM0 flash` for the first install. Subsequent updates
  are via OTA: `POST /ota` on the display (Content-Length required, no
  global device PIN — LAN only; stops MQTT polling before
  `esp_ota_begin()`, then `esp_ota_end()` / `esp_ota_set_boot_partition()`
  and reboots; `GET /version` returns `version`/`ui`/`partition`/`offset`/
  `size`). Display partitions (introduced in v1.0.9): `nvs` 0x9000/0x4000 (shrunk
  from 0x6000 to fit `otadata` before `phy_init`), `phy_init`
  0xf000/0x1000, `otadata` 0xd000/0x2000, `ota_0` 0x10000/0x300000,
  `ota_1` 0x310000/0x300000 (3 MB each, total ≤ 8 MB; ~1.6 MB firmware
  fits). Do not flash the root build to `ttyACM0` and do not OTA the
  display from a different project.
- The home header shows the display version as `ESPGrowatt v1.1.3`
  (`DISPLAY_VERSION` in `display/main/ui_common.h`); the boot log prints
  `LCD monitor v1.1.3 ready`. Bump `DISPLAY_VERSION` on every display
  firmware change, mirroring the inverter's `ESPGROWATT_VERSION`.
- In v1.1.0, the home screen pages enabled devices by `home_count`
  (1, 2, or 4, default 4): `home_page_count()`/`home_view_for_page()` in
  `logic.c` compute `ceil(configured / count)` pages, and the view per
  page is 1 (single), 2 (dual), or 3 (grid) from the number of cards on
  that page. `SETUP_MAIN` shows "Show <n> per page" and opens
  `SETUP_HOME_COUNT` to change it; swiping left/right on a home card
  moves between pages, tracking `home_state.home_page` (reset in
  `clear_ptrs()`), with a header page indicator "n / pages" and the swipe
  suppressing the trailing card click. The last partial page uses the view
  for its card count, preserving the v1.0.8/v1.0.10 view-1 height fixes.
- In v1.1.1, swipe paging was fixed (`home_card()` in `ui_home.c`): LVGL
  gesture events were bubbling to the screen root because the card
  (and its children) default to `gesture_bubble=1`, so `home_gesture()`
  never received `LV_EVENT_GESTURE_LEFT`/`RIGHT` and the trailing click
  opened a device instead. The card now disables gesture bubbling so the
  gesture reaches the card itself, and `home_press()`/`home_release()`
  track the press point and page only on a dominant-horizontal release
  movement beyond 40 px (above the 10 px scroll limit, below LVGL's
  50 px gesture threshold, which also resets on slow drags). A swipe
  sets `swipe_suppress_click` (consumed by `open_device()`) and the next
  card press clears a stale flag, so a truncated release does not swallow
  the next tap. `home_page_step()` clamped into 0..`pages`-1 (superseded
  by the circular wrap in v1.1.3) and rebuilt via
  `rebuild_home_body()`/`refresh_home()` for both gesture and manual
  release paths.
- In v1.1.2, the swipe direction was reversed (`home_gesture()` and
  `home_release()` in `ui_home.c`): swipe LEFT (negative `dx` /
  `LV_EVENT_GESTURE_LEFT`) now goes to the next page, swipe RIGHT
  (positive `dx` / `LV_EVENT_GESTURE_RIGHT`) to the previous page —
  the previous mapping (right → next) was reported as "in reverse".
  `home_page_step()` now also animates the newly rebuilt home body:
  `animate_home_page()` slides it in from `+/-160 px` (`home_page_anim_exec`
  on `lv_obj_set_x`, 300 ms, `lv_anim_path_ease_out`, `early_apply`)
  to `x=0`, so a page change is visible instead of an instant rebuild.
  The animation is non-blocking and does not alter the `swipe_suppress_click`
  lifecycle or the v1.0.8/v1.1.0/v1.1.1 height fixes.
- In v1.1.3, home paging became circular: `home_page_step()` in `ui_home.c`
  no longer clamps into 0..`pages`-1 but applies `delta` modulo `pages`
  via the pure `home_next_page()` helper in `logic.c`, so swiping past the
  last page wraps to page 0 and swiping past the first page wraps to the
  last page. `animate_home_page()` keeps using the raw swipe delta (not
  the wrapped page difference), so a wrap still slides in from the side
  the finger swiped away from (+160 px for next, -160 px for previous).
  The `swipe_suppress_click` lifecycle, the header "n / pages" indicator,
  and the v1.0.8/v1.1.0/v1.1.1/v1.1.2 height fixes are preserved.
  `rebuild_home_body()` still safety-clamps a stale `home_page` after a
  settings/device change. Unit tests cover the wrap in
  `display/tests/logic_test.c` (`home_next_page` cases).
- In v1.0.11, `display/main/ota_http.c` increased the httpd task stack from
  16384 to 32768 (matching `main/web_ui.c`) and logs the `esp_err_t` from
  `httpd_start()`/URI registration; `display/main/mqtt_mon.c` logs
  `MQTT_EVENT_ERROR`/`DISCONNECTED` and `esp_mqtt_client_init()`/`start()`
  failures, so `httpd_start` / MQTT failures are diagnosable from serial logs.
- `SETUP_MAIN` (Settings landing page) shows the assigned STA IP via
  `wifi_app_ip()`: `Wi-Fi: <SSID> - <IP>` when connected (plain ASCII
  hyphen, since the em dash U+2014 is not in the Montserrat 14 glyph
  range 0x20-0x7F/0xB0/0x2022), `No IP` when not connected.
- Single-device home (view 1, `home_fill_card`/`refresh_home`): SOLAR/LOAD/
  BATTERY metrics, SOLAR TODAY/LOAD TODAY/BATTERY power, AVG CELL/CELL
  DIFF/MIN-MAX, and GRID/INVERTER/ENERGY TOTAL rows, plus info (inverter
  temperature) and more (output/charge/BMS age) as single-line CLIP rows.
  The green flow-story and bottom status lines were removed in v1.0.7.
  In v1.0.8 the detail row reserves an explicit 80 px height (min 72) for
  its three-line content and info/more are fixed at 20 px, so the
  GRID/INVERTER/ENERGY TOTAL sub-labels and the info/more rows no longer
  clip at the card bottom; extra/health keep flex-grow to absorb the
  remaining free space, with the 12 px card bottom padding as the internal
  bottom margin. Views 2/3 keep their flow/note rows.

## Versioning

- The user-visible inverter version is `ESPGROWATT_VERSION` in `main/config.h`
  (currently `1.1.0`). It is also stamped into all six page footers in
  `main/web_ui.c` and returned as `ui` by `GET /version`; `main/web/app.js`
  overwrites `.fw-version` from `/version` at runtime. Bump it (and
  `docs/configuration.md` / `docs/web-ui.md`) whenever firmware or UI changes.
- The next inverter update starts at `1.1.0` (subversion bump, not a patch).
  Use `1.1.1`, `1.2.0`… going forward. Never reuse `1.0.42`/`1.0.43` — they
  are superseded.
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
# Display OTA: curl -T display/build/ESPGrowattDisplay.bin http://<display-ip>/ota
# (no PIN — verify with GET /version; do not flash the root build to ttyACM0)
```

Always verify with `GET /version` after an OTA and `GET /jk_bms` /
`GET /status.json` before declaring success. Do not flash the root build
to `ttyACM0` (that device is the display) and do not OTA the display from
a different project.
