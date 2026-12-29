# ESPGrowatt — ESP32-S3 Modbus Test for Growatt SPF5000ES

ESP-IDF firmware that monitors a Growatt SPF3500/5000 ES over Modbus RTU
via the HW-027 (MAX3232) RS-232 <-> TTL module, and publishes the live
readings on the LAN, MQTT, and the JK-BMS over BLE. Current source
version: `1.3.3-rc5` (`ESPGROWATT_VERSION` in `main/config.h`).
RC for web UI English/Greek language selection stored in cookie
`espgrowatt_lang`, Greek UI that keeps the English word inverter,
a header language select with no visible Language label, dashboard
layout that puts the power-flow graph first with the connection
banner under that card, and dashboard metric cards in two columns
on mobile. Source `1.3.3-rc5` is built locally and remains
undeployed. Live `.231` `GET /version` (2026-12-29 ~14:54):
`version` `v1.1.14-19-gbc2a293-dirty`, `ui` `1.3.3-rc4`,
`partition` `ota_1`, `offset` 3211264, `size` 3145728,
`boot_count` 2546, `rollback_count` 3, `ota_state` 2,
`health_ok` true, `health_reason`
`first successful poll + MQTT connected`,
`last_panic_count` 0. After the rc4 OTA the first rc4 boot
was 2544; during a 120 s hold `boot_count` rose to 2545.
As of 14:50 it was still 2545 and healthy. A later recheck
found `boot_count` 2546 at 14:53; a 70 s hold kept 2546,
with Modbus online and `poll_failures` 0. The extra reboot
2545 → 2546 is unexplained here. The `.231`
dashboard HTML is rc4: it still contains `lang-label` and a
visible Language label. rc5 Greek inverter wording and the
unlabeled selector remain in source only.
HTTP `last_panic_count` stays 0 because IWDT does not persist the
NVS panic record. Current source still requires `|slope| >= 0.1` %/h
and rejects non-finite / `> 1000` h values. Historical IWDT
reboots remain a known open issue; the stuck path is not proven.
`.232` currently runs `1.3.2`: `GET /version` `ui` `1.3.2`,
`partition` `ota_1`, `boot_count` 30, `health_ok` true,
`version` `v1.1.14-17-g2eddae7-dirty`. Display source is
`1.3.3-rc5`. Live display `.230` currently reports `ui`
`1.3.2`, `ota_0`, `boot_count` 707, `health_ok` true,
`version` `v1.1.14-17-g2eddae7`. The display was not
updated in this deploy. LCD layout was not visually confirmed.

## What it does

- Joins the configured home Wi-Fi as a station. If that join fails after
  retries (8 attempts, 2 s apart), starts the recovery SoftAP
  `ESPGrowatt-Test` / `test1234` at **192.168.4.1** (channel 1). After AP
  fallback the device reboots after 5 minutes to try the configured Wi-Fi
  again; intentional AP mode with no STA config does not reboot.
- Polls input registers 0-97 and holding registers 0-112 in 45-word
  chunks. Polling can be started/stopped via HTTP `POST /poll_start` /
  `POST /poll_stop` (or buttons on the dashboard); stopping halts
  UART/Modbus activity, e.g. during OTA.
- Shows raw request/response hex, decoded values, and a log in the browser.
  The web UI is English or Greek. The header language select has no
  visible Language label and stores cookie `espgrowatt_lang` so the
  choice persists across page loads. Greek UI strings keep the
  English word inverter.
  The dashboard shows the Inverter power flow graph first after the
  header; the connection banner sits under that card; the three
  summary cards sit at the bottom of the flow card.
- State-changing HTTP, MQTT, and TCP commands require the device PIN.
  The first PIN is set with `POST /pin`. Later mutations send
  `X-ESPGrowatt-Pin`. Until a PIN is set, other mutations return 401.
  Set or change the PIN on the Settings page. The UI keeps it in
  `sessionStorage` for later mutations. The Controls page writes
  holding registers while polling is enabled.
