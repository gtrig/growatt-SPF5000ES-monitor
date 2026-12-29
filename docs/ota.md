# OTA

> **Detailed source for OTA.** This file is the single source for the
> OTA upload/finalizer/pop-up implementation. `AGENTS.md`,
> `display/README.md`, and `docs/README.md` contain only summaries of
> this section — do not duplicate OTA paragraphs there; update this
> file first and keep the summaries in sync.

Dual partitions `ota_0` / `ota_1` (see `partitions.csv`, `sdkconfig.defaults`).

## Upload (inverter)

`POST /ota` with the `.bin` firmware as the body. The request needs
`Content-Length`. A device PIN must already be set, and the request
must send header `X-ESPGrowatt-Pin`.

Handler (`ota_handler` in `web_ui.c`):

1. Get next update partition (`esp_ota_get_next_update_partition`).
2. `polling_pause()` (halts UART/Modbus activity without saving polling
   off) and `syslog_client_pause(true)` before `ota_finalize_begin_ota()`
   (which runs `esp_ota_begin()` from the internal-DRAM `ota_finalize`
   task, blocking with a 30 s timeout; on timeout the pending state is
   cleared and the handle is aborted).
3. Read chunks with `httpd_req_recv`, retry receive timeouts, and
   require the full `Content-Length`; `esp_ota_write()` runs on the
   httpd task.
4. `ota_finalize_begin()` (which runs `esp_ota_end()` /
   `esp_ota_set_boot_partition()` from the internal-DRAM finalizer
   task, blocking with a 30 s timeout; on timeout the pending state is
   cleared and the handle is aborted), then `esp_restart()`.

On begin/write/end/incomplete failure: abort, `polling_resume()`,
`syslog_client_pause(false)`, return error text. `ota_finalize_start()`
is created early in `app_main()` before `web_ui_init()`; `web_ui_init()`
sets `stack_size = 32768` (internal DRAM) and does not set
`MALLOC_CAP_SPIRAM`. 1.3.2-rc8: `max_open_sockets=10`,
`lru_purge_enable=true`, 120 s OTA recv/send timeouts unchanged.
After startup, deferred health marking (see
below) calls `esp_ota_mark_app_valid_cancel_rollback()` only after the
health check succeeds; `app_main()` does not mark the image valid
immediately. A crash during startup can roll back to the previous
slot. HTTP OTA
writes only the app image, so a device whose bootloader was not
reflashed with rollback enabled will not roll back until that bootloader
is installed.

## Display

The display has dual `ota_0` / `ota_1` partitions (3 MB each) plus
`otadata`, in `display/partitions.csv` (nvs 0x9000/0x4000,
`phy_init` 0xf000/0x1000, `otadata` 0xd000/0x2000, `ota_0`
0x10000/0x300000, `ota_1` 0x310000/0x300000; total ≤ 8 MB). The ~1.6 MB
display firmware fits in a 3 MB OTA partition. `GET /version` and
`POST /ota` are served by `display/main/ota_http.c`, mirroring
`web_ui.c`. The display has no global device PIN, so display OTA is
unauthenticated (LAN only) and `POST /ota` stops MQTT polling
(`mqtt_mon_pause_polling()`) before `ota_finalize_begin_ota()` (which
runs `esp_ota_begin()` from the internal-DRAM `ota_finalize` task),
then `esp_ota_end()` / `esp_ota_set_boot_partition()` (also run from
`ota_finalize`, not the PSRAM-backed httpd task) and reboots. After
startup, the display health check marks the image valid 15 s after
boot (`esp_ota_mark_app_valid_cancel_rollback()`), and the boot log
reports the running partition. Display
bootloader rollback is enabled: `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`
is set in `display/sdkconfig.defaults`, so a failed boot rolls back to
the previous slot. On a 30 s `ota_finalize_begin()` timeout, pending
handle/partition state is cleared and the handle is aborted via
`esp_ota_abort()`.

`esp_ota_begin()`, `esp_ota_end()` / `esp_ota_set_boot_partition()` run
from the internal-DRAM `ota_finalize.c` task (16 KiB internal stack,
created early in `app_main()` before LVGL/net_task), not from the
PSRAM-backed httpd task, because with
`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y` `esp_ota_begin()` ->
`esp_mmu_map()` -> `esp_cache_freeze_caches_disable_interrupts()` asserts
a DRAM stack pointer (as does `esp_image_verify()` for `esp_ota_end()`).
`ota_http.c` calls `ota_finalize_begin_ota()` (blocking, 30 s timeout)
before the upload loop; `mqtt_mon_pause_polling()` clears
`s_started`/`s_connected` and destroys the client, so no MQTT activity
occurs during begin/finalize. `esp_ota_write()` still runs in the
httpd task. If `ota_finalize_begin()` times out waiting (30 s) for the
finalizer, it clears `s_pending_handle`/`s_pending_partition` and
aborts the handle via `esp_ota_abort()`; `ota_finalize_begin_ota()` on
timeout clears `s_pending_begin_partition` and returns `ESP_ERR_TIMEOUT`;
`ota_finalize_task()` checks the `xSemaphoreGive()` return and logs
failure.

The display httpd task stack is 32768 bytes and allocated in PSRAM
(`MALLOC_CAP_SPIRAM`), since free internal heap at boot is only ~15 KiB.
The inverter httpd task (`main/web_ui.c` `web_ui_init()`) is different:
it sets only `stack_size = 32768` (internal DRAM) and does not set
`MALLOC_CAP_SPIRAM`. `httpd_start()` and URI-registration `esp_err_t`s
are logged, and MQTT `ERROR`/`DISCONNECTED`/init/start failures are
likewise logged in `mqtt_mon.c`. Selected OTA events (upload,
`ota_finalize_begin_ota`, end, httpd start, finalize OK / free_internal)
are forwarded to syslog via `syslog_client_info()`.

