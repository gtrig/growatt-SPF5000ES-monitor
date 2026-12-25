# LCD monitor UI mockup

Approved 800×480 layout for the Waveshare ESP32-S3-Touch-LCD-7 wall panel.
The live firmware is the ESP-IDF project in `display/`.

## Open it

Open [`lcd_monitor_mockup.html`](lcd_monitor_mockup.html) in a browser.
The dark rectangle is the real **800×480** panel. The buttons above it jump
to review scenes. Inside the panel, tap cards, tabs, and settings the way
you would on the touchscreen.

## Screens

* All-devices overview: four cards, live / fault / stale / offline
* Device detail: Overview with the same solar / grid / inverter / load / battery power-flow map as the web dashboard, plus Inverter, Battery, and Controls
* First boot and Settings: Wi-Fi scan, shared MQTT broker, device list
* Per-device name, Growatt prefix, JK-BMS prefix, and command PIN
* On-screen keyboard for passwords, prefixes, names, and PINs
* Command confirms, with a stronger confirm for output off and reboot
* Empty state when no device is enabled

Each saved device uses its own MQTT prefixes on one shared broker.
Commands always name the selected device.