- Sends RFC 5424 UDP syslog to `10.0.0.2:5514` by default (level INFO,
  tag `ESPGrowatt`). Configure via `POST /syslog_config` / `GET /syslog_status`.
  1.3.2-rc5: the syslog worker replays a boot diagnostic report over
  syslog on the first loop where it is allowed to send
  (`mqtt_client_wifi_ready()` true and not paused; AP mode counts as
  ready), before draining later queued messages. The report includes
  human-readable reset reason, `boot_count`, stored/RAM panic records if
  valid, previous-boot RTC breadcrumb, and current heap.
  `boot_diag_init()` still runs before syslog and logs those facts to
  serial only. The report is not queued during the Wi-Fi wait, so later
  boot logs cannot drop it from the 32-entry queue. Other early
  `syslog_client_*` calls (watchdog init, CRC, Wi-Fi join) still happen
  before syslog start and can increment `dropped_not_started`. After
  the `.231` OTA of `1.3.2-rc5`, `GET /syslog_status` showed syslog
  sending after boot (`sent` growing, 297 at recheck) with boot-time
  drops still present (`dropped_not_started` 11, `queue_drops` 8).
  Collector content was not readable, so the boot_diag syslog lines
  were not observed on the collector. RC — deployed to `.231` for
  verification; not committed; not sent to `.232`.
-   1.3.2-rc1: trend-only SOC estimate computed on the inverter from a RAM
  ring buffer of 256 `0x02` samples (≥30 s apart, least-squares SOC vs.
  time). RAM-only (no NVS); estimate resets on reboot.
  1.3.2-rc3: the sample ring is allocated in PSRAM (internal-heap
  fallback); JK frame parse updates live state under the app-state lock
  instead of copying a full BMS struct onto the `jk_bms_ble` task stack;
  `GET /jk_bms` formats `last_update_ms` with `%llu`.
  1.3.2-rc6: hour fields are filled as soon as a slope exists
  (≥2 samples, non-zero span, fresh < 15 s), even
  before the strict 10-sample / 300 s gate. `GET /jk_bms`
  exposes those provisional `time_to_full_h` / `time_to_empty_h`
  values while fresh, plus `trend_slope_pct_per_h` and
  `trend_sample_count`. `estimate_valid` remains the strict flag
  (≥10 samples, ≥300 s span, |slope| ≥ 0.1 %/h, fresh < 15 s).
  1.3.2-rc9: MQTT retained topics `sensor/jk-bms_time_to_full/state` /
  `sensor/jk-bms_time_to_empty/state` publish those same hour fields
  as `%.2f` whenever JK is fresh, including provisional hours and
  `-1` for a direction with no estimate. When fresh with no
  provisional result, both topics publish `-1` / `-1` so retained
  values cannot leave a stale ETA. `trend_valid` is not the MQTT
  publish gate. 1.3.2-rc10: provisional hours also require
  `|slope| >= 0.1` %/h; non-finite or `> 1000` h results are
  rejected so a near-zero slope cannot publish absurd hours.
  The web dashboard and `/jk-bms` page show only
  the relevant direction (full while charging, empty while
  discharging) and do not require `estimate_valid`. Current source
  is `1.3.3-rc5`. Live `.231` currently runs `1.3.3-rc4`.
  Live `.232` currently runs `1.3.2`. Last recorded
  `GET /jk_bms` snapshots from the 1.3.2 verification remain
  historical: `.231` online, SOC 37, current 28.4,
  `time_to_full_h` 6.68, `time_to_empty_h` -1,
  `estimate_valid` true; `.232` online, SOC 40, current
  33.31, `time_to_full_h` 3.0, `time_to_empty_h` -1,
  `estimate_valid` false. After the
  `.231` OTA of `1.3.2-rc5`, `GET /jk_bms`
  reported connected/online, 16 cells, SOC 30 then 29–30, ~53.4 V,
  `errors` 0, `settings_valid` true, `trend_sample_count` 6, and
  `estimate_valid` false because the RAM trend buffer needs more
  samples so soon after reboot. That live observation is historical
  relative to the rc6 source change.

## Wiring (HW-027)

| HW-027 | ESP32-S3 |
|---|---|
| TTL VCC | 3.3V |
| TTL GND | GND |
| TTL TXD | RX GPIO 18 (UART1) |
| TTL RXD | TX GPIO 17 (UART1) |
| RS232 VCC | 3.3V (shared) |
| RS232 GND | GND |
| RS232 TXD | Inverter RX (USB-A pin 3) |
| RS232 RXD | Inverter TX (USB-A pin 2) |

