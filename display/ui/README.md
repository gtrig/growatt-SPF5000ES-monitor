# LCD monitor UI mockup

Approved 800×480 layout for the Waveshare ESP32-S3-Touch-LCD-7 wall panel.
The live firmware is the ESP-IDF project in `display/`. The mockup header
shows `v1.3.7` (1.3.7: header version bump only; inverter wifi_monitor stack/shutdown fix and boot_diag panic message preservation; display LCD unchanged. 1.3.6: header version bump only; inverter two-level syslog, uniform Settings cards and Inverter/BMS dashboard cards; display LCD unchanged. 1.3.5: header version bump only; inverter web
UI unified Settings page, power flow label layout and battery ETA line; display LCD unchanged. 1.3.4: Inverter tab output and charger
source-priority dropdowns replace the four priority buttons. 1.3.3: header version bump only; final promotion of
verified 1.3.3-rc6; display LCD unchanged. 1.3.3-rc6: header version
bump only; inverter web UI dashboard BMS ETA shows only Full or Empty
depending on charge direction; display LCD unchanged. 1.3.3-rc5: header version bump only; inverter web UI
Greek keeps the English word inverter and drops the visible Language
label; display LCD unchanged. 1.3.3-rc4: header version bump only;
inverter web UI dashboard connection banner moved under the
power-flow card; display LCD unchanged.
1.3.3-rc3: header version bump only; inverter web UI
dashboard metric cards two columns on mobile; display LCD unchanged.
1.3.3-rc2: header version bump only; inverter web UI
dashboard power-flow graph first; display LCD unchanged.
1.3.3-rc1: header version bump only; inverter web UI
adds English/Greek and cookie `espgrowatt_lang`; display LCD unchanged.
1.3.2: header version bump only — final promotion of
verified 1.3.2-rc10; 1.3.2-rc10: header version bump only; display ETA
rejects absurd MQTT hours; inverter provisional ETA requires
|slope| >= 0.1 %/h; 1.3.2-rc9: header version bump only; inverter MQTT
now publishes provisional ETA hours; display rendering unchanged; 1.3.2-rc8: header version bump only; 1.3.2-rc7: view-1 home card shows load % under
CONSUMPTION and replaces LOAD% with ETA FULL / ETA EMPTY / ETA; display
`1.3.2-rc7` was OTA'd to `.230` with HTTP verification only — LCD
view-1 was not visually confirmed; source inverter `1.3.2`
publishes MQTT ETA topics whenever JK is fresh, including provisional
hours; at 1.3.2 deploy live `.231` ran `1.3.2` and live
display `.230` reported `1.3.2`; 1.3.2-rc6: header version
bump only; 1.3.2-rc5: header version bump only; 1.3.2-rc4: header version bump only;
1.3.2-rc3: header version bump only;
1.3.2-rc2: header version bump only;
1.3.2-rc1: home battery `soc_sub` shows the trend-only
ETA — "ETA full 2h 15m" / "ETA empty 3h 40m" / "—" — retained when stale,
mirroring `ui_home.c`; 1.3.1 final promotion of the verified 1.3.1-rc10 was header-only — no mockup layout change; 1.3.1-rc10 internal-heap fragmentation fix was firmware-side only — no mockup layout change; 1.3.1-rc9 free_internal / `wifi:m f null` / MQTT disconnect fix was firmware-side only — no mockup layout change; 1.3.1-rc4 Wi-Fi reconnect deadlock / SSID+password save fix was firmware-side only — no mockup layout change; 1.3.1-rc3 httpd_start LWIP_MAX_SOCKETS / register-retry fix was firmware-side only — no mockup layout change; 1.3.1-rc2 httpd handler hang fix was firmware-side only — no mockup layout change; 1.3.1-rc1 display fix was firmware-side only — no mockup layout change; 1.3.0-rc9 health-check task fix was firmware-side only —
no mockup change) and, on the home screen, one 16×16 circular dot per enabled
device (config order) in the header — filled green for `LIVE`, amber for
`STALE`, red for `FAULT` / `OFFLINE`, with a 2 px border on dots whose
device is on the current page. Tapping a dot jumps to that device's page
(and does not open the card). There is no `"n / pages"` indicator. The
home header's Wi-Fi / MQTT status indicators are icon-only (no text
pills): Wi-Fi uses the `LV_SYMBOL_WIFI` arcs (0xF1EB) and MQTT uses the
`LV_SYMBOL_LOOP` circular/loop symbol (0xF079, replacing the v1.2.15
envelope), green (`ok`) when connected and
red (`bad`) when down.

