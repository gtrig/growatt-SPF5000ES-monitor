# ESPGrowatt Project

Load this before any work in this repo or when flashing, verifying, or
diagnosing either device. This file describes **how the PM and subagents
should act**. History is preserved in `CHANGELOG.md` only.

## Role: Project Manager

- Act as a project manager assigning tasks to subagents. Create subagents
  with expertise appropriate to the task — for example, a UI/UX expert, a
  senior embedded developer expert, a senior ESP-IDF / firmware expert, a
  senior embedded C expert, a senior MQTT / networking expert, a senior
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
  agent may deploy a device), or a senior documentation expert
  (responsible for keeping `CHANGELOG.md`, `display/README.md`,
  `docs/*.md`, and UI mockups accurate and up to date after every change
  — **not** `AGENTS.md`).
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

## AGENTS.md — do not edit

- **Subagents must NOT edit `AGENTS.md`.** This file is a guide for
  agents and subagents, not a changelog. It is maintained only by the
  user / PM, directly.
- Subagents must not add history, version entries, `P0`/`P1` notes, or
  "previously / now / before" narratives to `AGENTS.md`. Document changes
  only in `CHANGELOG.md`, `display/README.md`, `docs/*.md`, and UI
  mockups.
- If a subagent believes `AGENTS.md` is stale, it must report it in its
  report back to the PM — it must not fix it itself.
- `AGENTS.md` must describe current behaviour only, in present tense.
  Version numbers in this file are current-state facts, not history.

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
  every change. **`CHANGELOG.md`** records version history; it is not a
  substitute for current-state documentation.

## Documentation — mandatory

- **Every code change must be accompanied by updating the relevant
  documentation in the same change.** Documentation is part of the change,
  not a follow-up: no code-only changes without docs.
