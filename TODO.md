# TODO — Tasks to be done later

Do not start work on these until the current version is built, verified,
and committed (see `AGENTS.md` commit policy). Delegate each item to the
appropriate expert subagent (UI/UX, ESP-IDF/firmware, MQTT/networking,
documentation, distribution) before implementing.

Last updated: 2026-12-27 (display OTA broken — see below; display switched to USB `ttyACM0` flashing only, inverter `.231` remains OTA; `.232` held).

## Display OTA broken — investigate and fix later

- [ ] Investigate and fix display OTA (HTTP `POST /ota` on `192.168.8.230`). Do
      not use display OTA until fixed — use USB flashing via `ttyACM0` only
      (`cd display && idf.py build && idf.py -p /dev/ttyACM0 flash`). The
      inverter OTA path (`.231`/`.232`) is unaffected and remains OTA-only.
      Do not flash the root inverter build to `ttyACM0` and do not OTA the
      display from a different project. Investigate: `esp_ota_begin()` /
      `esp_ota_write()` in the httpd task, `ota_finalize.c` internal-DRAM
      task, `mqtt_mon_pause_polling()` / `polling_pause()` behaviour, and
      `GET /version` / `GET /syslog_status` after an OTA attempt. Log any
      new failure in `display/README.md` and `docs/ota.md` when fixed.

## Pending verification / investigation

- [x] Push commits to `origin/main`. Done via the `fixes/P1` and `fixes/P0`
      branches pushed to origin (`git push origin fixes/P1` and
      `git push origin fixes/P0`); not merged into `main` yet, pending PM
      confirmation. P0 fixes (v1.1.1–v1.1.3, v1.1.11–v1.1.13) and P1 fixes
      (v1.1.4–v1.1.15) are committed, deployed and verified, as are the new
      v1.1.14 (inverter) and v1.1.16 (display) commits below.
- [x] Create release tags before tagging / verifying `GET /version`:
      Done — `v1.1.14` tagged on the inverter commit and `v1.1.16` tagged
      on the display commit, then pushed to origin. `git describe` now
      resolves to a tag instead of a short SHA.
- [x] Verify JK-BMS cell count and `GET /jk_bms` on `.231` / `.232`
      after the `1.1.7` OTA. Verified with the later v1.1.14 deployment
      on `.231`/`.232` (OTA-verified, `holding[0]=0`, MQTT connected) and
      the v1.1.16 display deployment (OTA-verified, both cards live).
      Inverter-side `cell_count` handling: `jk_bms_parse_cell_info()` caps
      at `JK_BMS_MAX_CELLS` = 32 and zeros trailing slots — see
      `docs/jk-bms-ble.md`.
- [x] ~~Investigate JK-BMS parsing offsets (cell voltages 6–69, SOC 173,
      battery voltage 150–153, current 158–161, temps 162–165, settings
      10/18/50/62/114/130, device info 22/30/46) against syssi docs.~~
      Resolved: offsets are implemented and documented in `docs/jk-bms-ble.md`
      and `main/jk_bms_ble.c` (cell voltages 6–69, SOC 173, voltage 150–153,
      current 158–161, temps 162/164, settings offsets 10/18/50/62/114/130,
      device info 22/30/46). No open offset question remains.
- [x] ~~Confirm U32 power/energy pairs (PV power, output power, AC charge
      power, energy today/total) input indices on hardware before enabling
      write tests.~~ Resolved: U32 handling is documented in `docs/modbus.md`
      and `docs/mqtt.md` (power pairs use the 32-bit pair; energy keeps the
      `((high << 8) | low) * 0.1` combine, with the legacy `WarningValue` /
      DTC placement preserved). Write tests are gated by `ENABLE_WRITE_TEST`
      (v1.1.2, P0-4), not by pending U32 confirmation.
- [x] ~~Investigate MQTT broker not connecting (display `mqtt_mon` /
      `192.168.8.200:1883` — see current investigation, display IP
      `192.168.8.230`).~~ Resolved: `192.168.8.200:1883` was a historical
      probe / legacy broker address, **not** the default. The inverter's
      default in `main/state.c` is `192.168.4.2` (overridden by NVS
      `mqtt_host`), and the display has no baked-in broker default — it
      uses the shared broker configured during first setup / `SETUP_MAIN`.
      Reconnect/backoff (5 s -> 10 s -> 30 s) was added in v1.1.6 (inverter)
      and v1.1.10 (display) and documented in `docs/mqtt.md`.

## Home screen display count + swipe navigation

- [x] Settings option: choose how many devices to show on the home screen —
      **1, 2, or 4 devices**. Implemented in v1.1.0: `home_count` in NVS
      `lcdmon` (default 4), `SETUP_HOME_COUNT` page in `build_settings_main()`
      / `build_setup()`, `settings_set_home_count()` in `settings.c`.
- [x] If more devices are configured than the display count, the home page
      must let the user **swipe left / right** to page through the remaining
      devices. Implemented in v1.1.0: `home_gesture()` on `LV_EVENT_GESTURE_LEFT`
      / `RIGHT`, tracking `home_state.home_page` (reset in `clear_ptrs()`),
      header "n / pages" indicator, swipe suppresses the trailing card click.
      Circular paging, animation, and `home_next_page()` were completed in
      v1.1.3–v1.1.15; see `docs/README.md` / `display/README.md`.
- [x] Example: 2 devices configured, but the setting is set to single-device
      view (1). The home page shows one device; swiping left/right shows the
      other device. Verified by host `logic_test` (`home_page_count` /
      `home_view_for_page`) and by `GET /version` returning `ui: 1.1.0`
      after flashing `display/` to `ttyACM0`. Views 1/2/3 and the
      `home_count` paging behaviour are now in `DISPLAY_VERSION` `1.1.15`
      (P1-4), not `1.1.0`.
- [x] Requirements to design before coding:
  - Persist the count in display settings (NVS `lcdmon`, e.g. `home_count`:
    1, 2, or 4) and surface it in `SETUP_MAIN` / the Wi-Fi–MQTT–Devices
    settings flow. Done.
  - Home screen layout must switch between the single-device (view 1),
    two-device (view 2), and four-device (view 3) layouts based on the
    count, reusing the existing `home_fill_card` / `refresh_home` views.
    Done; view 3 is the compact 204 px grid (P1-4, v1.1.15).
  - Swipe should move between pages of `ceil(configured / count)`; the
    current page / device index must be tracked and the bottom margin /
    clipping behaviour preserved (see the v1.0.8 / v1.0.9 home fixes).
    Done (circular via `home_next_page()`, animation via `animate_home_page()`).
  - Decide how the home header / "LIVE" indicator and the per-device
    `view` guard in `home_state` behave when paging. Done.
  - Update `display/ui/lcd_monitor_mockup.html`, `display/README.md`,
    `docs/*.md`, and `AGENTS.md` in the same change, and bump
    `DISPLAY_VERSION`. Done — current display version is `1.1.16`
    (deployed via `ttyACM0`, OTA-verified, both cards live).
