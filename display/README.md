# ESPGrowatt LCD monitor

Standalone Waveshare ESP32-S3-Touch-LCD-7 firmware. The panel is 800×480
with a GT911 touch controller. This project lives beside the inverter
firmware and does not change `main/`.

The approved layout is in [`ui/lcd_monitor_mockup.html`](ui/lcd_monitor_mockup.html).

## Version

The home header shows the display firmware version as `ESPGrowatt v1.0.8`
(`DISPLAY_VERSION` in `main/ui_common.h`). The boot log prints
`LCD monitor v1.0.8 ready`. Bump `DISPLAY_VERSION` on every display firmware
change, mirroring the inverter's `ESPGROWATT_VERSION`.

## What it does

* Boots the RGB panel, then Wi-Fi station mode
* On first boot (`first_boot` = no saved Wi-Fi SSID or no saved MQTT host),
  walks through Wi-Fi (scan), one shared MQTT broker, and up to four saved
  devices. After setup, the Settings gear opens the `SETUP_MAIN` landing
  page showing the current Wi-Fi, broker, and device count; each can be
  edited directly without re-running the first-setup wizard and without a
  Wi-Fi scan. Broker edits commit only on “Save broker” and Wi-Fi edits
  commit only on “Join network”; in first-boot mode those actions advance
  to the next wizard step (MQTT / devices), and in post-setup mode they
  return to `SETUP_MAIN`. Back from `SETUP_MAIN` returns to Home.
* Each device has a name, Growatt prefix, optional JK-BMS prefix, command
  PIN, and an enabled flag. Enabled Growatt prefixes must be unique, and
  enabled JK prefixes must be unique. An empty JK prefix means no BMS.
* Subscribes to `<growatt>/#` and `<jk>/#` for every enabled device
* Shows an all-devices overview, then a device dashboard with Overview,
  Inverter, Battery, and Controls. The overview uses a full-page layout
  for one device, two tall columns for two devices, and a filled grid for
  three or four devices.
* Overview uses the same solar / grid / inverter / load / battery power-flow
  map as the web dashboard. The battery node, home battery power, and the
  Battery tab use green for charging and red for discharging.
* Home views are selected by the number of enabled devices: one uses view 1
  (full-page single card), two use view 2 (two tall columns), and three or
  four use view 3 (filled grid). View 1 shows SOLAR TODAY / LOAD TODAY /
  BATTERY, the AVG CELL / CELL DIFF / MIN-MAX health strip, and a GRID /
  INVERTER / ENERGY TOTAL detail row, plus `info` (inverter temperature)
  and `more` (output/charge/BMS age) as single-line CLIP rows. The green
  flow-story and bottom status lines were removed from view 1 in v1.0.7.
  In v1.0.8 the detail row reserves an explicit 80 px height (min 72) for
  its caption/value/sub-label content and `info`/`more` are fixed at 20 px,
  so the GRID/INVERTER/ENERGY TOTAL sub-labels and the info/more rows no
  longer clip at the card bottom; the extra and health rows flex-grow to
  absorb the remaining free space and the card's 12 px bottom padding is
  the internal bottom margin. Views 2 and 3 keep their flow/note rows.
* Growatt metrics older than 60 seconds (`METRICS_STALE_MS`) are stale and
  JK-BMS data older than 60 seconds (`JK_FRESH_MS`) is stale on the display.
  The inverter's own JK-BMS `online` flag still uses 15 s.
* Controls send PIN-protected MQTT commands to the selected device:
  polling start/stop, poll now, output on/off, and reboot. Output and
  reboot ask for a stronger confirm. The Inverter tab sets output source
  priority. The Battery tab switches JK-BMS charge, discharge, and
  emergency mode.
* Wi-Fi, broker, devices, and PINs are stored in NVS namespace `lcdmon`

## Build

```bash
source /home/gtrig/esp/esp-idf/export.sh
cd /home/gtrig/Projects/Personal/Arduino/ESPGrowatt/display
idf.py build
```

## Flash

```bash
idf.py -p /dev/ttyACM0 flash
```

Use the serial port that enumerates for the Waveshare board. After the
first flash, complete setup on the touchscreen. The broker address and
port are whatever the inverters already publish to. Each device PIN is
the PIN configured on that inverter.

## Settings stored on the panel

| Key | Meaning |
|---|---|
| `wifi_ssid`, `wifi_pass` | Station credentials |
| `mqtt_host`, `mqtt_port`, `mqtt_user`, `mqtt_pass`, `mqtt_tls` | Shared broker |
| `dN_name`, `dN_g`, `dN_jk`, `dN_pin`, `dN_en` | Device slot `N` from 0 to 3 |

Defaults before the first save: MQTT port 1883, TLS off, and one enabled
device named `Inverter 1` with prefixes `growatt` and `jk-bms`. The
inverter recovery-AP broker is not baked in.
