# LCD monitor UI mockup

Approved 800×480 layout for the Waveshare ESP32-S3-Touch-LCD-7 wall panel.
The live firmware is the ESP-IDF project in `display/`.

## Open it

Open [`lcd_monitor_mockup.html`](lcd_monitor_mockup.html) in a browser.
The dark rectangle is the real **800×480** panel. The buttons above it jump
to review scenes. Inside the panel, tap cards, tabs, and settings the way
you would on the touchscreen.

## Screens

* All-devices overview: view 1 (single full-page card), view 2 (two tall
  columns), or view 3 (filled grid for three or four devices), with
  live / fault / stale / offline states. View 1 shows SOLAR TODAY /
  LOAD TODAY / BATTERY and the AVG CELL / CELL DIFF / MIN-MAX health
  strip; view 1 has no flow-story, bottom status lines, or
  GRID / INVERTER / ENERGY TOTAL detail row (view 2 keeps its flow/note
  rows). View 3 (P1-4, v1.1.15) reuses view 2's extra/flow/health rows in
  compact 36 px form with Montserrat 14 values, a 24 px title and 48 px
  metrics, and drops the info/more/note tail. Metrics are 108 px,
  extra/health values Montserrat 28, MIN/MAX Montserrat 20, captions
  Montserrat 14, metrics subs Montserrat 16, using only already-enabled
  Montserrat 12/14/16/20/24/28 sizes. Overview retains the last good SOC
  on stale (like home) instead of clearing the arc to 0; Battery cell
  tiles are 44 px and hide unused cells beyond `cell_count`; back on
  Welcome is a no-op.
* Device detail: Overview with the same solar / grid / inverter / load / battery power-flow map as the web dashboard, plus Inverter, Battery, and Controls
* First boot and Settings: first boot walks the Wi-Fi scan / shared MQTT
  broker / device-list wizard; post-setup Settings open the `SETUP_MAIN`
  landing page (current Wi-Fi, broker, device count) without a scan
* Per-device name, Growatt prefix, JK-BMS prefix, and command PIN
* On-screen keyboard for passwords, prefixes, names, and PINs
* Command confirms, with a stronger confirm for output off and reboot
* OTA popup: a centred, non-dismissible overlay shown while an OTA upload
  is in progress, with the vertically centred lines "The device is
  updating.", red "DO NOT TURN OFF" (own line), and "The device will
  reboot automatically"; a progress bar under the text shows the upload
  percentage (with "Verifying firmware..." during finalize); it blocks
  touch/navigation and is cleared on an OTA abort/failure or on reboot
  (see `docs/ota.md`).
* The mockup is unchanged in v1.1.13: the release is firmware-only
  (v1.1.12 bounds-checks on `g_ui.selected`/`g_ui.edit_slot`,
  truncated-length handling in `model_enqueue_topic()` and
  `xSemaphoreCreateMutex()` checks in `model_init()`; v1.1.13 adds a
  15 s task watchdog fed by a dedicated high-priority heartbeat task),
  with no UI change. The mockup header is now v1.2.8 and its home
  rendering is generic (metrics3 + note); it does not yet render the
  compact view-3 extra/flow/health rows, but it documents the v1.1.15
  behaviour in the comment below the home screen. v1.2.8 (both devices)
  bumps the version together and fixes the syslog stack-overflow boot loop
  (heap-allocated scratch buffers, no `record[2048]` on the main-task
  stack) with no display UI change. v1.2.7 (both devices)
  bumps the version for consistency only (the inverter adds a Syslog card
  to its Web UI Settings page; the display header/mockup version is
  bumped to match) with no display UI change. v1.2.6 (both devices)
  bumps the version for consistency only (the inverter gains an
  `ota_finalize` finalizer task and the display's OTA behaviour is
  unchanged) with no UI change. v1.2.5 (both devices)
  adds Structured Data to the syslog record (real Proc ID, monotonic
  `MSG-%06u` Msg ID, `[syslog@32473 ...]` element before the MSG) with no
  UI change. v1.2.4 (both devices)
  fixes the `syslog_scrub()` infinite loop (only redacts a key
  immediately followed by `=`, advances past the redacted value instead
  of rescanning from the message start) with no UI change. v1.2.3 (both
  devices) fixes the syslog RFC 5424 severity/priority mapping (DEBUG
  `<15>1`, INFO `<14>1`, WARN `<12>1`, ERROR `<11>1`, facility 1). v1.2.2
  (both devices)
  changes the syslog default host to `10.0.0.2` and migrates a stored
  legacy `logs.arctosweblabs.gr` host on first boot. v1.2.1 (both devices)
  forwards INFO/DEBUG to syslog (default INFO=1).
  v1.2.0 (both devices)
  fixes the syslog `s_started` race and moves `esp_ota_begin()` into the
  internal-DRAM `ota_finalize` task; the mockup header version is
  bumped to `1.2.8` to match `DISPLAY_VERSION`.
* Empty state when no device is enabled

Each saved device uses its own MQTT prefixes on one shared broker.
Commands always name the selected device.
