# TCP Debug

TCP debug server on port **1234** (`tcp_debug.c`), on the device's current IP.
On the recovery AP that is **192.168.4.1:1234**. It bypasses the HTTP server
entirely, so if the web page crashes this still works.

```bash
nc -v <device-ip> 1234
```

Commands (one per line):

| Command | Effect |
|---|---|
| `PING` | `PONG` |
| `STATUS` | online / polls / failures / last_poll / free_heap / last_error |
| `REGISTERS` | dump input 0-44 and holding 0-112 |
| `LOG` | dump log ring (newest first) |
| `HEAP` | free heap size |
| `UPTIME` | uptime in ms |
| `PIN <pin>` | unlock `START`, `STOP`, `POLL`, `RAW`, and `RESET` for this session |
| `START` / `STOP` | enable / disable Modbus polling (persisted), PIN required |
| `POLLING` | report polling enabled state |
| `POLL` | request one poll cycle, PIN required |
| `RAW` | capture RX bytes, PIN required |
| `RESET` | `esp_restart()`, PIN required |
| `HELP` | list all commands |

`REGISTERS` dumps **input 0-44 only** and **holding 0-112 all**
(`GROWATT_HOLDING_COUNT` = 113, guarded by `input_valid` /
`holding_valid`). Note: the `HELP` text in `main/tcp_debug.c` still
says "holding 0-44" — that line is stale; the dump implementation
loops over all 113 holding registers. A new TCP session starts
unauthenticated. If no device PIN is set, `PIN <pin>` is rejected.

Live log lines (`Input poll ...`, `Holding poll ...`, `TX: ...`, `RX: ...`)
are also streamed to any connected TCP client as they happen.

1.3.2-rc8: each accepted client sets `SO_RCVTIMEO` to 60 s. An idle
or stuck debug client is closed so it cannot hold a socket forever
and starve HTTP/MQTT of the lwIP table. Interactive sessions stay up
while the client keeps sending. The command set is unchanged.
Current source is `1.3.3`. Live `.231` currently runs
inverter `1.3.3` (`boot_count` 2554, `ota_state` 2).
First final boot was 2551; extra reboots 2551 → 2554 are
unexplained. Live `.232` currently runs `1.3.3`
(`boot_count` 32). This documentation pass did not re-read
TCP debug.