- Update, as appropriate: `CHANGELOG.md` (history only), `display/README.md`,
  `docs/*.md`, `README.md`, and the UI mockups (`ui/` and
  `display/ui/lcd_monitor_mockup.html`). **Do not update `AGENTS.md`
  from a subagent** (see ## AGENTS.md — do not edit above).
- **Documentation must never go stale after a change.** Before finishing,
  re-check the touched docs against the current code (versions, endpoints,
  partitions, stale thresholds, settings flow, home-screen views, Wi-Fi
  behaviour, build/flash workflow). If a claim in a doc contradicts the
  code, fix the doc in the same change; do not invent features that are
  not in code.
- Version bumps (`ESPGROWATT_VERSION` in `main/config.h`,
  `DISPLAY_VERSION` in `display/main/ui_common.h`) must be reflected in
  `docs/configuration.md`, `docs/web-ui.md`, `display/README.md`,
  `docs/README.md`, and `CHANGELOG.md` in the same change.

## Versioning

- Version format is `major.minor.patch`, and **every component is a
  single digit, 0–9**. Never use a two-digit component (e.g. `1.10`,
  `1.2.10`, `2.10`).
- Bump the lowest component that changes. When a component reaches 9,
  reset it to 0 and bump the next-higher component: `x.y.9` → `x.(y+1).0`;
  `x.9.y` → `(x+1).0.y`; `9.9.y` → `10.0.y` is not allowed — bump major
  and reset minor/patch instead, keeping each component single-digit.
  In practice: increment patch; when patch reaches 9, reset patch to 0
  and increment minor; when minor reaches 9, reset minor to 0 and
  increment major.
- Both projects (inverter `ESPGROWATT_VERSION` and display
  `DISPLAY_VERSION`) bump together, and all version strings in
  `main/web_ui.c`, `display/ui/lcd_monitor_mockup.html`, and docs must
  match in the same change.
- The next version after the current `1.2.16` is `1.3.0` (patch
  overflow: reset patch to 0, increment minor).

### RC (under development)

- While a feature is under development, do **not** bump the version —
  use a Release Candidate suffix on the target version instead:
  `x.y.z-rcN` (e.g. `1.3.0-rc1`, `1.3.0-rc2`). Increment only `rcN` per
  iteration; never increment major/minor/patch while developing.
- RC builds are uncommitted and undeployed: only the distribution
  expert may build/flash/OTA, and only after verification may a feature
  become final. Do not assign a final `x.y.z` version until the feature
  has been built, verified on hardware, and deployed.
- The final version (no `-rcN` suffix) replaces the RC version in the
  same change that is verified and deployed; docs and `CHANGELOG.md`
  are updated to the final version at that point, not to each RC.

## Current devices

- `.231` and `.232` are production inverter devices on the home LAN
  (STA Wi-Fi). Both run the same firmware (currently `1.2.8`), have
  device PINs set, and are updated via OTA only.
- **RC deployment rule (`.232`):** never push RC (`x.y.z-rcN`) builds
  to `.232` — it has no easy physical access if a build breaks. Use
  `.231` only for debugging RCs. Push to `.232` only after `.231` has
  been verified stable (with `GET /version`, `GET /jk_bms`, and
  `GET /status.json`) and the distribution expert is confident nothing
  breaks. Final (non-RC) builds may go to `.232` only after `.231`
  verification passes.
- Recovery AP (only when STA fails or no STA config): `ESPGrowatt-Test` /
  `test1234` at `192.168.4.1`, channel 1. This is **not** the device PIN —
  `test1234` is the AP password and the default MQTT password, only.
- HTTP: `GET /version`, `GET /status.json`, `GET /jk_bms`,
  `GET /jk_bms_scan`, `GET /wifi_status`, `GET /mqtt_status`,
  `GET /syslog_status`. State-changing requests require
  `X-ESPGrowatt-Pin` (device PIN, 4–31 chars, set via `POST /pin`).
- TCP debug on port 1234 (no serial cable): `PING`, `STATUS`,
  `REGISTERS`, `LOG`, `HEAP`, `UPTIME`, `POLL`, `RESET`, `HELP`.
- Verify an update with `GET /version` — it returns
  `{"version": "<git-describe>", "ui": "<ESPGROWATT_VERSION>",
  "partition": "ota_0|ota_1", "offset": ..., "size": ...}`. OTA swaps
  `ota_0`/`ota_1` and reboots; `curl` exit 56/55/52/56 is expected
  because the device restarts mid-upload — retry, don't assume a code
  bug. OTA over the AP is unreliable; prefer the LAN IPs.
- Display: STA-only, no AP fallback and no 30-minute reboot. HTTP:
  `GET /version`, `GET /syslog_status`, `POST /ota`,
  `POST /syslog_config` (no PIN, LAN only).

## Hardware / protocol

- UART1: TX GPIO 17, RX GPIO 18, 9600 8N1, slave 1, CRC-16 Modbus,
  ≥900 ms between commands, max 45 words/request.
  `MODBUS_SWAP_TX_RX=1` is software compensation for the HW-027 wiring —
  do not swap the RS-232 wires and software at the same time.
- JK-BMS is **BLE only** (no Modbus RTU/CAN): service `0xFFE0`,
  characteristic `0xFFE1`, command header `AA 55 90 EB`, response
  `55 AA EB 90`, 300-byte frames, CRC = sum8. `0x96` settings, `0x97`
  device info, `0x02` cell info streams. Cell parsing is limited to
  `cell_count` from the settings frame; trailing slots are zeroed.
- Persistence: NVS namespace `settings` (inverter) and `lcdmon`
  (display) — survives reboot/power loss. Defaults come from `config.h`
  if no stored value.

## Wi-Fi

- Inverter: STA retries up to `STA_RECONNECT_MAX` (8) times every
  `STA_RECONNECT_GAP_MS` (2000 ms) before falling back to the recovery
  AP. After AP fallback the device reboots after `AP_STA_RETRY_REBOOT_MS`
  (5 minutes) to try the configured Wi-Fi again (intentional AP mode
  with no STA config does not reboot). `POST /wifi_config` sets STA
  SSID/password + `enabled` and reboots; `GET /wifi_status` reports
  mode/STA state/IP.
- Display divergence: the display is STA-only — `wifi_app.c` calls
  `esp_wifi_connect()` immediately on `WIFI_EVENT_STA_DISCONNECTED`,
  with no AP fallback, no retry counter / gap, and no 5-minute reboot.
  Do not copy the inverter AP-fallback behaviour to the display.
- `FAILSAFE_OUTPUT` in `main/config.h` (currently `1`): when `1`,
  `wifi_failsafe_reenable_output()` in `main/main.c` auto-re-enables
  the inverter output only on a Wi-Fi STA failure transition, if
  `holding_valid && holding[0] == 0x0100` and polling is enabled,
  throttled to once per 30 s, and never during OTA. The 5-minute timer
  applies regardless of `FAILSAFE_OUTPUT`.

## Build / flash workflow

```bash
source /home/gtrig/esp/esp-idf/export.sh
cd /home/gtrig/Projects/Personal/Arduino/ESPGrowatt
idf.py build
# Inverters: OTA (PIN required). RC builds: .231 only — never .232.
# Final builds: .231 first, verify, then .232.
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

## Commit policy

- **Delegate git work to the Git expert subagent.** The PM must not run
  `git commit` directly; the Git expert inspects `git status` / git diff,
  splits dirty changes into per-feature commits, and reports back.
- **Do not commit automatically.** Do not run `git commit` just because a
  change was made, a build succeeded, or a device was flashed.
- When a feature is ready — built, verified on hardware (OTA /
  `ttyACM0`), and its docs are updated — **ask the user** whether to
  commit, and only commit after they say yes.
- Before asking, report what changed (`git status --short`, `git diff
  --stat`) and propose a commit message; commit only the files belonging
  to that feature. Never include unrelated dirty files, `build/`, or
  `sdkconfig` in a commit.
- A clean, committed tree is the baseline for the next version bump:
  `git describe` shows `<sha>` (not `-dirty`) only after a commit.
