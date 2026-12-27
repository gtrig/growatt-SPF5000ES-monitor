# LCD monitor UI mockup

Approved 800×480 layout for the Waveshare ESP32-S3-Touch-LCD-7 wall panel.
The live firmware is the ESP-IDF project in `display/`. The mockup header
shows `v1.2.8`.

## Open it

Open [`lcd_monitor_mockup.html`](lcd_monitor_mockup.html) in a browser.
The dark rectangle is the real **800×480** panel. The buttons above it jump
to review scenes. Inside the panel, tap cards, tabs, and settings the way
you would on the touchscreen.

## Screens

- All-devices overview: view 1 (single full-page card), view 2 (two tall
  columns), or view 3 (filled grid for three or four devices), with
  live / fault / stale / offline states. View 1 shows SOLAR /
  CONSUMPTION / GRID (W), SOLAR TODAY / CONSUMPTION TODAY / GRID TODAY
  (kWh), and BATTERY (SOC icon + power) / SELF-SUFFICIENCY / LOAD%;
  view 1 has no flow-story, bottom status lines, or GRID / INVERTER /
  ENERGY TOTAL detail row (view 2 keeps its flow/note rows). View 3
  reuses view 2's extra/flow/health rows in compact 36 px form with
  Montserrat 14 values, a 24 px title and 48 px metrics, and drops the
  info/more/note tail. Metrics are 108 px, extra/health values Montserrat
  28, MIN/MAX Montserrat 20, captions Montserrat 14, metrics subs
  Montserrat 16, using only already-enabled Montserrat 12/14/16/20/24/28
  sizes. Overview retains the last good SOC on stale instead of clearing
  the arc to 0; Battery cell tiles are 44 px and hide unused cells
  beyond `cell_count`; back on Welcome is a no-op.
- Device detail: Overview with the same solar / grid / inverter / load /
  battery power-flow map as the web dashboard, plus Inverter, Battery,
  and Controls.
- First boot and Settings: first boot walks the Wi-Fi scan / shared MQTT
  broker / device-list wizard; post-setup Settings open the `SETUP_MAIN`
  landing page (current Wi-Fi, broker, device count) without a scan.
- Per-device name, Growatt prefix, JK-BMS prefix, and command PIN.
- On-screen keyboard for passwords, prefixes, names, and PINs.
- Command confirms, with a stronger confirm for output off and reboot.
- OTA popup: a centred, non-dismissible overlay shown while an OTA upload
  is in progress, with the vertically centred lines "The device is
  updating.", red "DO NOT TURN OFF" (own line), and "The device will
  reboot automatically"; a progress bar under the text shows the upload
  percentage (with "Verifying firmware..." during finalize); it blocks
  touch/navigation and is cleared on an OTA abort/failure or on reboot
  (see `docs/ota.md`).
- Empty state when no device is enabled.

Each saved device uses its own MQTT prefixes on one shared broker.
Commands always name the selected device.

Note: the mockup's home rendering is generic (`metrics3` + note) and
does not yet render the compact view-3 extra/flow/health rows, but it
documents the view-3 behaviour in the comment below the home screen.
