# TCP Debug

TCP debug server on **192.168.4.1:1234** (`tcp_debug.c`), bypasses the
HTTP server entirely (if the web page crashes, this still works).

Join the AP, then connect:

```bash
nc -v 192.168.4.1 1234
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
| `POLL` | request one poll cycle |
| `START` / `STOP` | enable / disable Modbus polling (persisted) |
| `POLLING` | report polling enabled state |
| `RESET` | `esp_restart()` |
| `HELP` | list all commands |

Live log lines (`Input poll ...`, `Holding poll ...`, `TX: ...`, `RX: ...`)
are also streamed to any connected TCP client as they happen.
