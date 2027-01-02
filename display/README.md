# ESPGrowatt LCD monitor

Standalone Waveshare ESP32-S3-Touch-LCD-7 firmware. The panel is 800×480
with a GT911 touch controller. This project lives beside the inverter
firmware and does not change `main/`.

The approved layout is in [`ui/lcd_monitor_mockup.html`](ui/lcd_monitor_mockup.html).

> **Summary of display behaviour.** This README is a summary; OTA
> implementation detail lives in `docs/ota.md`, MQTT topic/payload
> detail in `docs/mqtt.md`, and boot/config detail in
> `docs/architecture.md` / `docs/configuration.md`. Do not duplicate
> those paragraphs here — update the linked doc first, then keep this
> summary in sync.

## Version

The home header shows the display firmware version as `ESPGrowatt v1.3.6`
(`DISPLAY_VERSION` in `main/ui_common.h`). The boot log prints
`LCD monitor v1.3.6 ready`. Bump `DISPLAY_VERSION` on every display firmware
change, mirroring the inverter's `ESPGROWATT_VERSION`. The web balancer
summary and reliability changes are inverter-only. `1.3.6` mirrors the
inverter release version bump (inverter release candidates were
hardware-tested on `.231` and final `1.3.6` is being deployed to `.231`/`.232`). `1.3.4` replaced the Inverter tab's four priority buttons with
[two source-priority dropdowns](#what-it-does). Final `1.3.4` was OTA'd
to display `.230` (`ota_0`, `boot_count` 710, `health_ok` true; verified
via HTTP endpoints only — on-screen touch dropdowns remain a user visual
check).
See the [device snapshot](../docs/README.md#current-status) for installed versions.

Display ETA consumes the inverter MQTT ETA topics.
The inverter publishes those topics whenever JK is
fresh, and rejects absurd hours.
Display source rejects non-finite / `> 1000` h MQTT hours in
`battery_estimate_minutes()`. Historical `.231`
interrupt-watchdog reboots remain a known open issue; the
stuck path is not proven.

## 1.3.2 — final promotion of verified 1.3.2-rc10 (deployed to `.230`)

- Final promotion only (version strings; no `-rcN` suffix). Both
  projects bumped together: `DISPLAY_VERSION` in
  `display/main/ui_common.h` and `ESPGROWATT_VERSION` in
  `main/config.h` to `1.3.2`. Display behaviour is the rc10 ETA
  reject plus the earlier 1.3.2 RC display changes. Display
  `1.3.2` was OTA'd to `.230` via `POST /ota` (`/dev/ttyACM0`
  absent). Pre-OTA: `1.3.2-rc7`, `boot_count` 706. Post-OTA:
  `ui` `1.3.2`, `ota_0`, `boot_count` 707, `health_ok` true.
  A 60 s watch held boot 707. LCD layout was not visually
  confirmed. At that deploy, live inverter `.231` ran `1.3.2`.
  Committed as `c1f3e3d` after deploy.

## 1.3.2-rc10 — absurd ETA reject (RC; display not OTA'd)

- RC increment only. Both projects bumped together: `DISPLAY_VERSION` in
  `display/main/ui_common.h` and `ESPGROWATT_VERSION` in `main/config.h` to
  `1.3.2-rc10`. Display `battery_estimate_minutes()` now rejects
  non-finite MQTT hours and hours `> 1000`. Inverter provisional ETA
  requires `|slope| >= 0.1` %/h. The display was not OTA'd for rc10.
  At that RC, live `.230` was `1.3.2-rc7` and live inverter `.231`
  was `1.3.2-rc9`. Not committed. Not deployed.

## 1.3.2-rc9 — version bump only on the display (RC; display not OTA'd)

- RC increment only. Both projects bumped together: `DISPLAY_VERSION` in
  `display/main/ui_common.h` and `ESPGROWATT_VERSION` in `main/config.h` to
  `1.3.2-rc9`. Inverter MQTT now publishes provisional ETA hours; display
  rendering is unchanged. The display was not OTA'd for rc9. At that
  RC, live `.230` was `1.3.2-rc7` and live inverter `.231` was
  `1.3.2-rc8`. Not committed. Not deployed.

The syslog queue is 32 × 256 B (`SYSLOG_QUEUE_LEN 256`, `s_work_msg`
`SYSLOG_QUEUE_LEN - 160` = 96 B, `s_work_sd` 512 B) with heap-allocated
work buffers and no `record[2048]` on the main-task stack.

## 1.3.2-rc8 — version bump only on the display (RC; display not OTA'd)

- RC increment only. Both projects bumped together: `DISPLAY_VERSION` in
  `display/main/ui_common.h` and `ESPGROWATT_VERSION` in `main/config.h` to
  `1.3.2-rc8`. Inverter HTTP/TCP reliability is inverter-only. The
  display was not OTA'd for rc8. At that RC, live `.230` was
  `1.3.2-rc7` and live inverter `.231` was `1.3.2-rc8`. Not committed.

## 1.3.2-rc7 — view 1 load % under consumption, ETA block (RC; display OTA'd to `.230`; HTTP verification only)

- View 1 CONSUMPTION watts now show load percent underneath (`11%`, or
  `-` when metrics are stale), with the previous blue / green / red
  colouring. The former LOAD% block is replaced by ETA: caption
  `ETA FULL` / `ETA EMPTY` / `ETA`, value `2h 15m` or `-`.
- ETA uses existing charge/discharge helpers and `battery_eta_block()`,
  which shares the MQTT/`estimate_valid` + 60 s freshness gate with
  `battery_time_estimate_text()`. Last good ETA is retained on stale
  the same way views 2/3 `soc_sub` already does. Views 2/3 metric
  columns are unchanged.
- Version bumped to `1.3.2-rc7` in both projects. Display `1.3.2-rc7`
  was OTA'd to `.230`. Pre-OTA: `ui` `1.3.2-rc4`, `ota_0`,
  `boot_count` 705. Post-OTA: `ui` `1.3.2-rc7`, `ota_1`,
  `boot_count` 706, `health_ok` true. LCD view-1 layout was not
  visually confirmed; HTTP verification only. Last successful
  `.231` snapshot earlier was `ui` `1.3.2-rc6`, `boot_count` 2526;
  at that display OTA, `GET /version` on `.231` still reset the
  connection. Later HTTP recovery on the same rc6 boot is recorded
  in the rc8 current-state section. Not committed; not sent to
  `.232`. Final `1.3.2` only after remaining verification.

## 1.3.2-rc6 — version bump only on the display (RC, build only, not verified or deployed)

- RC increment only. Both projects bumped together: `DISPLAY_VERSION` in
  `display/main/ui_common.h` and `ESPGROWATT_VERSION` in `main/config.h` to
  `1.3.2-rc6`. The display ETA UI is unchanged and still consumes the
  inverter MQTT topics that publish only when fresh and `trend_valid`.
  Inverter web UI BMS ETA now shows provisional hours and only the
  relevant direction; that change is inverter-only. The display was not
  flashed. At the rc6 display bump, live `.231` still ran `1.3.2-rc5`;
  inverter `1.3.2-rc6` was later OTA'd to `.231`. Not committed;
  not sent to `.232`. Final `1.3.2` only after remaining verification.

## 1.3.2-rc1 — trend-only ETA (RC, build only, not verified or deployed)

- Display consumes the inverter's precomputed trend estimate via retained
  MQTT sensor topics `sensor/jk-bms_time_to_full/state` and
  `sensor/jk-bms_time_to_empty/state` (hours). `model.c` parses them into
  `device_live_t.time_to_full_h` / `time_to_empty_h`, `estimate_valid` and
  `estimate_ms`; freshness is gated with existing `JK_FRESH_MS` (60 s).
  No remaining/nominal-capacity parsing on the display.
- `logic.c` provides pure `battery_time_estimate_text()` — "ETA full 2h 15m"
  / "ETA empty 3h 40m" / "—" based on charging/discharging state and the
  estimate; unit tests in `display/tests/logic_test.c`.
- `ui_home.c` shows the ETA in the `soc_sub` row, retaining the last good
  estimate (like `last_soc`) when the estimate goes stale.
- Version bumped to `1.3.2-rc1` in both projects. Final `1.3.2` only after
  verified deployment.

## 1.3.2-rc2 — version stamping only (RC, build only, not verified or deployed)

- RC increment only. Both projects bumped together: `DISPLAY_VERSION` in
  `display/main/ui_common.h` and `ESPGROWATT_VERSION` in `main/config.h` to
  `1.3.2-rc2`. The display header and boot log already use `DISPLAY_VERSION`,
  so the display side needed no code change beyond the bump. Final `1.3.2`
  only after verified deployment.

## 1.3.2-rc3 — version bump only on the display (RC, build only, not verified or deployed)

- RC increment only. Both projects bumped together: `DISPLAY_VERSION` in
  `display/main/ui_common.h` and `ESPGROWATT_VERSION` in `main/config.h` to
  `1.3.2-rc3`. The rc1 ETA UI (`soc_sub` / `battery_time_estimate_text()`)
  is unchanged. Inverter-side stability fixes (PSRAM trend ring, parse
  under the state lock, `last_update_ms` `%llu`) do not change display
  MQTT consumption. Final `1.3.2` only after verified deployment.

## 1.3.2-rc5 — version bump only on the display (RC; display not flashed; inverter deployed to `.231` for verification)

- RC increment only. Both projects bumped together: `DISPLAY_VERSION` in
  `display/main/ui_common.h` and `ESPGROWATT_VERSION` in `main/config.h` to
  `1.3.2-rc5`. The display ETA UI is unchanged. Inverter boot/panic
  syslog replay is inverter-only. The display was not flashed.
  Inverter `1.3.2-rc5` was OTA'd to `.231` for verification; not
  committed; not sent to `.232`. Final `1.3.2` only after remaining
  verification.

## 1.3.2-rc4 — version bump only on the display (RC; display not flashed; inverter deployed to `.231` for verification)

- RC increment only. Both projects bumped together: `DISPLAY_VERSION` in
  `display/main/ui_common.h` and `ESPGROWATT_VERSION` in `main/config.h` to
  `1.3.2-rc4`. The display ETA UI is unchanged. The inverter dashboard
  gained a BMS ETA card for time to full / empty. The display was not
  flashed; the live display was not part of this deploy. Inverter
  `1.3.2-rc4` was OTA'd to `.231` for verification; not committed; not
  sent to `.232`. Final `1.3.2` only after remaining verification.

## 1.3.1-rc2 — httpd handler hang fix (display only, RC increment)

Serial diagnostic on `.230` (rc1 build `bc9941713e7a46f1547a97bd044ad208afb3acf4844782f7453d61a7c50ddfa8`,
269 lines): device already booted, 223 UI refreshes, 17 MQTT metrics receipts, ping 3/3 (2.87/12.92/31.55 ms),
but `curl http://192.168.8.230/version` — TCP accepted, 0 bytes in 12 s; `syslog_status` also timed out.
No panic/IWDT/Guru, no `STA disconnected`, no `health_check` lines. `syslog sendto 10.0.0.2:5514 failed: errno 12
(Not enough space)` repeated, with `backoff_idx=2` (30 s) each time — TX queue pressure, not a crash.

Root causes (remaining, rc1 fixes did not cover):
- `syslog_client_log_v()` took `s_work_mutex` with `portMAX_DELAY`. A low-priority
  task (syslog_task 2, net_task 5) holding the mutex while formatting starved the
  httpd task (8) indefinitely — priority inversion. Fix: bounded 100 ms timeout;
  on timeout the message is dropped (`dropped_no_work_buffers`) instead of
  blocking the caller.
- `syslog_client_get_stats_ex()` took `s_queue_mux` (portENTER_CRITICAL) in the
  handler path. Fix: lock-free snapshot — copy stats under a brief `s_stats_mux`
  and read `s_queue_count` volatile (32-bit atomic) without taking `s_queue_mux`.
  `syslog_client_get_config()` is a brief non-blocking `s_cfg_mux` copy; no NVS
  I/O, DNS, `gethostbyname`, or `esp_read_mac` on the hot path (`esp_read_mac`
  is now cached once in `syslog_proc_id()`).
- `boot_diag_get_last_panic()` had a lazy NVS fallback if the cache was not
  loaded. Fix: handler returns the boot cache only (zeroed record if never
  loaded); `boot_diag_init()` is the only NVS load. `boot_diag_get_info()` is
  volatile-only.
- ENOSPC in `syslog_task` now jumps straight to the 30 s backoff and drops the
  entry, instead of escalating 5 s → 10 s → 30 s; `SO_SNDTIMEO` stays 100 ms.
- `httpd_config`: `max_open_sockets` raised 7 → 10, stack 32768 (PSRAM),
  priority 8, `recv_wait_timeout` / `send_wait_timeout` stay 120 s. Priority
  audit confirmed: httpd 8 preempts `net_task` 5 and LVGL adapter 6,
  `ota_finalize` 6, `device_ping` 6; `watchdog_heartbeat` 11, one-shot
  `health_check` 8 (15 s mark only). (The 7 → 10 raise was invalid under the
  default `CONFIG_LWIP_MAX_SOCKETS=10` — see the rc3 fix below.)

## 1.3.1-rc3 — HTTP not listening after rc2 (display only, RC increment)

Post-rc2 verification on `.230` failed: an OTA upload completed (~45 s,
1,687,248 bytes), the server returned `200 OK, Content-Length: 13`, then
hung (0 bytes received, 60 s timeout). After reboot, ping was stable (3/3,
5/5, 3/3, 0% loss) and UI/MQTT stayed alive, but `GET /version` /
`GET /syslog_status` were repeatedly `Connection refused` (curl exit 7,
4–23 ms) — no listener on port 80, not a hung handler.

Root cause: `max_open_sockets` raised to 10 in rc2 (`ota_http.c`) without
raising `CONFIG_LWIP_MAX_SOCKETS` (default 10). `httpd_start()` rejects
`max_open_sockets + 3 > CONFIG_LWIP_MAX_SOCKETS` (3 internal sockets) with
`ESP_ERR_INVALID_ARG`, so every retry failed identically and no server was
ever started. A register failure also returned without stopping the server
and left `s_server` non-NULL, so a retry was a no-op.

Fix (rc3):
- `sdkconfig.defaults`: `CONFIG_LWIP_MAX_SOCKETS=16` (10 + 3 = 13 ≤ 16).
- `ota_http.c`: retry the whole start (`httpd_start()` + all handler
  registrations via a new `register_all_handlers()` helper) up to 3 times;
  on register failure, `httpd_stop()` and clear `s_server` before retrying.
  The partial-start guard now stops and clears any stale server before
  starting. `httpd_start` logging includes `largest_free_internal`.
- `wifi_app.c`: exempt the first attempt (STA_START / first disconnect)
  from the 2 s `try_reconnect()` throttle (sentinel `UINT64_MAX`).
- `ota_http.c`: `httpd_resp_send()` lengths now use `strlen()` (fixing
  truncated `"OTA OK, rebooting"`, 13 → 17) and the success path delays
  100 ms before `esp_restart()` to flush the response.

Expected behaviour: `GET /version` and `GET /syslog_status` answer promptly
after boot (the `OTA HTTP server started on port 80` log appears), and OTA
uploads complete and reboot cleanly. Ping stability alone does not prove
HTTP is up.

## 1.3.1 — internal-heap fragmentation fix (display only, promoted from 1.3.1-rc10 final)

Post-rc9 verification on `.230` (3× `ttyACM0` flash, build SHA256
`1f470003b8d1b1f6fd05414ad9adf7921359ed210bc3a5a5d62bde230204bdb1`,
size `0x19fef0`, 1,703,664 bytes, 46% free, dirty 27 files) FAILED
reproducibly: `MQTT starting ... free_internal=3167 largest_free_internal=6144`,
`MQTT start: free_internal=903 largest_free_internal=6144` before
`esp_mqtt_client_start()`, `esp_mqtt_client_start OK: free_internal=547
largest_free_internal=336`, then immediately
`ENOSPC: keeping socket for backoff, free_internal=15 largest_free_internal=0`.
No `MQTT connected`, no `metrics received`, `metrics_fresh=0` forever.
Flash 3: `free_internal` cycles 43–155, `largest_free_internal` 16–128,
ENOSPC 22 in combined logs, `sendto 10.0.0.2:5514 failed: 12`, all HTTP/ping
polls failed (No route to host), 100% ping loss over 5 min, `wifi:m f null`
1 occurrence each log. Watchdog feeding (15→30+), no panic/IWDT — the
failure is fragmentation, not a watchdog defect.

Root cause: internal-heap fragmentation, not exhaustion. rc9 fixed the
`buffer.size` 8192→1024 and `WIFI_PS_NONE` (rc9 `wifi:m f null` down from
60/31 to 1) but the collapse persisted. Free internal is already ~3.5 k
at boot after the LVGL pool (64 KiB BSS), task stacks (`ota_finalize`
16 KiB internal, `health_check` 4 KiB, watchdog 2 KiB, `tcpip` 4 KiB,
MQTT worker 6,144 B internal, `device_ping` ping 4 KiB) and static BSS
(`s_payload` 6144, `payload_buf` 6144, `ota_handler` buf 8192). Upstream
`esp_mqtt_client_start()` creates the worker task via plain
`xTaskCreate()` (no `MALLOC_CAP_SPIRAM` — see `display/patches/mqtt_client_psram.patch`,
not applied) and `esp_mqtt_set_config()` allocates `in_buffer`/`out_buffer`
via plain `malloc()` (upstream `mqtt_client.c:435`, `mqtt_msg.c:625`).
`SPIRAM_MALLOC_ALWAYSINTERNAL=16384` made every `malloc()` ≤16 KiB prefer
internal DRAM for the life of the client (TLS/lwIP buffers too), collapsing
the free block within <1 s of MQTT start. ENOSPC is a symptom of the
collapsed TX queue, not a syslog leak — syslog queue/work buffers are
already PSRAM.

Fixes (rc10, display only):
- `SPIRAM_MALLOC_ALWAYSINTERNAL` 16384 → 4096 in `display/sdkconfig.defaults`:
  malloc() ≤4 KiB stays internal (DMA-safe); >4 KiB prefers PSRAM
  (fallback to DEFAULT). Wi-Fi DMA buffers use `MALLOC_CAP_DMA|INTERNAL`
  explicitly and are unaffected.
- Move static BSS to PSRAM (heap_caps_malloc, `MALLOC_CAP_SPIRAM|8BIT`):
  `mqtt_mon.c` `s_payload` (6144, allocated in `mqtt_mon_init()`),
  `model.c` `s_dev` (4×`device_live_t`), `topic_buf`/`payload_buf`
  (160/6144) and `model_process_queue` `msg` (allocated in `model_init()`),
  `ota_http.c` `buf` (8192, allocated in `ota_http_start()`).
- `main.c` `watchdog_heartbeat` (2 KiB) → PSRAM via `xTaskCreateWithCaps`
  (no cache-freeze / `esp_ota_*` calls in the heartbeat loop). `health_check`
  (4 KiB, must stay internal for `esp_ota_mark_app_valid_cancel_rollback()`)
  and `ota_finalize` (16 KiB, must stay internal for `esp_ota_end()`) are
  unchanged. MQTT worker stack (6,144 B internal) is unchanged — upstream
  `xTaskCreate()` has no caps; the `mqtt_client_psram.patch` is not applied.
- Confirmed intact: rc9 MQTT `buffer.size` 1024 / `out_size` 512,
  `WIFI_PS_NONE` after `esp_wifi_start()`, MQTT defer
  `largest_free_internal() >= 6144`, 30 s network/reconnect timeouts,
  keepalive 30 s, 30 s disconnect backoff + `s_auto_reconnect_pending`,
  syslog 500 ms pacing / ENOSPC keep-socket / 30 s backoff,
  `CONFIG_LWIP_MAX_SOCKETS=20`, `tcpip` stack 4096, LVGL adapter 16 KiB PSRAM,
  `net_task` 16 KiB PSRAM, `device_ping` 16 KiB PSRAM.

Expected behaviour: `free_internal` / `largest_free_internal` stable after
MQTT start (no collapse to ~15/0), `wifi:m f null` suppressed, ping stable
over ~5 min, `GET /version` / `GET /syslog_status` prompt, MQTT `metrics
received`, no ENOSPC storm, no panic, `health_ok: true`. `GET /version`
returns `ui: "1.3.1"`.

Cleaned rc10 verification (2026-12-28, `ttyACM0` only): PASS, 360 s / 5-min
stability on `.230`, build SHA256
`9220e095a2a080795d6abd03517bfdb9432f1494ce25e79d144c9328eeeabafa`,
1,698,176 bytes, 46% free, `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=4096`
verified in `display/sdkconfig`. The earlier rc10 build verification
(SHA256 `fdf45398595a1154568cdf534594636baef0c9cc794fabb48a7a773c4880b94f`,
1,704,688 bytes, 46% free) had the same 4096 threshold applied after
deleting the generated `display/sdkconfig` (first rc10 build
`028f7649d3882b202895b256f398a9db5ba9e798044b290d874007f9f43bb89c`
still had `16384` — `idf.py reconfigure` did not regenerate it). Promoted
to final `1.3.1` (version strings only, no `-rcN` suffix) after the cleaned
rc10 verification. Final `1.3.1` build verification (display only,
`cd display && idf.py build`, no flash/OTA/commit yet): SHA256
`aadc766f89f5bef0302febf487351a71d93d7ef2c86247e36bf4d32f3e65fcd9`,
size `0x19e970`, 1,698,160 bytes, 46% free (0x161690 of 0x300000
partition). `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=4096` verified in
`display/sdkconfig` and `display/build/config/sdkconfig.h`. Next step:
commit, then flash via `ttyACM0` to `.230` only, then verify 5-min ping
stability, `GET /version` + `GET /syslog_status`, MQTT `metrics received`,
no ENOSPC storm, no panic, `free_internal` stable.

## 1.3.1-rc9 — free_internal collapse / `wifi:m f null` / 49 s MQTT disconnect cycle (display only, RC increment, build only)

Post-rc8 verification on `.230` (3× `ttyACM0` flash, build SHA256
`2bbd85083cbdf40291fe214fb53b2f9f85333971c09884593454b8a973352331`,
size `0x19fee0`, 1,703,648 bytes, 46% free, dirty 27 files, boots 678/681/682)
FAILED reproducibly: `Deferred mark valid: health_ok=1` exactly once at
~17,085 ms all 3, `STA IP 192.168.8.230`, `locked=1`, `build_sta_config`,
`STA locked connect` (bssid `98:03:8e:49:3b:82`, ch 10), `httpd_start
attempt 1/3 OK`, `register /version OK`, `OTA HTTP server started on port 80`,
`version_handler`/`syslog_status_handler` entry/exit, `MQTT connected` once
at ~17–18 s, `metrics received`, `metrics_fresh 0 → 1`, `sendto success`
initially. Then ping/HTTP dead almost immediately — 1/3 replies at ~1 s
(boot 682, `health_ok:false` pre-mark), then 0 received / 100% loss for
all subsequent 15 s checks (20/20). `GET /version` / `GET /syslog_status`
empty after ~16 s. Serial stayed alive — watchdog `feed_count` reached 300
(flash 2) / 90+ (flash 3), no panic/IWDT, but network collapsed. MQTT
disconnected every ~49 s (6 disconnects in 300 s), `auto_reconnect_pending=1`,
`next_retry_ms` ~30 s later. `metrics_fresh` went `1 → 0` at 60 s stale
(age=60014 ms), then permanently 0. `wifi:m f null`: 60 occurrences (flash 2),
31 (flash 3), clustered 44–48 s and 87–91 s. ENOSPC: 10 in each 300 s
capture, `free_internal` collapses 3,535 → 83–139, `largest_free_internal`
112–48, `syslog sendto 10.0.0.2:5514 failed: 12`.

Root cause: internal-heap fragmentation, not exhaustion. Free internal at
boot is already ~3.5 k after LVGL pool (64 KiB BSS), task stacks
(`ota_finalize` 16 KiB internal, `health_check` 4 KiB internal, watchdog
2 KiB, `tcpip` 4 KiB, MQTT worker 6,144 B internal, `device_ping` ping
4 KiB), static BSS (`s_payload` 6144, `payload_buf` 6144, `ota_handler` buf
8192) and `SPIRAM_MALLOC_ALWAYSINTERNAL=16384` (plain `malloc()` prefers
internal DRAM up to 16 KiB). rc8's `config.buffer.size=8192` in
`mqtt_mon.c` is allocated by upstream `esp_mqtt_set_config()` via `malloc()`
and held for the lifetime of the client, exceeding the post-health-check
free block and leaving no contiguous internal block for Wi-Fi TX
allocations. The upstream default is 1024 (`MQTT_BUFFER_SIZE_BYTE`).
Power-save `WIFI_PS_MIN_MODEM` (set after `esp_wifi_start()` in rc8)
still triggered the null-data allocation failure in the power-save state
machine (upstream IDFGH-14817 / IDFGH-11615) when `largest_free_internal`
fell below ~112, buffering TX packets while in DTIM sleep and starving
ping/HTTP/MQTT. Keepalive ping at 15 s (half of 30 s) then aborts after
30 s without PINGRESP, producing the ~49 s disconnect cycle. ENOSPC
(errno 12) is a symptom of TX-queue saturation, not a syslog leak:
syslog queue/work buffers are PSRAM (32×256 B, work buffers PSRAM), and
syslog already paces sends to 500 ms and keeps the socket on ENOSPC.
HTTP handlers are lock-free (entry/exit logged in rc8), so HTTP hang is
downstream of Wi-Fi TX-queue starvation, not a handler lock.

Fixes (rc9, display only):
- MQTT: `buffer.size` 8192 → 1024 (upstream default), `buffer.out_size`
  1024 → 512. Metrics inbound handled via PUBLISH header-only split in
  upstream `mqtt_message_receive()`; outbound publish <80 bytes. Frees
  ~7 k internal heap, making `largest_free_internal >= 6144` reliable
  for the worker stack.
- Wi-Fi: `WIFI_PS_MIN_MODEM` → `WIFI_PS_NONE` after `esp_wifi_start()`
  (pre-start setting is reset by the driver). Mains-powered display: PS
  saving is irrelevant; NONE removes the null-data allocation path.
- Confirmed intact: MQTT defer `largest_free_internal() >= 6144`,
  30 s network/reconnect timeouts, keepalive 30 s, retransmit 5000 ms,
  30 s disconnect backoff + `s_auto_reconnect_pending`, syslog 500 ms
  pacing / ENOSPC keep-socket / 30 s backoff, `CONFIG_LWIP_MAX_SOCKETS=20`,
  `tcpip` stack 4096, watchdog heartbeat (pri 11, 1 s feed, 15 s IWDT,
  2 KiB internal), `ota_finalize` 16 KiB internal, `health_check` 4 KiB
  internal, `device_ping` 16 KiB PSRAM, LVGL adapter 16 KiB PSRAM.

Expected behaviour: `wifi:m f null` suppressed, ping stable over ~5 min,
`GET /version` / `GET /syslog_status` prompt, MQTT `metrics received`
without ~49 s disconnects, no ENOSPC storm, `free_internal` /
`largest_free_internal` stable in `watchdog_heartbeat diag`. `GET /version`
returns `ui: "1.3.1-rc9"`.

## 1.3.1-rc8 — Long-uptime degradation, watchdog/memory audit (display only, RC increment)

Post-rc7 verification on `.230` (2× `ttyACM0` flash, build SHA256
`3c30d27570277b8c3aa5996c74db35a6f6c2664d4753bdff8b0854e150fa9ede`,
size `0x19dfe0`, 1,695,712 bytes, 46% free, dirty 26 files) PARTIAL PASS:
fresh boot healthy (no panic at ~16.5 s, `Deferred mark valid: health_ok=1`
once, `STA IP 192.168.8.230`, `locked=1`, `MQTT connected`, `metrics_fresh=1`).
Long-uptime failure reproduced: after ~90–180 s ping 100% loss, HTTP timeout
then refused, MQTT `ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT (32774)` every ~25 s,
`metrics_fresh` stale after ~60 s, `wifi:m f null`, ENOSPC every ~30 s.

Watchdog: no defect found. `watchdog_init()` (15 s, idle cores 0/1,
`trigger_panic=true`, heartbeat priority 11, stack 2048 internal, only
heartbeat feeds `esp_task_wdt_reset()` every 1 s). No panic/IWDT in the long
capture, so the heartbeat/idle cores were alive. rc8 removes the syslog
call from the heartbeat diagnostic path and adds a serial-only 30 s heap
diagnostic (`watchdog_heartbeat heap diag: free_internal=...`).

Memory: fragmentation, not exhaustion. Internal stacks: health_check 4 KiB,
`ota_finalize` 16 KiB, watchdog 2 KiB, `tcpip` 4 KiB, MQTT worker 6,144 B
(guarded by `largest_free_internal() >= 6144`), `device_ping` ping 4 KiB.
PSRAM: LVGL adapter 16 KiB, `net_task` 16 KiB, `device_ping` 16 KiB, `syslog`
6,144 B, `httpd` 32,768 B. `CONFIG_LWIP_MAX_SOCKETS=20`, `tcpip` stack 4096.
`wifi:m f null` = null-data allocation failure (upstream IDFGH-14817 /
IDFGH-11615) when internal heap fragments under TX-queue pressure.
ENOSPC = lwIP TX queue full (sendto errno 12).

Fixes (rc8, display only):
- Wi-Fi: PS_NONE pre-start -> `WIFI_PS_MIN_MODEM` after `esp_wifi_start()`
  (upstream workaround); heap diagnostics on `STA disconnected`.
- MQTT: network timeout 15 s -> 30 s, reconnect timeout 10 s -> 30 s,
  keepalive 120 s -> 30 s (ping every 15 s), retransmit 1000 -> 5000 ms,
  disconnect backoff 5 s -> 30 s + `s_auto_reconnect_pending` (poll no longer
  destroys auto-reconnecting client).
- Syslog: successful sends paced to one per 500 ms; ENOSPC keeps the socket
  instead of closing/recreating it; heap diagnostics on ENOSPC.

Expected behaviour: ping stable over ~5 min, HTTP prompt, MQTT
`metrics received` without 25 s disconnects, no ENOSPC storm,
`GET /version` returns `ui: "1.3.1-rc8"`.

## 1.3.1-rc7 — Deterministic health-check panic on rc6 (display only, RC increment)

Post-rc6 verification on `.230` (build SHA256
`11192e939c2c345ac77dd4a5b00470a51afc1a46ccf9c6664ba0ce22613bdbe4`, size
`0x19dff0`, 46% free, dirty) FAILED deterministically: 5 consecutive identical
panics, each at ~16.5 s after boot, `boot_count` climbing 601→626 during ~3
min, ping flapping 33–66% loss / RTT spikes 217–388 ms / 0% / 100% loss.
`GET /version` showed `ui: 1.3.1-rc6`, `partition: ota_0`, `health_ok: false`.
`No `Deferred mark valid` log ever appeared; `syslog sent` stuck at 3,
`dropped_not_started: 14`. Positive rc6 fixes were present: `STA restored
BSSID lock: bssid=98:03:8e:49:3b:82 channel=10 (from NVS)`, `STA connected
... rssi=-27`, `STA IP 192.168.8.230`, `httpd_start: free_heap=4179231
free_internal=3455 largest_free_internal=7680`, `OTA HTTP server started`.

Root cause (rc7 fix, display only):
- `display/main/boot_diag.c:boot_diag_start_health_check()` in rc6 moved the
  one-shot health_check task from its internal-DRAM 4 KiB stack to
  `xTaskCreateWithCaps(..., MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)` to free a
  contiguous internal block for the MQTT worker. At 15 s the task calls
  `boot_diag_mark_valid(true, ...)` → `esp_ota_mark_app_valid_cancel_rollback()`
  (and, on failure, `esp_ota_mark_app_invalid_rollback_and_reboot()`), which
  rewrite the OTA data partition via `esp_partition_erase_range` /
  `esp_partition_write` → `esp_mmu_map()` → `esp_cache_freeze_caches_disable_interrupts()`.
  That function asserts `s_task_stack_is_sane_when_cache_frozen()` — the
  current task's SP must be in internal DRAM (`esp_ptr_in_dram(sp)`,
  `esp_cache_utils.c:96`). The panic capture showed exactly this:
  `assert failed: esp_cache_freeze_caches_disable_interrupts
  esp_cache_utils.c:96 (s_task_stack_is_sane_when_cache_frozen())`,
  `core= 0 addr=0x40383560 exception= 4`, `sp=0x3c18e900` — a PSRAM stack
  (0x3c...), not a DRAM stack. The crash therefore occurred inside
  `boot_diag_mark_valid()`, before `Deferred mark valid` and before
  `vTaskDelete(NULL)` (which only runs after a successful mark).
- This is the same rule already enforced by `display/main/ota_finalize.c`
  (16 KiB internal-DRAM stack) and `display/main/ota_http.c` (PSRAM httpd
  delegates `esp_ota_begin`/`esp_ota_end`/`esp_ota_set_boot_partition` to
  the finalizer task): cache-freeze / `esp_ota_*` flash operations must
  never run on a PSRAM stack.
- Fix: revert health_check to `xTaskCreate` (internal-DRAM 4 KiB stack,
  priority 8) — the rc5 configuration. The MQTT defer in `mqtt_mon_poll()`
  (`largest_free_internal() >= 6144`) still protects the MQTT worker start
  from depending on health_check's stack, so the 15 s internal allocation
  no longer starves MQTT: MQTT starts when the heap check passes, not when
  health_check is deleted.
- Confirmed intact (no rc7 regression): rc6 BSSID-lock persist / `s_connecting`
  guard / `settings_clear_wifi_lock()`, MQTT defer + priority 4 + 15 s
  network timeout, syslog ENOSPC 12||28 / socket close / 30 s backoff,
  `CONFIG_LWIP_MAX_SOCKETS=20`, `CONFIG_LWIP_TCPIP_TASK_STACK_SIZE=4096`.

Expected behaviour: no panic at ~16.5 s, `Deferred mark valid` logged once
after 15 s, `health_ok: true` on `GET /version`, `GET /syslog_status` shows
syslog `sent` increasing, ping stable over ~5 min, MQTT `metrics received`.
`GET /version` returns `ui: "1.3.1-rc7"`.

## 1.3.1-rc6 — Wi-Fi/HTTP/MQTT intermittent failure (display only, RC increment)

Post-rc5 verification on `.230` (2× `ttyACM0` flash, build SHA256
`65ca3ba5b602934371f1384b54590abc6b1367b47a4e43fd23155785c03c7b60`, size
`0x19dca0`, 46% free, dirty 23 files) FAILED: ping 100% loss on every 5-min
sample (one isolated 3/3 at 18:22:05 RTT 2.9/55.9/240 ms, then immediate
100% loss + `Destination Host Unreachable`), HTTP intermittent (multiple
`GET /version` / `GET /syslog_status` timed out at 8-15 s despite TCP
connection established, then later succeeded), MQTT disconnecting every
~10-20 s (`esp_tls_last_esp_err=32774`, `esp_mqtt_client_start failed`),
`metrics_fresh=0` / `ss=-1%`, and `syslog sendto ENOSPC` recurring ~30 s
with `enospc=0`. No `reason=4` / disconnect events in serial, RSSI -27 dBm.

Root causes (rc6 fixes, display only):
- `wifi_app.c` / `settings.c`: rc5 lock was never persisted — `log_connected_ap_info()`
  updated only RAM + the settings struct without `settings_save()`, so every
  boot restored `locked=0` (both rc5 boots: `STA direct connect attempt 1 ...
  locked=0`, lock only re-created after `GOT_IP`). Fix: `settings_save()`
  after lock update; `settings_clear_wifi_lock()` bypasses the preserve-stored
  fallback and commits `wifi_bssid=""` / `wifi_channel=0`. Added `s_connecting`
  guard to prevent duplicate `do_connect()` calls (STA_START + direct connect,
  delayed timer while associating) causing `ESP_ERR_WIFI_STATE` set_config
  failures; cleared on `STA_CONNECTED` / `STA_DISCONNECTED` / `GOT_IP`.
- `mqtt_mon.c`: upstream MQTT worker needs a contiguous 6144-byte internal
  block. rc5 logs showed `largest_free_internal=2816` (1024/704/576/272) while
  `free_internal` was ~3,200, so `esp_mqtt_client_start()` failed ESP_FAIL and
  backed off 5/10 s, succeeding only after a transient allocation freed
  (health_check deletion). Fix: defer `mqtt_mon_poll()` until
  `largest_free_internal() >= 6144` (log once, retry next 500 ms poll),
  move `health_check` task to PSRAM, set worker priority 4 and network
  timeout 15 s (default 10 s).
- `syslog_client.c`: ENOSPC detection compared `saved_errno` to the lwip
  `ENOSPC` macro (28) while `sendto()` reports errno 12 — so `enospc=0` on
  every failure and the 30 s fast path never fired. Fix: check 12 and 28,
  close the socket on ENOSPC to get a fresh lwip TX queue.
- `sdkconfig.defaults`: raise `CONFIG_LWIP_MAX_SOCKETS` 16→20 and TCP/IP
  task stack 3072→4096 for socket headroom under concurrent MQTT + httpd +
  syslog + device_ping + SNTP.
- `ota_http.c`: no handler change (handlers already lock-free / cache-only);
  httpd priority 8 / max_open_sockets 10 / 120 s timeouts retained.

Expected behaviour: next boot should restore `STA lock` from NVS
(`locked=1` on first connect), ping stable over ~5 min, `GET /version` /
`GET /syslog_status` answer promptly, MQTT connects and stays up
(`metrics received`), syslog `ENOSPC` stops escalating to 30 s backoff.
`GET /version` returns `ui: "1.3.1-rc6"`.

## 1.3.1-rc5 — Wi-Fi/HTTP stability (display only, RC increment)

Post-rc4 verification on `.230` was again intermittent: `GET /version` /
`GET /syslog_status` timed out (curl 28) alternating with connection
refused (curl 7), ping 10× failed then 1/3 with 66.7% loss (RTT 93.6 ms),
ARP `REACHABLE / DELAY / INCOMPLETE` — association flapping. Serial
(90–120 s) showed `refresh_home` running continuously, no panic/IWDT,
`httpd` started, `wifi:m f null` bursts, MQTT `esp_tls ... select()
timeout` / `Error create mqtt task` retries, and `syslog: sendto
10.0.0.2:5514 failed: 12 (Not enough space)` (backoff only, no storm).

Root causes (rc5 fixes):
- `wifi_app.c`: `reason=4` is `DISASSOC_DUE_TO_INACTIVITY` (marginal RSSI
  -69..-78 dBm), not auth failure. Two APs share SSID `NukeSolutions`
  on ch5 `98:03:8e:49:3b:66` (rssi ~-78) and ch10 `9a:25:4a:ec:e0:90`
  (rssi ~-69); fast-scan picks the strongest at association then drops
  and roams, flapping the MAC/ARP and starving HTTP. Fix: lock the
  last good BSSID (best RSSI seen on `GOT_IP`, persisted in NVS
  `wifi_bssid` / `wifi_channel`), restore it on boot, use
  `WIFI_ALL_CHANNEL_SCAN` + `failure_retry_cnt=3` + sort by signal +
  `threshold.rssi=-85` (password present) on every connect, and set
  `esp_wifi_set_max_tx_power(80)` (20 dBm) after `esp_wifi_start()`.
  Lock is cleared after 3× `NO_AP_FOUND`/`RSSI threshold` (201/212)
  or on `AUTH_FAIL`/`HANDSHAKE_TIMEOUT` (202/204), and on explicit
  `wifi_app_connect()`. Reason 4 keeps the lock.
- `ota_http.c`: `ota_http_start_if_needed()` (called from `GOT_IP`)
  restarts the HTTP server only if no listener is running and no OTA
  upload is in flight, recovering a lost listener without a reboot.
- `settings.c` / `ui_setup.c`: `settings_save()` now preserves the
  stored BSSID/channel when the snapshot is empty for the same SSID,
  and `join_wifi()` clears the lock only on a different SSID.

Expected behaviour: reconnects stay on the locked AP, `STA lock
updated:` lines show the chosen BSSID/channel/rssi, ping stays
stable over ~5 min, and `GET /version` / `GET /syslog_status` answer
promptly after reconnect. `GET /version` returns `ui: "1.3.1-rc5"`.

## 1.3.1-rc4 — Wi-Fi reconnect deadlock / SSID+password save fix (display only, RC increment)

Post-rc3 verification on `.230` was clean for HTTP (`OTA HTTP server started
on port 80`, `max_open_sockets=10`, boot 591→592, `health_ok`, no panic) but
Wi-Fi deadlocked: `STA disconnected: reason=4 rssi=-74 ssid=NukeSolutions`,
then `STA reconnect throttled (last 1081 ms ago, attempts=1)` with no further
`STA_START` / `STA_DISCONNECTED` events. `wifi_connected` stayed 0, MQTT and
syslog gated on Wi-Fi, ping failed 3/3 and HTTP was refused. Reselecting
the network in Wi-Fi settings then connected.

Fix (rc4):
- `wifi_app.c`: the first disconnect since the last successful connection
  (`STA_CONNECTED` / `GOT_IP`) is exempt from the 2 s reconnect throttle;
  throttled disconnects arm a 2 s delayed-retry `esp_timer` instead of
  deadlocking. `wifi_app_start()` calls `esp_wifi_connect()` directly after
  `esp_wifi_start()`, not only on `STA_START`, and reconnect logs include
  reason/RSSI/SSID/BSSID and throttle state. STA-only behaviour is
  preserved (no AP fallback).
- `settings.c` / `ui_setup.c`: `settings_save()` preserves a stored SSID /
  password when the snapshot is empty, and logs the commit result;
  `join_wifi()` preserves the stored password for the same SSID when the UI
  did not supply one, with explicit NUL termination. The Wi-Fi setup page
  restores both the stored SSID and password.
- `ota_http.c` / `boot_diag.c`: the rc3 httpd fix was verified intact
  (`max_open_sockets=10`, `CONFIG_LWIP_MAX_SOCKETS=16`, retry +
  `register_all_handlers()`, cache-only panic).

Expected behaviour: a disconnect within 2 s of connect retries immediately
(first disconnect), subsequent disconnects retry after 2 s, and the serial
log shows `STA reconnect attempt` with reason/RSSI. `GET /version` returns
`ui: "1.3.1-rc4"`. Ping stability alone does not prove Wi-Fi is connected.

## 1.3.1-rc1 — intermittent HTTP / Wi-Fi / syslog fix (display only)

Root causes found on `.230` (ping worked, `GET /version` / `GET /syslog_status`
timed out, occasionally 200 then offline for minutes):
- `GET /version` / `GET /syslog_status` opened NVS on every request via
  `boot_diag_get_last_panic()` / `panic_load_record()` — competing with
  `settings_save()` and delaying httpd handlers on a weak link.
- A stale legacy NVS panic record (`last_panic_task=health_check`,
  `pc=1077425500` (0x4038355c), `count=0`, `uptime=0`) was reported as a
  panic (`valid = count>0 || reason`), even though no real panic had been
  persisted. `boot_diag_panic_ram_persist()` never cleared `last_panic_task`,
  `last_panic_uptime`, `last_panic_heap`, `last_panic_largest`, or the
  ota/wifi/mqtt/paused flags, so the stale fields survived every boot.
- `ota_http_start()` returned on a single `httpd_start()` failure, leaving
  HTTP unreachable until the next reboot.
- STA `WIFI_EVENT_STA_DISCONNECTED` called `esp_wifi_connect()` immediately
  with no throttle, so weak-RSSI disconnect storms kept the IP flapping.
- `syslog_client_log_v()` held the queue `portENTER_CRITICAL` lock (interrupts
  disabled) for the whole vsnprintf/scrub/escape formatting phase, and
  `settings_take_lock()` used `portMAX_DELAY` in `POST /syslog_config`.

Fixes (display only, plus version parity in `main/config.h` / `main/web_ui.c`):
- `boot_diag.c`: cache the last-panic snapshot once at `boot_diag_init()`;
  `boot_diag_get_last_panic()` serves the cache. A record with `count==0`
  is treated as stale/invalid and cleared on boot; `boot_diag_panic_ram_persist()`
  erases legacy task/uptime/heap/ota/wifi/mqtt fields on a real panic.
  Health marking remains time-based (15 s) — `health_ok:true` does not prove
  HTTP is running.
- `ota_http.c`: retry `httpd_start()` up to 3 times with a 1 s delay.
- `wifi_app.c`: throttle reconnects to one attempt per 2 s (STA-only, no AP
  fallback, no SNTP change); log throttled attempts and reconnect attempts.
- `syslog_client.c`: format under a work mutex (interrupts enabled) and take
  the queue lock only for the insertion copy. `syslog_task` keeps its
  5 s → 10 s → 30 s backoff on send/resolve failure and gates on
  `wifi_app_connected()` / `mqtt_mon_is_paused()`.
- `settings.c`: `settings_take_lock()` waits at most 2 s (logs on timeout).
  `model_lock()` and `ota_finalize` remain as audited (model lock is held
  only briefly; finalizer uses a 30 s timeout, not `portMAX_DELAY` in the
  caller path).
- LVGL adapter priority is the default 6, below httpd at 8 and above
  `net_task` at 5 — LVGL refresh does not starve httpd. `watchdog_heartbeat`
  remains priority 11, `health_check` priority 8 (single 15 s mark, no lock).

Expected behaviour after deployment: `GET /version` / `GET /syslog_status`
return promptly when Wi-Fi is connected, `last_panic_*` shows only real
persisted panics (count > 0), and Wi-Fi reconnects are throttled instead of
storming. Deploy via OTA to `.230` only after user approval, then verify
`GET /version`, `GET /syslog_status`, and ping stability.

## Syslog

The display sends RFC 5424 UDP syslog to Sloggo (no TLS/auth, no VPN).
Compile-time flag `SYSLOG_ENABLED` (1, `display/main/ui_common.h`;
documented in `display/sdkconfig.defaults` — no Kconfig option). Runtime
config is in NVS `lcdmon`: `syslog_enabled` (default true), `syslog_host`
(`10.0.0.2`), `syslog_port` (5514), `syslog_tag` (`ESPGrowattDisplay`),
`syslog_level` (default INFO=1). The `SETUP_SYSLOG` page in `ui_setup.c` (host/port/tag fields, enable
toggle, a 2-column grid of 36 px level buttons — 2 rows × 36 + 6 pad_row
= 78 px, 376 px total) saves via
`settings_save()` and refreshes the worker with
`syslog_client_update_config()`. `POST /syslog_config`
(`?host=&port=&tag=&enabled=&level=`, no PIN — LAN only) in `ota_http.c`
updates `settings_get()`, persists via `settings_save()`, and calls
`syslog_client_update_config()`. It validates `port` 1–65535.
`settings_init()` migrates a stored `logs.arctosweblabs.gr` host to
`10.0.0.2` on first boot only when the stored value is exactly the
legacy default.

Severity: the RFC 5424 priority is computed from the level in
`syslog_client_log_v()` as `(1 << 3) + severity` (facility 1):
DEBUG -> `<15>1` (severity 7), INFO -> `<14>1` (severity 6),
WARN -> `<12>1` (severity 4), ERROR -> `<11>1` (severity 3);
unknown levels default to WARN (`<12>1`).

Structured Data: the record is
`<priority>1 <timestamp> <hostname> <tag> <procId> <msgId> <structuredData> <msg>`,
e.g. `<14>1 2026-12-27T08:40:49Z aabbccddeeff ESPGrowattDisplay d34e MSG-000001
[syslog@32473 level="info" tag="ESPGrowattDisplay" host="10.0.0.2" port="5514"]
Hello, world`. Proc ID is the last two MAC bytes as 4 hex digits
(never `-`), Msg ID is a monotonic `MSG-%06lu` counter incremented
under the queue lock, and the single Structured Data element uses the
`name@32473` form with `level` as a human-readable name
(`debug`/`info`/`warn`/`error`), the configured `tag`/`host`/`port`,
escaping `"`/`\`/`]` in values per RFC 5424. Delivery: a bounded
PSRAM queue (32 x 256 B, drop-oldest) drained by a dedicated low-priority
task (PSRAM stack 6 KiB) using non-blocking `sendto()` (100 ms
`SO_SNDTIMEO`). Enqueue never blocks `net_task`, `mqtt_mon_poll()`, LVGL,
or the httpd task. The worker gates on `wifi_app_connected()` and
pauses on OTA (`mqtt_mon_is_paused()` / `syslog_client_pause()`). Backoff
on send/resolve failure: 5 s -> 10 s -> 30 s (capped). Forwarding is
INFO and above by default via `syslog_client_info()` /
`syslog_client_debug()` helpers — selected high-value events (watchdog,
running partition, net_task, LCD ready, SNTP, Wi-Fi scan/STA IP, MQTT
connected/subscribe_all/paused, `parse_metrics` / `refresh_home`
diagnostics throttled to once per 10 s per device, OTA begin/end/httpd,
finalize) — not every MQTT message. DEBUG (0) is available via the
`SETUP_SYSLOG` page. No Wi-Fi/MQTT passwords, device PINs, or MQTT
payloads are sent (the client scrubs `password=/passwd=/pin=/token=`
values and the default password `test1234`). `GET /syslog_status`
(no PIN, LAN only) reports `enabled`, `compile_enabled`, `host`,
`port`, `tag`, `level`, `sent`, `dropped`, `queued`.

## What it does

- Boots the RGB panel, then Wi-Fi station mode (STA-only: no AP fallback,
  no 30-minute reboot — on `WIFI_EVENT_STA_DISCONNECTED`, `wifi_app.c`
  calls `esp_wifi_connect()` immediately, with no retry counter or gap.
  The inverter instead falls back STA -> AP with 8 retries every 2 s
  (`STA_RECONNECT_MAX`/`STA_RECONNECT_GAP_MS`), then reboots after 5
  minutes (`AP_STA_RETRY_REBOOT_MS`). See `docs/configuration.md` and
  `docs/mqtt.md`.)
- On first boot (`first_boot` = no saved Wi-Fi SSID or no saved MQTT host),
  walks through Wi-Fi (scan), one shared MQTT broker, and up to four saved
  devices. After setup, the Settings gear opens the `SETUP_MAIN` landing
  page (v1.2.13) showing the current Wi-Fi, broker, syslog, home display
  and device count as a 2-column grid of compact 110 px cards (Montserrat
  14 title + single-line, dot-truncated status + 36 px button, pad 6 /
  pad_row 6; Wi-Fi + MQTT side by side, Syslog + Home display side by
  side, Devices full-width; 354 px total, no scroll). The grid is an
  explicit 226 px container with flex_align START and flex_grow(0)
  (as are the cards and body), so cards stay 110 px
  instead of stretching to the container height; each can be edited
  directly without re-running the first-setup wizard and without a Wi-Fi
  scan. Broker edits commit only on "Save broker" and Wi-Fi edits commit
  only on "Join network"; in first-boot mode those actions advance to the
  next wizard step (MQTT / devices), and in post-setup mode they return
  to `SETUP_MAIN`. Back from `SETUP_MAIN` returns to Home.
- Each device has a name, Growatt prefix, optional JK-BMS prefix, command
  PIN, and an enabled flag. Enabled Growatt prefixes must be unique, and
  enabled JK prefixes must be unique. An empty JK prefix means no BMS.
- Subscribes to `<growatt>/#` and `<jk>/#` for every enabled device
  (enabled prefixes must be unique — see `settings_prefixes_unique()`)
- Shows an all-devices overview, then a device dashboard with Overview,
  Inverter, Battery, and Controls. The overview uses a full-page layout
  for one device, two tall columns for two devices, and a filled grid for
  three or four devices.
- Home views are selected by the number of cards on the current page (the
  `home_count` setting slices enabled devices into pages): one card uses
  view 1 (full-page single card), two use view 2 (two tall columns), and
  three or four use view 3 (filled grid). `home_page_count()` in `logic.c`
  computes `ceil(configured / count)` pages (1, 2, or 4 per page, default
  4). Swiping left/right on a home card pages through the remaining
  devices, and the last partial page uses the view for its card count. The
  home header shows one 16×16 circular dot per enabled device (config
  order, `enabled && growatt[0]`), filled by `model_view_state()` via
  `state_color()`: green for `LIVE`, amber for `STALE`, red for `FAULT` /
  `OFFLINE`. Dots whose enabled-order index falls on the current page
  (`page_start <= enabled_index < page_start + page_count`) get a 2 px
  `COL_TEXT` border; other dots have no border. `refresh_home()` updates
  fill and border every 400 ms tick. Tapping a dot jumps directly to the
  page containing that device (`enabled_index / settings_home_count()`,
  rebuild + refresh + slide animation) without opening the device card.
  The dots are shown on every page, including single-page layouts; there
  is no `"n / pages"` indicator anymore. The card disables LVGL gesture
  bubbling so gesture events reach the card, and tracks press/release:
  a dominant-horizontal movement beyond 40 px pages, while a tap opens
  the device, with `swipe_suppress_click` suppressing the trailing click
  after a swipe. Swipe LEFT (negative `dx` / `LV_EVENT_GESTURE_LEFT`)
  goes to the next page and a swipe RIGHT to the previous page. Paging
  is circular: `home_page_step()` applies `delta` modulo `pages` via the
  pure `home_next_page()` helper in `logic.c`, so swiping past the last
  page wraps to page 0 and swiping past the first page wraps to the last
  page. The animation uses the raw swipe delta (not the wrapped page
  difference), preserving slide direction on wraps. `home_page_step()`
  animates the newly rebuilt home body sliding in from +/-160 px to x=0
  over 300 ms (ease-out) instead of an instant rebuild.
- Panic-flow audit (1.3.0-rc9): no log inside `portENTER_CRITICAL` / lock
  holds in `display/main/syslog_client.c`, `model.c`, `settings.c`,
  `ota_http.c`, `boot_diag.c` or `panic_capture.c`; the panic handler is
  ISR-safe (RAM-only) and defers NVS persistence to boot. The display's
  `GET /version` unreachable on `192.168.8.230` is an ARP-incomplete /
  network issue, not a panic loop. In 1.3.0-rc9, `health_check_task()` in
  `display/main/boot_diag.c` never returns — after `boot_diag_mark_valid()`
  (15 s time-based) it calls `vTaskDelete(NULL)` exactly once, and a failed
  `esp_ota_mark_app_invalid_rollback_and_reboot()` persists health and
  leaves the device running instead of aborting.
- Home header status icons (v1.3.0-rc9): the former Wi-Fi / MQTT text pills
  are now icon-only, non-clickable status indicators. Wi-Fi uses
  `LV_SYMBOL_WIFI` (0xF1EB) and MQTT uses `LV_SYMBOL_LOOP` (0xF079), the
  circular/loop symbol for the publish/subscribe loop, replacing the
  v1.2.15 `LV_SYMBOL_ENVELOPE` envelope, each rendered at Montserrat 16
  in a 24×24 box. `refresh_home()` recolours them every 400 ms —
  `COL_OK` (green) when `wifi_app_connected()` / `mqtt_mon_connected()`,
  `COL_BAD` (red) when down — with no text change. Clock, brand/version,
  device dots, and the Settings button are unchanged.
- Overview uses the same solar / grid / inverter / load / battery
  power-flow map as the web dashboard. The battery node, home battery
  power, and the Battery tab use green for charging and red for
  discharging.
- Views 1 and 2 show the same fields in three rows, plus the `info` /
  `more` lines. Sizes below are view 1's: Row 1 (current W, 120 px) SOLAR /
  CONSUMPTION / GRID (`pv_w` / `load_w` / `ac_in`), with load percent
  under CONSUMPTION (`LoadPercent`, `%d%%`, blue `COL_GRID` `< 20%`,
  green `COL_OK` `20–80%`, red `COL_BAD` `> 80%`, `-`/`COL_MUTED` when
  the snapshot is stale); Row 2 (today kWh, flex-grow) SOLAR TODAY /
  CONSUMPTION TODAY / GRID TODAY
  (`today_kwh` / `load_today_kwh` / `grid_today_kwh`, displayed as
  `%.1f kWh`; `grid_today_kwh` is total grid import today:
  `Eac_chrToday_H` (registers 56-57) + `Eac_dischrToday_H`
  (registers 64-65)); Row 3 (108 px) BATTERY (SOC icon + power) /
  SELF-SUFFICIENCY (`today_kwh / load_today_kwh * 100`, capped 0–100,
  `%`, `-` if `load_today_kwh == 0` or the snapshot is stale) / ETA
  (caption `ETA FULL` while charging, `ETA EMPTY` while discharging,
  or `ETA` when idle; value `2h 15m` / `3h 40m` from
  `battery_eta_block()`, or `-` when idle, stale, or no estimate).
  ETA uses the MQTT/`estimate_valid` + `JK_FRESH_MS` gate and retains
  the last good estimate on stale via `last_estimate_valid`. `refresh_home()` guards current/today/load-%
  rows with a freshness check (`metrics_valid` and `now - metrics_ms <=
  METRICS_STALE_MS`, 60 s) instead of bare `metrics_valid`, so a stale
  snapshot shows `-` instead of a frozen old load % / kWh; SOC retains
  its last good value greyed on stale. Views 1 and 2 have no AVG CELL /
  CELL DIFF / MIN-MAX health strip, flow story, or bottom status line, so
  a fault shows as the `FAULT` badge and red border; the error text is on
  the Inverter and Battery tabs. View 1 values are Montserrat 28, captions Montserrat 14,
  load-% sub Montserrat 16, with 6 px `pad_row`. `info` (inverter temperature) / `more`
  (output/charge/BMS age) as single-line CLIP rows are fixed at 20 px
  and the card's 12 px bottom padding remains the internal bottom margin.
  View 2 fits these fields in a 385×408 px card (10 px padding, 8 px
  between rows): 84 px current row, flex-grow today row, and 88 px battery
  row. Row 1 values are Montserrat 24; today, self-sufficiency, and ETA
  values 20; battery power and load-% 16; captions 12. Columns are
  112 / 123 / 112 px, and the `TODAY` captions use two lines. The
  output/charge/BMS-age line has room for two lines, and a long device
  name is dot-truncated before the badge.
  View 3 is the compact grid for three or four devices: SOLAR / LOAD /
  BATTERY metrics (48 px, no subs), then SOLAR TODAY / LOAD TODAY /
  BATTERY power, flow-story, and battery-health rows (36 px each,
  Montserrat 14 values) under a 24 px title. It has no `info` / `more`
  lines and no ETA.
- `POST /ota` shows a centred, non-dismissible OTA popup while the upload
  is in progress: `ota_http.c` sets `ui_set_ota_updating(true)` (flag only,
  no LVGL access from the httpd task) before `ota_finalize_begin_ota()`,
  after `mqtt_mon_pause_polling()`. The 400 ms LVGL tick in `ui.c` renders a
  full-screen dim overlay with a centred panel. The overlay absorbs touches,
  blocking navigation, until the flag is cleared on an OTA abort/failure
  or the device reboots (fresh boot resets the flag). The panel is centred
  with flex alignment `LV_FLEX_ALIGN_CENTER`. The warning is a separate
  red (`COL_BAD`) `DO NOT TURN OFF` label on its own line, separate from
  "The device is updating." (Montserrat 24, `COL_TEXT`) and "The device
  will reboot automatically" (Montserrat 16, `COL_TEXT`). The panel
  border remains `COL_WARN`. A progress bar under the text lines shows
  the upload percentage: `ota_http.c` sets a flag-only
  `ui_set_ota_progress()` counter after each successful `esp_ota_write()`
  (computed as `received * 100 / Content-Length`, clamped 0..100), and
  `ui_set_ota_finalizing()` while `ota_finalize_begin()` runs, holding
  the bar at 100% with a "Verifying firmware..." status. The 400 ms LVGL
  tick updates the bar (`lv_bar_set_value`, 560×260 panel) from the
  volatile counters, never from the httpd task; aborts reset them via
  `ota_popup_abort()`. In 1.3.0, the 400 ms tick skips clock/home/device
  refreshes while the OTA popup is active (popup-only refresh) and the
  40 ms flow timer is paused via `ui_ota_updating()`, so LVGL redraws do
  not compete with `httpd_req_recv()`. The httpd task priority is raised
  from 3 to 8 (above `net_task` at 5) and the receive buffer enlarged from
  4 KiB to 8 KiB, with `recv`/`send` timeouts kept at 120 s. `wifi_app.c`
  logs STA RSSI on `IP_EVENT_STA_GOT_IP` / `WIFI_EVENT_STA_DISCONNECTED`
  and `ota_http.c` logs `elapsed_ms`/`bps` after each `esp_ota_write()` and
  total duration/average bps at `OTA end OK`; see `docs/ota.md`.
- `esp_ota_begin()`, `esp_ota_end()` / `esp_ota_set_boot_partition()` run
  from an internal-DRAM finalizer task (`ota_finalize.c`, 16 KiB internal
  stack, created early in `app_main()` before LVGL/net_task), not from
  the PSRAM-backed httpd task, because with rollback enabled
  `esp_ota_begin()` -> `esp_mmu_map()` -> `esp_cache_freeze_caches_disable_interrupts()`
  asserts a DRAM stack pointer (as does `esp_image_verify()` for
  `esp_ota_end()`). The health_check task's `esp_ota_mark_app_valid_cancel_rollback()`
  (rc7: internal-DRAM 4 KiB stack, not PSRAM) obeys the same rule — see
  `## 1.3.1-rc7`. `mqtt_mon_pause_polling()` clears
  `s_started`/`s_connected` and destroys the client, so no MQTT activity
  occurs during begin/finalize. `esp_ota_write()` still runs in the
  httpd task.
- Growatt metrics older than 60 seconds (`METRICS_STALE_MS`) are stale and
  JK-BMS data older than 60 seconds (`JK_FRESH_MS`) is stale on the display.
  The inverter's own JK-BMS `online` flag still uses 15 s.
- Controls send PIN-protected MQTT commands to the selected device:
  polling start/stop, poll now, output on/off, and reboot. Output and
  reboot ask for a stronger confirm. The Battery tab switches JK-BMS
  charge, discharge, and emergency mode.
- The Inverter tab has two dropdowns, side by side:
  - **Output source priority**: SBU, Solar first, Utility first, SUB
    (`<growatt>/command/output`).
  - **Charger source priority**: Solar first, Solar and utility, Only
    solar (`<growatt>/command/charger`).

  Picking an option checks for a saved PIN, then asks for confirmation;
  nothing is sent until **Send**. Without a PIN it opens Edit device.
  The dropdowns follow the values reported by the inverter, except while
  a list is open or its own confirmation is showing. After Cancel or Send
  they return to the reported value, so a sent change appears only once
  the inverter reports it. They show `-` until a valid value arrives.
  The Priority and Charge source rows above remain as read-only
  confirmation. Before settings arrive, those rows and the home cards
  show `Unknown`.

  The charger dropdown needs inverter firmware `1.3.4` or newer.
  Older firmware ignores the command, although the display still shows
  "Command sent". See [MQTT commands](../docs/mqtt.md#source-priority-commands).
- Ping and restart via TCP 1234 (v1.2.11): each device may carry an
  optional IPv4 `ip` address, shown and edited in Settings. The Controls
  tab gains Ping and Restart buttons and an IP/status line. `Ping` sends
  one ICMP Echo via the lwIP `esp_ping_new_session` thread (4 s timeout,
  `count=1`) and reports reachable / RTT / loss. `Restart` uses the
  stored device PIN over TCP to `<ip>:1234`: it sends `PIN <pin>`, waits
  for `PIN accepted`, sends `RESET`, waits for `Resetting...`, then closes.
  Restart shows a red confirmation dialog. Both operations run in a
  dedicated PSRAM-stack `device_ping` worker task (16 KiB, priority 6) and
  never block the LVGL task, `net_task`, or `mqtt_mon_poll()`. Results
  appear as a toast / status line (e.g. "Ping: 12 ms", "Restart sent",
  "Unreachable", "No IP configured", "No PIN saved"). The worker defers
  while Wi-Fi is not connected or MQTT polling is paused (OTA). In v1.2.14
  Ping and Restart are in the same 2-column LVGL grid as the six command
  buttons (4th row, columns 0 and 1), using the same `button()` helper and
  `LV_GRID_ALIGN_STRETCH`: Ping uses `COL_CARD2` and Restart uses the dark
  red `0x3a1b1b` (not the brighter `COL_BAD`) like Output off / Reboot
  inverter ESP. The separate `action_row()` / fixed-size buttons are no
  longer used for these two.
- Wi-Fi, broker, devices, and PINs are stored in NVS namespace `lcdmon`
- The `SETUP_MAIN` Settings landing page (v1.2.13) shows the current
  home display count ("Show <n> per page") alongside the assigned STA IP
  as compact 2-column 110 px cards, and opens `SETUP_HOME_COUNT` to
  change `home_count` (1, 2, or 4) — saved immediately to NVS `lcdmon`.
  The Edit-device page uses an explicit 204 px grid (3 rows × 64 px,
  flex_align START, no flex_grow(1)) of fields (336 px total) for all
  five fields (Name, Growatt prefix, JK-BMS prefix, Command PIN,
  IP address), the enabled toggle, and the Delete/Save/Cancel action row.
- The `SETUP_MAIN` Settings landing page shows the assigned STA IP
  (`wifi_app_ip()`) as `Wi-Fi: <SSID> - <IP>` when connected (plain ASCII
  hyphen; the em dash U+2014 is not in the Montserrat 14 glyph range),
  and `No IP` when not connected. The inverter Settings page likewise shows
  `wifi-current`/`wifi-sta` with the assigned IP in STA and AP modes.
- The httpd task stack is 32768 bytes and allocated in PSRAM
  (`MALLOC_CAP_SPIRAM`), since the `net_task` stack is likewise allocated
  in PSRAM in `main.c` and free internal heap at boot is only ~15 KiB.
  It also logs the `esp_err_t` from `httpd_start()` and URI registration.
  MQTT `ERROR`/`DISCONNECTED`/init/start failures are likewise logged
  in `mqtt_mon.c` for serial diagnosis.
- `esp_mqtt_client_start()` requires internal heap for the upstream MQTT
  worker task (6,144-byte internal-DRAM stack, plain
  `xTaskCreate`/`xTaskCreatePinnedToCore`, no `MALLOC_CAP_SPIRAM`). The
  LVGL adapter task (16 KiB) is moved to PSRAM (`stack_in_psram = true`)
  in `main.c`, freeing enough internal heap for the MQTT worker task.
  The upstream `WithCaps` variant
  (`xTaskCreatePinnedToCoreWithCaps` / `xTaskCreateWithCaps` with
  `MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT`) is stored as
  `display/patches/mqtt_client_psram.patch` for
  `components/mqtt/esp-mqtt/mqtt_client.c` but is not applied by default
  — no clean component override exists for the IDF mqtt component, so
  patching `$IDF_PATH` is not reproducible. `mqtt_mon.c` logs
  `esp_get_free_internal_heap_size()` / `heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)`
  (`largest_free_internal`) / `esp_get_free_heap_size()` before
  `esp_mqtt_client_init()`/`esp_mqtt_client_start()` and on failure,
  backs off 5 s -> 10 s -> 30 s instead of retrying every 500 ms.
  1.3.1-rc6: `mqtt_mon_poll()` defers `start_client()` until
  `largest_free_internal() >= 6144` (log once, retry next 500 ms poll)
  instead of burning 5/10 s start backoff when the internal heap is
  fragmented; the MQTT worker runs at priority 4 with a 15 s network
  timeout. 1.3.1-rc7: the `health_check` task was moved back to an
  internal-DRAM 4 KiB stack (reverting the rc6 PSRAM move, which caused
  a deterministic panic in `esp_ota_mark_app_valid_cancel_rollback()` —
  see `## 1.3.1-rc7` above). See `## 1.3.1-rc6` above.
  v1.2.10: `MQTT_EVENT_DISCONNECTED` reuses the same backoff mechanism
  with a fixed 5 s disconnect backoff (no start-failure increment), so
  `mqtt_mon_poll()` does not retry immediately while Wi-Fi is still
  reconnecting; `mqtt_mon_poll()` also defers `start_client()` until Wi-Fi
  has been connected for 3 s. `reset_start_backoff()` clears backoff and
  Wi-Fi stability tracking on successful start, pause, or apply.
- Dual OTA partitions: `nvs` 0x9000/0x4000, `phy_init` 0xf000/0x1000,
  `otadata` 0xd000/0x2000, `ota_0` 0x10000/0x300000 and
  `ota_1` 0x310000/0x300000 (3 MB each, `ota_0`/`ota_1` aligned to
  0x10000 as required for app partitions). The current firmware (~1.6 MB)
  fits in a 3 MB OTA partition. `GET /version` returns
  `version`/`ui`/`partition`/`offset`/`size`; `POST /ota` (Content-Length
  required, no global device PIN on the display — LAN only) stops MQTT
  polling before `ota_finalize_begin_ota()`, then `esp_ota_end()` /
  `esp_ota_set_boot_partition()` (run from the internal-DRAM
  `ota_finalize` task) and reboots. After startup, the display health
  check marks the image valid 15 s after boot
  (`esp_ota_mark_app_valid_cancel_rollback()`).
  Display bootloader rollback is enabled: `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`
  is set in `display/sdkconfig.defaults`. On a 30 s
  `ota_finalize_begin()` timeout, pending handle/partition state is
  cleared and the handle is aborted via `esp_ota_abort()`. A 15 s
  task watchdog (`watchdog_init()` in `main.c`, `watchdog_heartbeat_task`
  priority 11, reset every 1000 ms, fed only from that task) runs in the
  display. `settings.c` creates a settings mutex in `settings_init()`
  (checked), `settings_save()` snapshots `s_cfg` under the mutex and
  releases before NVS I/O, `settings_set_home_count()` locks around its
  update, and `ui_setup.c` guards `entry_done()`, `join_wifi()`,
  `save_broker()`, `toggle_tls()`, `save_device()`, and `delete_device()`
  writes with the same lock. `settings_get()` remains a raw pointer, but
  only the LVGL task may mutate it; `load_str()` truncates stored
  strings into a scratch buffer instead of silently dropping oversized
  values. `g_ui.selected`/`g_ui.edit_slot` are bounds-checked
  (`0 <= index < DISPLAY_MAX_DEVICES`) before every
  `settings_get()->devices[...]` access in `ui_device.c`/`ui_flow.c`/
  `ui_setup.c`, `build_home()` resets stale selection/edit-slot state
  on return home, and `model_enqueue_topic()` stores truncated lengths
  while `model_init()` checks `xSemaphoreCreateMutex()` results.
  `update_flow()` retains the last good SOC on stale instead of clearing
  the arc to 0; Battery cell tiles are 44 px and hide tiles beyond
  `cell_count`; and `go_back()` on Welcome is a no-op (preserving
  `first_boot`). Do not flash the root inverter build to
  `ttyACM0`.

## LVGL memory pool

The LVGL memory pool is **64 KiB** (`CONFIG_LV_MEM_SIZE=65536`, the
ESP-IDF / LVGL default — it is **not** set explicitly in
`display/sdkconfig.defaults`). The display does not allocate LVGL
objects persistently: `ui.c` rebuilds screens with `lv_obj_clean()`
on navigation, so peak live objects are one screen's worth (header,
home cards, device detail, or setup page) at a time. No LVGL
out-of-memory / allocation failure was observed in built firmware,
and there is no clear overflow risk justifying a raise. Do not raise
`CONFIG_LV_MEM_SIZE` without profiling `lv_mem_monitor()` on the
worst-case screen (4-card home grid + OTA popup). If a raise is ever
made, set it explicitly in `display/sdkconfig.defaults` and bump
`DISPLAY_VERSION` (and update this section).

## Build

```bash
source /home/gtrig/esp/esp-idf/export.sh
cd /home/gtrig/Projects/Personal/Arduino/ESPGrowatt/display
idf.py build
```

## Flash

First install only:

```bash
idf.py -p /dev/ttyACM0 flash
```

Subsequent updates are via OTA over the LAN (build from `display/`,
`curl -X POST --data-binary @display/build/ESPGrowattDisplay.bin http://<display-ip>/ota`
(POST, not `curl -T` — `-T` sends PUT and the display rejects it with 405),
then verify with `GET /version`). Do not flash the root inverter build
to `ttyACM0` and do not OTA the display from a different project.

Use the serial port that enumerates for the Waveshare board. After the
first flash, complete setup on the touchscreen. The broker address and
port are whatever the inverters already publish to. Each device PIN is
the PIN configured on that inverter. The display has no default MQTT
password baked in, and the inverter's default MQTT/AP password
`test1234` is insecure — change it on first setup (see `docs/mqtt.md`
and `docs/configuration.md`; do not change the inverter AP password
without hardware testing).

## Settings stored on the panel

| Key | Meaning |
|---|---|
| `wifi_ssid`, `wifi_pass` | Station credentials |
| `mqtt_host`, `mqtt_port`, `mqtt_user`, `mqtt_pass`, `mqtt_tls` | Shared broker |
| `home_count` | Devices per home page: 1, 2, or 4 (default 4) |
| `dN_name`, `dN_g`, `dN_jk`, `dN_pin`, `dN_en`, `dN_ip` | Device slot `N` from 0 to 3 (`dN_ip` = IPv4 dotted-quad for Ping/Restart, empty allowed; invalid stored values are cleared on load) |

Defaults before the first save: MQTT port 1883, TLS off, `home_count` 4,
and one enabled device named `Inverter 1` with prefixes `growatt` and
`jk-bms`. The inverter recovery-AP broker is not baked in.