The LVGL adapter task (16 KiB) is moved to PSRAM (`stack_in_psram = true`
in `main.c`), freeing enough internal heap for the upstream MQTT worker
task (6,144-byte internal-DRAM stack, plain `xTaskCreate` /
`xTaskCreatePinnedToCore`, no `MALLOC_CAP_SPIRAM`). `mqtt_mon.c` logs
free internal/heap before `esp_mqtt_client_init()`/`esp_mqtt_client_start()`
and backs off 5 s -> 10 s -> 30 s on repeated failures instead of
retrying every 500 ms. The upstream `WithCaps` patch is stored at
`display/patches/mqtt_client_psram.patch` but is not applied by default
(no clean component override exists for the IDF mqtt component).

`POST /ota` shows a centred, non-dismissible OTA popup while the upload
is in progress: `ota_http.c` sets `ui_set_ota_updating(true)` (flag only,
no LVGL access from the httpd task) before `ota_finalize_begin_ota()`,
after `mqtt_mon_pause_polling()`. The 400 ms LVGL tick in `ui.c` renders a
full-screen dim overlay with a centred panel. The overlay absorbs touches
and blocks navigation until the flag is cleared on an OTA abort/failure
or the device reboots (fresh boot resets the flag). A progress bar under
the text lines shows the upload percentage: `ota_http.c` sets a
flag-only `ui_set_ota_progress()` counter after each successful
`esp_ota_write()` (computed as `received * 100 / Content-Length`,
clamped 0..100), and `ui_set_ota_finalizing()` while
`ota_finalize_begin()` runs, holding the bar at 100% with a "Verifying
firmware..." status. The 400 ms LVGL tick updates the bar
(`lv_bar_set_value`, 560x260 panel) from the volatile counters, never
from the httpd task; aborts reset them via `ota_popup_abort()`.

First install is `idf.py -p /dev/ttyACM0 flash` from `display/`; do not
flash the root inverter build to `ttyACM0`.

## Display OTA slowness (1.3.0-rc10)

The `1.3.0-rc9` display OTA took ~4 m 17 s to upload 1,683,568 bytes
(~6.5 kB/s; the first attempt aborted at 379,983 bytes in ~127 s at
~1.75 kB/s, `OTA receive ended early`, with ping RTT 1,081–1,400 ms and
33% loss to 192.168.8.230). The root cause is a weak Wi-Fi link, not
flash writes: 1,440-byte chunks arrived every ~200–300 ms, so
`httpd_req_recv()` was starved by a 4 KiB buffer and a low-priority
(httpd 3, below `net_task` 5) httpd task, while the 400 ms LVGL tick
kept refreshing the home/device screens under the OTA popup. `PS_NONE`
was already set, `mqtt_mon_pause_polling()` and `syslog_client_pause(true)`
already stop MQTT/syslog traffic, and `device_ping` already gates on
`mqtt_mon_is_paused()`, so no other Wi-Fi traffic competes during
`ota_handler()`.

1.3.0-rc10 therefore (display only; inverter unchanged except the
version bump):
- `display/main/wifi_app.c`: log STA RSSI via `esp_wifi_sta_get_ap_info()`
  on `IP_EVENT_STA_GOT_IP` (the `WIFI_EVENT_STA_CONNECTED` event carries
  no RSSI) and `wifi_event_sta_disconnected_t.rssi` on disconnect, with
  SSID/BSSID/channel; expose `wifi_app_rssi()` for the OTA start log.
- `display/main/ota_http.c`: raise `config.task_priority` from 3 to 8
  (above `net_task` at 5, below the watchdog heartbeat at 11), enlarge the
  static receive buffer from 4096 to 8192 bytes, keep `recv`/`send`
  timeouts at 120 s. Log `elapsed_ms`/`bps` after each `esp_ota_write()`
  and total `duration`/`avg_bps` at `OTA end OK`, plus `wifi_connected`/
  `rssi`/`ip` at OTA start, so a slow OTA can be told apart between
  TCP/RTT/loss and flash-write latency.
- `display/main/ui.c` / `ui_flow.c`: the 400 ms `on_tick` skips
  clock/home/device refreshes while the OTA popup is active (popup-only
  refresh via `refresh_ota_popup()`), and the 40 ms `on_flow` timer is
  paused via the new `ui_ota_updating()` getter. The popup and its
  flag-only progress updates are preserved.
- The inverter's `main/web_ui.c` OTA handler is unchanged except the
  header version bump.

Expected throughput on a healthy link is ~60–100 kB/s (1.68 MB in
~17–28 s) vs ~1.75–6.5 kB/s on the weak-link measurements above. A
slow OTA now reports `OTA received ... elapsed=... bps=...` in the
serial log and syslog, so the next diagnosis is RSSI + bps, not a
flash-write guess.

## Display HTTP / Wi-Fi / syslog intermittent failures (1.3.1-rc1)

On `.230` ping worked (3/3, RTT 9–117 ms) but `GET /version` / `GET /syslog_status`
timed out repeatedly, occasionally returning 200 then going offline for
minutes — not a single `httpd_start` failure. `health_ok:true` does not prove
HTTP is running, because the display health check is time-based only
(`boot_diag.c: health_check_task` marks valid 15 s after startup).

Root causes (display only):
- `GET /version` / `GET /syslog_status` opened NVS on every request via
  `boot_diag_get_last_panic()` → `panic_load_record()`. Fix: cache the
  last-panic snapshot once at `boot_diag_init()`; HTTP handlers serve the
  cache and do no NVS I/O per request.
- Stale legacy panic record: `last_panic_task=health_check`,
  `pc=1077425500` (0x4038355c), `count=0`, `uptime=0`. The old validity
  rule (`count>0 || reason`) reported it as a panic, and
  `boot_diag_panic_ram_persist()` never cleared `last_panic_task`,
  `last_panic_uptime`, `last_panic_heap`, `last_panic_largest`, or
  ota/wifi/mqtt/paused flags. Fix: a record with `count==0` is stale/invalid
  and cleared on boot; a real panic persist erases those legacy fields.
