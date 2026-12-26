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
  LOAD TODAY / BATTERY, the AVG CELL / CELL DIFF / MIN-MAX health strip,
  and a GRID / INVERTER / ENERGY TOTAL detail row; the flow-story and
  bottom status lines are omitted in view 1 (views 2/3 keep them)
* Device detail: Overview with the same solar / grid / inverter / load / battery power-flow map as the web dashboard, plus Inverter, Battery, and Controls
* First boot and Settings: first boot walks the Wi-Fi scan / shared MQTT
  broker / device-list wizard; post-setup Settings open the `SETUP_MAIN`
  landing page (current Wi-Fi, broker, device count) without a scan
* Per-device name, Growatt prefix, JK-BMS prefix, and command PIN
* On-screen keyboard for passwords, prefixes, names, and PINs
* Command confirms, with a stronger confirm for output off and reboot
* Empty state when no device is enabled

Each saved device uses its own MQTT prefixes on one shared broker.
Commands always name the selected device.
