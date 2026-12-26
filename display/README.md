# ESPGrowatt LCD monitor

Standalone Waveshare ESP32-S3-Touch-LCD-7 firmware. The panel is 800×480
with a GT911 touch controller. This project lives beside the inverter
firmware and does not change `main/`.

The approved layout is in [`ui/lcd_monitor_mockup.html`](ui/lcd_monitor_mockup.html).

## Version

The home header shows the display firmware version as `ESPGrowatt v1.0.1`
(`DISPLAY_VERSION` in `main/ui_common.h`). The boot log prints
`LCD monitor v1.0.1 ready`. Bump `DISPLAY_VERSION` on every display firmware
change, mirroring the inverter's `ESPGROWATT_VERSION`.

## What it does

* Boots the RGB panel, then Wi-Fi station mode
* On first boot, walks through Wi-Fi, one shared MQTT broker, and up to
  four saved devices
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
* Growatt metrics older than 20 seconds are stale. JK-BMS data older than
  15 seconds is stale.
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