- `ota_http_start()` returned on a single `httpd_start()` failure. Fix:
  retry up to 3 times with a 1 s delay.
- STA disconnect called `esp_wifi_connect()` immediately with no throttle.
  Fix: one reconnect per 2 s (STA-only, no AP fallback, no SNTP change),
  logging throttled attempts.
- `syslog_client_log_v()` held the queue `portENTER_CRITICAL` lock (interrupts
  disabled) during formatting, and `settings_take_lock()` used
  `portMAX_DELAY` in `POST /syslog_config`. Fix: format under a work mutex
  (interrupts enabled), queue lock only for insertion; settings lock waits
  at most 2 s. `syslog_task` keeps 5 s → 10 s → 30 s backoff and gates on
  `wifi_app_connected()` / `mqtt_mon_is_paused()`.

Verified priorities: httpd 8 (above `net_task` 5 and the LVGL adapter default
6, below `watchdog_heartbeat` 11), `ota_finalize` 6, `device_ping` 6,
`syslog_task` 2, `health_check` 8 (single 15 s mark, no lock). No
`portMAX_DELAY` / blocking mutex was found in HTTP handlers themselves
(`version_handler` / `syslog_status_handler` use only the cached panic
snapshot, brief portMUX stats locks, and no `mqtt_mon_pause_polling` /
`syslog_client_get_stats_ex` blocking).

## Display HTTP handler hang (1.3.1-rc2)

On `.230` the rc1 build (`bc9941713e7a46f1547a97bd044ad208afb3acf4844782f7453d61a7c50ddfa8`)
still hung: `curl http://192.168.8.230/version` — TCP accepted, 0 bytes in 12 s,
`syslog_status` also timed out, while ping 3/3 (2.87/12.92/31.55 ms) and UI refreshes
continued. No panic/IWDT/Guru, no `STA disconnected`. `syslog sendto 10.0.0.2:5514
failed: errno 12 (Not enough space)` repeated at `backoff_idx=2` (30 s) intervals.

Root causes (rc1 fixes did not cover):
- `syslog_client_log_v()` took `s_work_mutex` with `portMAX_DELAY`. A low-priority
  task (syslog_task 2, net_task 5) holding the mutex while formatting starved the
  httpd task (8) indefinitely — priority inversion. Fix: bounded 100 ms timeout;
  on timeout the message is dropped instead of blocking the caller.
- `syslog_client_get_stats_ex()` took `s_queue_mux` in the handler path. Fix:
  lock-free snapshot (brief `s_stats_mux` copy + volatile `s_queue_count` read,
  no `s_queue_mux` lock). `syslog_client_get_config()` is a brief non-blocking
  `s_cfg_mux` copy. `esp_read_mac()` is cached once in `syslog_proc_id()`.
- `boot_diag_get_last_panic()` had a lazy NVS fallback if the cache was not loaded.
  Fix: handler serves only the boot cache (zeroed record if never loaded);
  `boot_diag_init()` is the only NVS load.
- ENOSPC in `syslog_task` now jumps straight to the 30 s backoff and drops the
  entry; `SO_SNDTIMEO` stays 100 ms.
- `httpd_config`: `max_open_sockets` 7 → 10, stack 32768 (PSRAM), priority 8,
  `recv_wait_timeout` / `send_wait_timeout` stay 120 s. Priority audit confirmed
  httpd 8 preempts `net_task` 5 and LVGL 6, `ota_finalize` 6, `device_ping` 6;
  `watchdog_heartbeat` 11, one-shot `health_check` 8 (15 s mark only).

## Display HTTP not listening after rc2 (1.3.1-rc3)

Post-rc2 verification on `.230` failed: an OTA upload completed (~45 s,
1,687,248 bytes) and the server returned `200 OK, Content-Length: 13`, then
hung (0 bytes received, 60 s timeout). After reboot, ping was stable (3/3,
5/5, 3/3, 0% loss) and UI/MQTT stayed alive, but `GET /version` /
`GET /syslog_status` were repeatedly `Connection refused` (curl exit 7,
4–23 ms) — i.e. no listener on port 80, not a hung handler. No `httpd` /
`wifi` / `STA` / `boot_diag` / `health` lines appeared in filtered captures.

Root cause: `max_open_sockets` raised to 10 in rc2 (`ota_http.c`) without
raising `CONFIG_LWIP_MAX_SOCKETS` (default 10). `httpd_start()` rejects
`max_open_sockets + 3 > CONFIG_LWIP_MAX_SOCKETS` (3 internal sockets) with
`ESP_ERR_INVALID_ARG` (httpd_main.c `HTTPD_MAX_SOCKETS` check), so every
retry failed identically and no server was ever started. The 7 → 10 change
was invalid under the default limit; the rc1 retry loop only retried
`httpd_start()`, not handler registration, and a register failure returned
without stopping the server and left `s_server` non-NULL.

Fix (rc3):
- `display/sdkconfig.defaults`: `CONFIG_LWIP_MAX_SOCKETS=16` (10 + 3 = 13 ≤ 16).
- `ota_http.c`: retry the whole start (`httpd_start()` + all handler
  registrations via a new `register_all_handlers()` helper) up to 3 times;
  on register failure, `httpd_stop()` and clear `s_server` before retrying.
  The partial-start guard now stops and clears any stale server before
  starting. `httpd_start` logging includes `largest_free_internal`.
- `wifi_app.c`: exempt the first attempt (STA_START / first disconnect)
  from the 2 s `try_reconnect()` throttle (sentinel `UINT64_MAX`); the
  throttle was only applied after a previous attempt.
