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

`REGISTERS` dumps input 0-44 and holding 0-112. A new TCP session starts unauthenticated. If no device PIN is set, `PIN <pin>` is rejected.

Live log lines (`Input poll ...`, `Holding poll ...`, `TX: ...`, `RX: ...`)
are also streamed to any connected TCP client as they happen.
