# TODO

Open, forward-looking items only. Completed work is recorded in `CHANGELOG.md`.
Delegate each item to the appropriate expert subagent before implementing.

## Display OTA stability

- [ ] Investigate display OTA stalls (uploads stall / reset while `GET /version`
      still reports the previous partition). Retry and confirm the partition
      swap before declaring success. `POST /ota` on the display is unauthenticated
      (LAN only); do not flash the root inverter build to `ttyACM0` and do not
      OTA the display from a different project. OTA over the AP is unreliable —
      prefer the LAN IPs.

## Display Wi-Fi / MQTT flakiness

- [ ] Investigate intermittent display Wi-Fi disconnects and MQTT failures
      (the display is STA-only, no AP fallback; it reconnects immediately on
      `WIFI_EVENT_STA_DISCONNECTED`). Log free internal/heap and backoff
      behaviour before changing reconnect logic.

## `free_internal` collapse

- [ ] Profile free internal heap at boot and during MQTT worker start.
      The LVGL adapter task is moved to PSRAM to free internal heap for the
      upstream MQTT worker (6,144-byte internal-DRAM stack); verify this is
      sufficient and do not raise `CONFIG_LV_MEM_SIZE` (64 KiB) without
      profiling worst-case screens (4-card home grid + OTA popup).

## LCD mockup view 3

- [ ] The mockup header is `v1.2.8` but its home rendering is generic
      (`metrics3` + note) and does not yet render the compact view-3
      extra/flow/health rows. Update the mockup if a new UI change lands.

## General

- [ ] Verify after every OTA/flash with `GET /version` (inverter: also
      `GET /jk_bms` / `GET /status.json`). Keep `CHANGELOG.md` and `docs/*.md`
      current in the same change; do not edit `AGENTS.md`.