- `ota_http.c`: `httpd_resp_send()` lengths for the literal replies now use
  `strlen()` (fixing truncated `"OTA OK, rebooting"`, 13 → 17) and the
  success path delays 100 ms before `esp_restart()` to flush the response.

Expected behaviour: `GET /version` and `GET /syslog_status` answer promptly
after boot (the `OTA HTTP server started on port 80` log appears, and
`httpd_start` logs `max_open_sockets=10`), and OTA uploads complete and
reboot cleanly. Ping stability alone does not prove HTTP is up.

## Display deterministic health-check panic (1.3.1-rc7)

Post-rc6 verification on `.230` (build SHA256
`11192e939c2c345ac77dd4a5b00470a51afc1a46ccf9c6664ba0ce22613bdbe4`, size
`0x19dff0`, 46% free, dirty) FAILED deterministically: 5 consecutive
identical panics, each at ~16.5 s after boot, `boot_count` climbing
601→626 during ~3 min, ping flapping 33–66% loss / RTT spikes 217–388 ms /
0% / 100% loss. `GET /version` showed `ui: 1.3.1-rc6`, `partition: ota_0`,
`health_ok: false`. `No `Deferred mark valid` log ever appeared; `syslog
sent` stuck at 3, `dropped_not_started: 14`.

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

## Display free_internal collapse / `wifi:m f null` / 49 s MQTT disconnect cycle (1.3.1-rc9)

Post-rc8 verification on `.230` (3× `ttyACM0` flash, build SHA256
`2bbd85083cbdf40291fe214fb53b2f9f85333971c09884593454b8a973352331`,
size `0x19fee0`, 1,703,648 bytes, 46% free, dirty 27 files, boots
678/681/682) FAILED reproducibly — see `display/README.md` 1.3.1-rc9
for the full capture. `free_internal` collapses 3,535 → 83–139
(`largest_free_internal` 112–48) within 44–91 s, `wifi:m f null`
clusters at 44–48 s and 87–91 s, ENOSPC (errno 12) 10× per 300 s,
MQTT disconnects every ~49 s, `metrics_fresh` `1 → 0` at 60 s stale
(age=60014 ms) then permanently 0, ping/HTTP dead after ~1 s
(1/3 replies at boot 682, then 0/20).

Root cause: internal-heap fragmentation. `SPIRAM_MALLOC_ALWAYSINTERNAL`
(16384) makes upstream `esp_mqtt_set_config()`'s plain `malloc()` for
`config.buffer.size=8192` consume internal DRAM for the life of the
client, on top of the 6,144-byte worker stack and TLS/lwIP buffers.
With LVGL pool (64 KiB BSS), `ota_finalize` (16 KiB internal),
`health_check` (4 KiB), watchdog (2 KiB), `tcpip` (4 KiB) and static
BSS (`s_payload` 6144, `payload_buf` 6144, `ota_handler` buf 8192),
free internal is already ~3.5 k at boot. After `health_check` deletion
at 17 s, MQTT connects, then the 8192 in_buffer leaves no contiguous
block for Wi-Fi TX allocations. `WIFI_PS_MIN_MODEM` (rc8, after
`esp_wifi_start()`) still triggered null-data allocation failures in
the power-save state machine (upstream IDFGH-14817 / IDFGH-11615)
when `largest_free_internal` < ~112, buffering TX packets and
saturating the lwIP TX queue (ENOSPC). Keepalive ping at 15 s aborts
after 30 s without PINGRESP, hence the ~49 s cycle. HTTP handlers are
lock-free (entry/exit logged in rc8); HTTP hang is downstream of
Wi-Fi TX-queue starvation, not a handler lock.

Fixes (rc9, display only): MQTT `buffer.size` 8192 → 1024 (upstream
default), `buffer.out_size` 1024 → 512 (PUBLISH header-only split
in upstream `mqtt_message_receive()` makes 1024 safe); Wi-Fi
`WIFI_PS_MIN_MODEM` → `WIFI_PS_NONE` after `esp_wifi_start()` (pre-start
setting reset by the driver; mains-powered display, PS saving
irrelevant). Syslog ENOSPC handling (500 ms pacing, keep socket,
30 s backoff) and MQTT defer (`largest_free_internal() >= 6144`),
30 s network/reconnect timeouts, keepalive 30 s, 30 s disconnect
backoff + `s_auto_reconnect_pending` confirmed intact.

Expected behaviour: `wifi:m f null` suppressed, ping stable over ~5 min,
`GET /version` / `GET /syslog_status` prompt, MQTT `metrics received`
without ~49 s disconnects, no ENOSPC storm, `free_internal` stable.
`GET /version` returns `ui: "1.3.1-rc9"`.

## Display internal-heap fragmentation fix (1.3.1, promoted from 1.3.1-rc10)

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
failure is fragmentation, not a watchdog defect. rc9's `buffer.size`
8192→1024 and `WIFI_PS_NONE` reduced `wifi:m f null` from 60/31 to 1 but
the collapse persisted.

Root cause: internal-heap fragmentation. Free internal is already ~3.5 k
at boot after the LVGL pool (64 KiB BSS), task stacks (`ota_finalize`
16 KiB internal, `health_check` 4 KiB, watchdog 2 KiB, `tcpip` 4 KiB,
MQTT worker 6,144 B internal, `device_ping` ping 4 KiB) and static BSS
(`s_payload` 6144, `payload_buf` 6144, `ota_handler` buf 8192).
Upstream `esp_mqtt_client_start()` creates the worker task via plain
`xTaskCreate()` (no `MALLOC_CAP_SPIRAM` — see
`display/patches/mqtt_client_psram.patch`, not applied) and
`esp_mqtt_set_config()` allocates `in_buffer`/`out_buffer` via plain
`malloc()` (upstream `mqtt_client.c:435`, `mqtt_msg.c:625`).
`SPIRAM_MALLOC_ALWAYSINTERNAL=16384` made every `malloc()` ≤16 KiB prefer
internal DRAM for the life of the client (TLS/lwIP buffers too), collapsing
the free block within <1 s of MQTT start. ENOSPC is a symptom of the
collapsed TX queue, not a syslog leak — syslog queue/work buffers are
already PSRAM.

Fixes (rc10, display only): `SPIRAM_MALLOC_ALWAYSINTERNAL` 16384 → 4096
in `display/sdkconfig.defaults` (malloc() ≤4 KiB stays internal, >4 KiB
prefers PSRAM; Wi-Fi DMA buffers use `MALLOC_CAP_DMA|INTERNAL` explicitly);
move static BSS to PSRAM — `mqtt_mon.c` `s_payload` (6144, `mqtt_mon_init()`),
`model.c` `s_dev` / `topic_buf` / `payload_buf` / `model_process_queue`
`msg` (`model_init()`), `ota_http.c` `buf` (8192, `ota_http_start()`);
`main.c` `watchdog_heartbeat` (2 KiB) → PSRAM via `xTaskCreateWithCaps`.
`health_check` (4 KiB, must stay internal for
`esp_ota_mark_app_valid_cancel_rollback()`) and `ota_finalize` (16 KiB,
must stay internal for `esp_ota_end()`) unchanged; MQTT worker stack
(6,144 B internal) unchanged (upstream `xTaskCreate()` has no caps).
Confirmed intact: rc9 MQTT `buffer.size` 1024 / `out_size` 512,
`WIFI_PS_NONE`, MQTT defer `largest_free_internal() >= 6144`, 30 s
network/reconnect timeouts, keepalive 30 s, 30 s disconnect backoff +
`s_auto_reconnect_pending`, syslog 500 ms pacing / ENOSPC keep-socket /
30 s backoff, `CONFIG_LWIP_MAX_SOCKETS=20`, `tcpip` stack 4096, LVGL
adapter 16 KiB PSRAM, `net_task` 16 KiB PSRAM, `device_ping` 16 KiB PSRAM.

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

## Display long-uptime degradation, watchdog and memory audit (1.3.1-rc8)

Post-rc7 verification on `.230` (2× `ttyACM0` flash, build SHA256
`3c30d27570277b8c3aa5996c74db35a6f6c2664d4753bdff8b0854e150fa9ede`,
size `0x19dfe0`, 1,695,712 bytes, 46% free, dirty 26 files) PARTIAL PASS:
fresh boot healthy (no panic at ~16.5 s, `Deferred mark valid:
health_ok=1` exactly once at ~16.7 s, `health_ok:true`,
`last_panic_count:0`, `STA connected`, `STA IP 192.168.8.230`, `locked=1`,
`OTA HTTP server started on port 80`, `MQTT connected` at ~17.9 s,
`metrics_fresh=1`, `GET /syslog_status` prompt, `boot_count`
incremented). Long-uptime failure reproduced on both flashes: after
~90–180 s ping 20/20 + 10/10 (0% loss) became 100% loss / ARP
incomplete, HTTP `curl` timeout (28) then connection refused /
no route to host, MQTT `ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT (32774)`
every ~25 s, `metrics_fresh` stale after ~60 s. Serial long capture:
`refresh_home` continued, no panic/IWDT, but `wifi:m f null` and
`sendto 10.0.0.2:5514 failed: 12` (ENOSPC) every ~30 s.

Watchdog audit (no watchdog defect): `display/main.c:watchdog_init()`
(15 s, `idle_core_mask=0x3`, `trigger_panic=true`, heartbeat priority 11
stack 2048 internal, only heartbeat feeds `esp_task_wdt_reset()` every
1 s, `esp_task_wdt_init()` before `ota_finalize_start()`). No panic/IWDT
was observed, so the heartbeat and idle cores were not starved; the
failure is not a watchdog timeout. `boot_diag` health-check (priority 8,
internal 4 KiB, 15 s delay) and `ota_finalize` (priority 6, internal
16 KiB, `portMAX_DELAY` wait) do not feed the watchdog and are not
long-running. rc8 only removes the syslog call from the heartbeat
diagnostic path (sole feeder) and adds a serial-only 30 s heap
diagnostic (`free_internal` / `largest_free_internal` / `free_heap`).

Memory audit (fragmentation, not exhaustion): internal stacks are
health_check 4 KiB, `ota_finalize` 16 KiB, `watchdog_heartbeat` 2 KiB,
`tcpip` 4 KiB (`CONFIG_LWIP_TCPIP_TASK_STACK_SIZE=4096`), MQTT worker
6,144 B internal (guarded by `largest_free_internal() >= 6144` in
`mqtt_mon_poll()`), `device_ping` 4 KiB ping task; LVGL adapter 16 KiB,
`net_task` 16 KiB, `device_ping` 16 KiB, `syslog` 6,144 B and `httpd`
32,768 B are PSRAM. `CONFIG_LWIP_MAX_SOCKETS=20` (13 <= 20 for
`max_open_sockets=10 + 3`). PSRAM queue / work buffers are PSRAM
(32×256 B syslog, 32×(160+6144 B) model queue). `wifi:m f null` is
the Wi-Fi driver's null-data allocation failure (upstream IDFGH-14817
/ IDFGH-11615): when the internal heap fragments under TX-queue
pressure the driver fails to allocate null-data frames and drops
traffic — ping/HTTP/MQTT starve while `refresh_home` continues.
ENOSPC is the same TX-queue saturation: `sendto` returns 12 when the
lwIP TX queue is full.

Root causes (rc8 fixes, display only):
- Wi-Fi: `esp_wifi_set_ps(WIFI_PS_NONE)` pre-start in rc7. PS_NONE is
  not the default (MIN_MODEM); in 5.5.x it still triggers `wifi:m f
  null` under heap pressure. rc8 sets `WIFI_PS_MIN_MODEM` after
  `esp_wifi_start()` (as in the power_save example) and logs the
  effective mode; adds heap diagnostics on `STA disconnected`.
- MQTT: `network.timeout_ms` 15 s -> 30 s, `reconnect_timeout_ms`
  10 s -> 30 s, `session.keepalive` 120 s -> 30 s (ping every 15 s),
  `message_retransmit_timeout` 1000 -> 5000 ms. `MQTT_DISCONNECT_BACKOFF_MS`
  5 s -> 30 s and `s_auto_reconnect_pending` — poll() no longer destroys
  the auto-reconnecting client on the 500 ms cadence; it waits 30 s
  before restarting, eliminating the 15 s + 10 s = 25 s disconnect cycle.
- Syslog: successful sends are paced to one per 500 ms
  (`SYSLOG_SEND_INTERVAL_MS`) instead of draining the queue
  immediately, and ENOSPC no longer closes/recreates the socket
  (rc6 churn). ENOSPC keeps the socket, drops the entry, 30 s backoff.
  Adds heap diagnostics on ENOSPC (serial only).

Expected behaviour: `wifi:m f null` suppressed / rare, ping stable
over ~5 min (not just boot), `GET /version` / `GET /syslog_status`
prompt, MQTT `metrics received` without 25 s disconnects, no ENOSPC
storm, `watchdog_heartbeat heap diag` shows stable free/largest_free.
`GET /version` returns `ui: "1.3.1-rc8"`.

## Display Wi-Fi/HTTP/MQTT intermittent failure (1.3.1-rc6)

Post-rc5 verification on `.230` (2× `ttyACM0` flash, build SHA256
`65ca3ba5b602934371f1384b54590abc6b1367b47a4e43fd23155785c03c7b60`, size
`0x19dca0`, 46% free, dirty 23 files, boots 598/600) FAILED: ping 100% loss
on every 5-min sample (one isolated 3/3 at 18:22:05 RTT 2.9/55.9/240 ms,
then immediate 100% loss + `Destination Host Unreachable`), HTTP
intermittent (multiple `GET /version` / `GET /syslog_status` timed out at
8-15 s despite TCP connection established, then later succeeded), MQTT
disconnecting every ~10-20 s (`esp_tls_last_esp_err=32774`,
`esp_mqtt_client_start failed`), `metrics_fresh=0` / `ss=-1%`, and
`syslog sendto ENOSPC` recurring ~30 s with `enospc=0`. No `reason=4` /
disconnect events in serial; RSSI -27 dBm, `STA IP 192.168.8.230`,
`refresh_home` every 400 ms.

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
- `ota_http.c`: no handler change (handlers already lock-free / cache-only;
  httpd priority 8 / max_open_sockets 10 / 120 s timeouts retained).

Expected behaviour: next boot should restore `STA lock` from NVS
(`locked=1` on first connect), ping stable over ~5 min, `GET /version` /
`GET /syslog_status` answer promptly, MQTT connects and stays up
(`metrics received`), syslog `ENOSPC` stops escalating to 30 s backoff.
`GET /version` returns `ui: "1.3.1-rc6"`.

## Display Wi-Fi/HTTP instability (1.3.1-rc5)

Post-rc4 verification on `.230` (2× `ttyACM0` flash, build SHA256
`2f860a335a591a2b077e78e76cefd7c16bcd97721cfd772b75cdcfce822b26a3`,
size `0x19d020`, `DISPLAY_VERSION 1.3.1-rc4`) FAILED on stability:
boot succeeded (first `GET /version` OK, `health_ok:1`, `STA IP
192.168.8.230`) then HTTP/ping became intermittent and unreachable
(`GET /version`/`GET /syslog_status` timeout 28 alternating with
connection refused 7; ping 10× failed, then 3/3 RTT 6.6/9.9/14.2 ms,
then 1/3 66.7% loss RTT 93.6 ms, then 0/3 100% loss; ARP
`REACHABLE / DELAY / INCOMPLETE`). Serial showed `refresh_home`
running continuously, no panic/IWDT, `httpd` started, `wifi:m f
null` bursts, MQTT `esp_tls ... select() timeout` / `Error create
mqtt task` retries, and `syslog: sendto 10.0.0.2:5514 failed: 12
(Not enough space)` (backoff only, no storm).

Root causes (display only, rc5 fixes):
- `wifi_app.c`: `reason=4` is `DISASSOC_DUE_TO_INACTIVITY` (marginal
  RSSI -69..-78 dBm), not auth failure. Two APs share SSID
  `NukeSolutions` on ch5 `98:03:8e:49:3b:66` (rssi ~-78) and ch10
  `9a:25:4a:ec:e0:90` (rssi ~-69); fast-scan picks the strongest at
  association then drops and roams, flapping the MAC/ARP and
  starving HTTP. Fix: lock the last good BSSID (best RSSI seen on
  `GOT_IP`, persisted in NVS `wifi_bssid` / `wifi_channel`), restore
  it on boot, use `WIFI_ALL_CHANNEL_SCAN` + `failure_retry_cnt=3` +
  sort by signal + `threshold.rssi=-85` (password present) on every
  connect, and set `esp_wifi_set_max_tx_power(80)` (20 dBm) after
  `esp_wifi_start()`. Lock is cleared after 3× `NO_AP_FOUND` /
  RSSI threshold (201/212) or on `AUTH_FAIL` / `HANDSHAKE_TIMEOUT`
  (202/204), and on explicit `wifi_app_connect()`. Reason 4 keeps
  the lock. The rc4 first-disconnect exemption / 2 s throttle /
  delayed-retry timer is preserved.
- `ota_http.c`: `ota_http_start_if_needed()` (called from `GOT_IP`)
  restarts the HTTP server only if no listener is running and no OTA
  upload is in flight, recovering a lost listener without a reboot.
  The rc3 httpd fix (`max_open_sockets=10`, `CONFIG_LWIP_MAX_SOCKETS=16`,
  retry + `register_all_handlers()`, cache-only panic) is intact.
- `settings.c` / `ui_setup.c`: `settings_save()` preserves the stored
  BSSID/channel when the snapshot is empty for the same SSID, and
  `join_wifi()` clears the lock only on a different SSID.

Expected behaviour: reconnects stay on the locked AP, `STA lock
updated:` lines show the chosen BSSID/channel/rssi, ping stays
stable over ~5 min, and `GET /version` / `GET /syslog_status` answer
promptly after reconnect. `GET /version` returns `ui: "1.3.1-rc5"`.
MQTT `esp_tls select() timeout` / `Error create mqtt task` are
downstream of Wi-Fi flapping: `mqtt_mon_poll()` defers 3 s after
Wi-Fi connect and backs off 5/10/30 s on start failure (net_task
priority 5 < httpd 8, so it does not starve HTTP). `syslog`
`ENOSPC` (errno 12) is TX-queue saturation from reconnect storms;
the existing 30 s ENOSPC backoff + gated send on `wifi_app_connected`
remains in place.

## Display Wi-Fi reconnect deadlock (1.3.1-rc4)

Post-rc3 verification on `.230` was clean for HTTP (`OTA HTTP server started
on port 80`, `max_open_sockets=10`, boot 591→592, `health_ok`, no panic) but
Wi-Fi deadlocked: `wifi:state: init -> auth -> assoc`, then
`STA disconnected: reason=4 rssi=-74 ssid=NukeSolutions bssid=9a:25:4a:ec:e0:90`,
then `STA reconnect throttled (last 1081 ms ago, attempts=1)` — and no further
`STA_START` / `STA_DISCONNECTED` events. The device sat with
`wifi_connected=0`, `mqtt_mon_poll: waiting for Wi-Fi`, `syslog gated:
wifi_connected=0`, ping 3/3 failed (100% loss), HTTP refused. Reselecting
the network in Wi-Fi settings then connected.

Root causes (display only, rc4 fixes):
- `wifi_app.c`: `STA_START`'s `try_reconnect()` set `s_last_reconnect_ms`,
  so a `STA_DISCONNECTED` within 2 s (auth/assoc failure) was throttled
  and never retried. The `UINT64_MAX` first-attempt sentinel (rc3) did not
  help because the first attempt itself consumed it. Fix: the first
  disconnect since the last successful connection (`STA_CONNECTED` /
  `GOT_IP`) is exempt from the 2 s throttle; throttled disconnects arm a
  2 s delayed-retry `esp_timer` instead of deadlocking. `wifi_app_start()`
  now calls `esp_wifi_connect()` directly after `esp_wifi_start()`
  (not only on `STA_START`), and reconnect logs include reason/RSSI/SSID/BSSID
  and throttle state. STA-only behaviour is preserved (no AP fallback).
- `settings.c` / `ui_setup.c`: `settings_save()` unconditionally wrote
  `wifi_ssid` / `wifi_pass`, and `join_wifi()` overwrote the stored
  password with an empty UI value on reselect. Fix: `settings_save()`
  preserves a stored SSID/password when the snapshot is empty, logs the
  commit result, and `join_wifi()` preserves the stored password for the
  same SSID when the UI did not supply one, with explicit NUL termination
  (`strncpy(..., sizeof(...) - 1)` + `dst[sizeof(dst) - 1] = '\0'`). The
  Wi-Fi setup page now restores both the stored SSID and password.
- `ota_http.c` / `boot_diag.c`: the rc3 httpd fix (`max_open_sockets=10`,
  `CONFIG_LWIP_MAX_SOCKETS=16`, retry + `register_all_handlers()`, cache-only
  panic) was verified intact in rc4; no regression.

Expected behaviour: a disconnect within 2 s of connect retries immediately
(first disconnect), subsequent disconnects retry after 2 s via the delayed
timer, and the serial log shows `STA reconnect attempt` with reason/RSSI.
`GET /version` still returns `ui: "1.3.1-rc4"`. Ping stability alone does
not prove Wi-Fi is connected — verify `STA IP` / `wifi_connected`.

## Deferred health marking (1.3.0-rc9)

`esp_ota_mark_app_valid_cancel_rollback()` is **not** called from `app_main()`
after startup. `boot_diag_start_health_check()` creates a health-check task
that marks the running image valid only after the first successful poll and
MQTT connect (inverter), or 15 s after startup (display). If neither is met, a 60 s fallback calls
`esp_ota_mark_app_invalid_rollback_and_reboot()` (health_ok=false,
`health_reason` recorded in NVS) instead of marking the image valid.
**1.3.0-rc9:** the health-check task never returns — it calls
`vTaskDelete(NULL)` after `boot_diag_mark_valid()` (exactly once, guarded by
`s_mark_valid_done`). Returning from the task in rc8 aborted it
(`FreeRTOS: Task "health_check" should not return`, `IllegalInstruction`
pc `0x40383e8c` via `panic_abort`). On the inverter, a graceful no-inverter
poll timeout (`poll_failures > 0`, `failure_count` increasing, `Response
timeout (raw=0 bytes)`, MQTT connected) is health evidence, not a crash:
it marks valid only when no panic was captured since boot
(`boot_diag_panic_ram_get()` generation unchanged). If the rollback in
`boot_diag_mark_valid(false)` fails (`ESP_ERR_OTA_ROLLBACK_INVALID_STATE`
/ "Rollback is not possible", e.g. already on `ota_0`), it logs a warning,
persists health, and leaves the device running — no reboot, no abort.
A panic before health marking rolls back. `boot_diag_init()` logs
running/next partition, `ota_state` (including `PENDING_VERIFY`
explicitly), `boot_count`, `rollback_count` (detected when the running
partition differs from the last recorded one and the previous boot did
not mark valid), and the persisted `last_panic` record to serial before
marking. The syslog copy of that boot/panic report is emitted later by
the syslog worker on the first ungated send loop
(`mqtt_client_wifi_ready()` true and not paused; AP mode counts as
ready).
In 1.3.0-rc9 the IWDT timeout is raised to 3000 ms (was 800 ms with
SPIRAM) so a legit 900 ms gap + 1000 ms response poll completes
before the interrupt watchdog fires. The panic handler stores the
record in `.rtc_noinit`
(volatile RAM only; normal `.bss` is cleared on reboot — the rc4 RAM
record was lost before `boot_diag_init()` could read it). `boot_diag_init()`
persists it to NVS (generation dedup) and logs it to serial before any
health marking; syslog delivery of that record is deferred until the
worker can send. A no-inverter Modbus timeout is a recoverable timeout, not a
panic: `read_header_scan()` / `read_exact()` poll non-blockingly
(`uart_read_bytes(..., 0)` + `vTaskDelay(10)`) and return after
`MODBUS_RESPONSE_TIMEOUT_MS`. `esp_ota_end()` frees the handle via its
cleanup path on success and failure, so the finalizer must not call
`esp_ota_abort()` after `end()`; `esp_ota_set_boot_partition()` failures
after a successful `end()` are logged and do not abort either.

**Panic-flow audit (1.3.0-rc9):** every OTA failure path in `ota_handler()`
resumes polling, MQTT, JK-BMS and syslog before returning; the success
path does not resume before `esp_restart()`. `mqtt_client_pause_polling()`
releases the handle under `mqtt_lock` and clears pending/started/reconnect
state; `mqtt_client_service()` and publish helpers are no-ops/refused
while paused. `ota_finalize.c` uses a short-lived request semaphore and
never logs inside a critical section. The `1.3.0-rc6` panic was a
`mqtt_client_service()` lock-held log, not an OTA path (see `docs/mqtt.md`).

## Inspect

`GET /version` returns `{"version": ..., "ui": "1.3.3-rc5", "partition": ...,
"offset": ..., "size": ..., "boot_count": ..., "rollback_count": ..., "ota_state": ...,
"health_ok": ..., "health_reason": ..., "last_panic_count": ..., "last_panic_reason": ...,
"last_panic_task": ..., "last_panic_pc": ..., "last_panic_uptime_ms": ...}` for the
running partition (both projects are versioned `1.3.3-rc5` in source).
Final promotion of verified `1.3.2-rc10`; committed as `c1f3e3d`.
Source `1.3.3-rc5` is built locally and remains undeployed.
Live `.231` `GET /version` (2026-12-29 ~14:54):
`version` `v1.1.14-19-gbc2a293-dirty`, `ui` `1.3.3-rc4`,
`partition` `ota_1`, `offset` 3211264, `size` 3145728,
`boot_count` 2546, `rollback_count` 3, `ota_state` 2,
`health_ok` true, `health_reason`
`first successful poll + MQTT connected`,
`last_panic_count` 0. After the rc4 OTA the first rc4 boot
was 2544; during a 120 s hold `boot_count` rose to 2545.
As of 14:50 it was still 2545 and healthy. A later recheck
found `boot_count` 2546 at 14:53 and it held through 14:54.
The extra reboot 2545 → 2546 is unexplained here.
`.232` currently runs `ui`
`1.3.2`, `partition` `ota_1`, `boot_count` 30, `rollback_count`
0, `ota_state` 2, `health_ok` true, `last_panic_count` 0,
`version` `v1.1.14-17-g2eddae7-dirty`.
Pre-OTA `.232` was `1.3.0` boot 25. `.232` was updated only
after `.231` verification passed. rc9 had been OTA'd to `.231`
only; boot 2529 was the expected software reset. Extra boots
2530–2534 were `reset=interrupt watchdog(5)`. Rollback did not
occur. Historical IWDT reboots remain a known open issue; the
stuck path is not proven. That endpoint also adds `boot_count`,
`rollback_count`, `ota_state`, `mark_valid_done`, `health_ok`,
`health_reason`, and `last_panic_*` fields. IWDT does not
increment `last_panic_count`. Display source is `1.3.3-rc5`. Live
`.230` currently reports `ui` `1.3.2`, `partition` `ota_0`,
`boot_count` 707, `health_ok` true, `version`
`v1.1.14-17-g2eddae7`. The display was not updated in this
deploy. Pre-OTA it was `1.3.2-rc7` boot 706. `/dev/ttyACM0`
was absent; OTA used `POST /ota`.
LCD layout was not visually confirmed.

## Known issues

OTA over the Wi-Fi AP is unreliable: `curl` uploads of ~847 KB can
return `exit 55`/`52`/`56`, `OTA end failed`, and the device may reboot
or stay on `ota_0`/`ota_1`. Retry repeatedly — do not assume a code bug.

Display OTA: `curl -T` sends PUT and the display `POST /ota` handler
rejects it with `405 Method Not Allowed`; use
`curl -X POST --data-binary @display/build/ESPGrowattDisplay.bin`.
POST uploads have stalled after ~64 KB to ~790 KB (server closing the
connection / `exit 56`), and a full upload can reset the device while
`GET /version` still reports the previous partition — i.e. the new image
did not mark valid and rolled back. The flaky link (intermittent
`GET /version` timeouts, ping 20-66% loss) is the most likely cause;
retry and confirm the partition swap before declaring success. In
1.3.0, slowness on a weak link (RTT ~1 s, 33% loss, ~1.75–6.5 kB/s)
is mitigated by raising the httpd task priority, enlarging the receive
buffer, and pausing LVGL refreshes during OTA (see above); diagnose
further uploads with the new `OTA received ... elapsed_ms/bps` and
`wifi_app_rssi()` logs, and expect ~60–100 kB/s on a healthy link.
