# ESPGrowatt Project

Load this before any work in this repo or when flashing, verifying, or
diagnosing either device.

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
  `mqtt_host`/`mqtt_port`/`mqtt_user`/`mqtt_pass`/`mqtt_tls`, `dN_*` (up to
  4 device slots: name, Growatt prefix, JK-BMS prefix, PIN, enabled).
  Enabled Growatt prefixes and JK prefixes must be unique.
- Subscribes to `<growatt>/#` and `<jk>/#` per enabled device; Growatt data
  older than 20 s is stale, JK data older than 15 s is stale. Controls send
  PIN-protected MQTT commands.
- Build and flash **only** from `display/`: `cd display && idf.py build &&
  idf.py -p /dev/ttyACM0 flash`. Display partitions: `nvs` 0x9000/0x6000,
  `phy_init` 0xf000/0x1000, `factory` 0x10000/6M. No OTA — there is no
  `/ota` on the display.
- The home header shows the display version as `ESPGrowatt v1.0.0`
  (`DISPLAY_VERSION` in `display/main/ui_common.h`); the boot log prints
  `LCD monitor v1.0.0 ready`. Bump `DISPLAY_VERSION` on every display
  firmware change, mirroring the inverter's `ESPGROWATT_VERSION`.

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

- Dual-mode: if STA config is enabled with non-empty SSID/password, try STA
  **once** and never retry from the event handler (retries flap the AP
  profile: `wifi:new:<1,0> / <1,1>`). On disconnect without IP,
  `wifi_monitor_task` switches to AP. If no STA setup, start AP.
  `POST /wifi_config` sets STA SSID/password + `enabled` and reboots;
  `GET /wifi_status` reports mode/STA state/IP.

## Build / flash workflow

```bash
source /home/gtrig/esp/esp-idf/export.sh
cd /home/gtrig/Projects/Personal/Arduino/ESPGrowatt
idf.py build
# Inverters: OTA (PIN required)
curl -X POST -H "X-ESPGrowatt-Pin: <pin>" --data-binary @build/ESPGrowatt.bin http://192.168.8.231/ota
curl -X POST -H "X-ESPGrowatt-Pin: <pin>" --data-binary @build/ESPGrowatt.bin http://192.168.8.232/ota
# Display: separate project, ttyACM0 only
cd display && idf.py build && idf.py -p /dev/ttyACM0 flash
```

Always verify with `GET /version` after an OTA and `GET /jk_bms` /
`GET /status.json` before declaring success. Do not flash the root build
to `ttyACM0` (that device is the display) and do not OTA the display.