Use a separate 5V supply for the ESP32-S3 and the HW-027. The
inverter's USB-A port is RS-232 only — do not power the ESP from it.

Baud: 9600, 8N1, slave ID 1, CRC-16 Modbus. Minimum 900 ms between
commands. `MODBUS_SWAP_TX_RX=1` is software compensation for the HW-027
wiring — do not swap the RS-232 wires and software at the same time.

## Build

```bash
source /home/gtrig/esp/esp-idf/export.sh
cd /home/gtrig/Projects/Personal/Arduino/ESPGrowatt
idf.py build
```

The Waveshare 800×480 MQTT monitor is a separate project in `display/`.
Build and flash it from that folder. See [display/README.md](display/README.md).

**Panic-flow audit (1.3.0-rc9):** the `1.3.0-rc6` panic loop (28
`IllegalInstruction` panics in ~90 s on `.231`, 0 IWDT) was caused by a
lock-held `ESP_LOG` in `mqtt_client_service()`; rc8 unlocks before every
log/syslog in `mqtt_client_service()`, `mqtt_client_init()` and
`mqtt_client_start()` and removes nested `mqtt_state_lock()` calls.
rc9 fixes the remaining rc8 reboot loop: the `health_check_task()` in
`boot_diag.c` returned after marking (FreeRTOS abort, `IllegalInstruction`
pc `0x40383e8c` every ~61 s on a USB-only device with no inverter) — rc9
deletes the task with `vTaskDelete(NULL)` after marking exactly once,
treats graceful no-inverter poll timeouts (`poll_failures > 0`, MQTT
connected, no panic since boot) as health, and leaves the device running
when rollback fails instead of rebooting/aborting.
See [docs/mqtt.md](docs/mqtt.md) and [docs/configuration.md](docs/configuration.md).

## Flash / update

The production inverters `.231` and `.232` are updated via OTA only
(`POST /ota` with the device PIN — see [docs/ota.md](docs/ota.md)).
Do not flash the root build to `/dev/ttyACM0` — that port belongs to the
separate Waveshare display project in `display/`.

If home Wi-Fi is configured, open the device on that network. If the
recovery AP is up, join `ESPGrowatt-Test` and browse to
http://192.168.4.1

## Verify

- `Online: YES` and `Polls` increasing = Modbus working
- `Online: NO` + `Response timeout` = wiring, TX/RX swap, or power issue
- Raw `RX:` frames should start with `01 04` / `01 03` and end with a
  valid CRC
- CRC self-test at boot prints `CRC self-test OK: 0x0a84`

## Debug over TCP (no serial cable, no browser)

Connect to the debug server on the device's current IP, port **1234**.
On the recovery AP that address is **192.168.4.1:1234**.
This bypasses the HTTP server entirely.

```bash
nc -v 192.168.4.1 1234
```

Commands (one per line):

- `PING` — `PONG`
- `STATUS` — online / polls / failures / last_poll / free_heap / last_error
- `REGISTERS` — dump input 0-44 and holding 0-112
- `LOG` — dump the log ring (newest first)
- `HEAP` — free heap size
- `UPTIME` — uptime in ms
- `POLLING` — report polling enabled state
- `PIN <pin>` — unlock `START`, `STOP`, `POLL`, `RAW`, and `RESET`
- `POLL` — request one poll cycle (PIN required)
- `START` — enable Modbus polling (PIN required)
- `STOP` — disable Modbus polling, UART idle (PIN required)
- `RAW` — capture RX bytes (PIN required)
- `RESET` — restart the ESP32 (PIN required)
- `HELP` — list all commands

Live log lines (`Input poll ...`, `Holding poll ...`, `TX: ...`, `RX: ...`)
are also streamed to any connected TCP client as they happen.
1.3.2-rc8: each accepted client sets `SO_RCVTIMEO` to 60 s and an
idle or stuck debug client is closed. The command set is unchanged.
Live `.231` currently runs `1.3.3-rc4`. This documentation
pass did not re-read TCP debug.