## Open it

Open [`lcd_monitor_mockup.html`](lcd_monitor_mockup.html) in a browser.
The dark rectangle is the real **800×480** panel. The buttons above it jump
to review scenes. Inside the panel, tap cards, tabs, and settings the way
you would on the touchscreen.

## Screens

- All-devices overview: view 1 (single full-page card), view 2 (two tall
  columns), or view 3 (filled grid for three or four devices), with
  live / fault / stale / offline states. The home header shows one 16×16
  circular dot per enabled device (state colours, 2 px border when on the
  current page); tapping a dot jumps to that device's page. Views 1 and 2 show SOLAR /
  CONSUMPTION (with load % underneath) / GRID (W), SOLAR TODAY /
  CONSUMPTION TODAY / GRID TODAY (kWh), and BATTERY (SOC icon + power) /
  SELF-SUFFICIENCY / ETA FULL, ETA EMPTY, or ETA when idle (time
  value, or `-`);
  then inverter temperature and output / charge / BMS age. They have no
  flow-story, battery-health, or bottom status lines. View 2 uses smaller
  fonts and two-line TODAY captions. View 3 has compact 36 px
  extra/flow/health rows with Montserrat 14 values, a 24 px title and
  48 px metrics, and no info/more lines. View 1 current row is 120 px (to fit the load-%
  sub), battery row 108 px, values Montserrat 28, captions Montserrat 14,
  load-% sub Montserrat 16, using only already-enabled Montserrat 12/14/16/20/24/28
  sizes. Overview retains the last good SOC on stale instead of clearing
  the arc to 0; the views 1/2 ETA retains the last good estimate when
  stale, and view 3 shows no ETA;
  Battery cell tiles are 44 px and hide unused cells
  beyond `cell_count`; back on Welcome is a no-op.
- Device detail: Overview with the same solar / grid / inverter / load /
  battery power-flow map as the web dashboard, plus Inverter, Battery,
  and Controls. Inverter has Output source priority and Charger source
  priority dropdowns between the readout panels and Growatt errors.
  Picking an option opens the confirmation; the dropdown and readouts
  keep the reported value afterwards, because the mockup has no inverter
  to confirm the change.
- First boot and Settings: first boot walks the Wi-Fi scan / shared MQTT
  broker / device-list wizard; post-setup Settings open the `SETUP_MAIN`
  landing page (v1.2.13) as a 2-column grid of 110 px compact cards
  (Wi-Fi + MQTT Broker, Syslog + Home display, Devices full-width; 354 px
  total, no scroll) without a scan. Syslog has a 2-column grid of 36 px
  level buttons.
- Per-device name, Growatt prefix, JK-BMS prefix, command PIN, and optional
  IP address (IPv4 dotted-quad, empty allowed; shown in Edit-device).
  Edit-device uses a 2-column grid of 64 px fields (3 rows, 2 per row,
  336 px total) with a 44 px toggle and 52 px action row.
- On-screen keyboard for passwords, prefixes, names, PINs, and IP addresses.
- Command confirms, with a stronger confirm for output off and reboot.
- Controls: Ping and Restart in the same 2-column grid as the six command
  buttons (4th row), using the same `.btn` sizing/stretch, with an IP/status
  line below the grid. Ping uses the default `COL_CARD2` button style; Restart
  uses the dark-red `danger` style (matching Output off / Reboot inverter
  ESP, not the bright red used before). Ping shows "Ping: N ms" (mockup:
  "Ping: 12 ms"); Restart shows a red confirmation dialog ("Sends PIN then
  RESET to IP:1234").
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

Note: when a home page has one or two cards, the mockup renders the
view-1 / view-2 cards. The SOC battery icon is shown as a plain
percentage. View 3 still uses the generic `metrics3` + note card and does
not yet render the compact extra/flow/health rows, but the comment in
`homeScreen()` documents the view-3 behaviour. Set Home display to 1 or 2
devices per page to review those cards.
