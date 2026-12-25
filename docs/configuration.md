# Configuration

## `main/config.h`

| Define | Default | Meaning |
|---|---|---|
| `AP_SSID` | `ESPGrowatt-Test` | SoftAP SSID (fallback if persisted empty) |
| `AP_PASSWORD` | `test1234` | SoftAP password |
| `AP_CHANNEL` | 1 | AP channel |
| `AP_MAX_STA` | 4 | Max AP stations |
| `MODBUS_UART_NUM` | `UART_NUM_1` | UART1 |
| `MODBUS_TX_GPIO` / `MODBUS_RX_GPIO` | 17 / 18 | UART1 TX/RX |
| `MODBUS_SWAP_TX_RX` | 1 | Swap TX/RX in software (TTL side only) |
| `MODBUS_BAUD_RATE` | 9600 | Baud |
| `MODBUS_SLAVE_ID` | 1 | Slave ID |
| `MODBUS_RESPONSE_TIMEOUT_MS` | 1000 | Response timeout |
| `MIN_COMMAND_GAP_MS` | 900 | Minimum gap between commands |
| `POLL_INTERVAL_MS` | 5000 | Default poll interval (persisted via `poll_interval_ms`) |
| `ENABLE_WRITE_TEST` | 0 | 1 allows web toggle of holding 0 |
| `WEB_PORT` | 80 | HTTP port |
| `AP_STA_RETRY_REBOOT_MS` | 1800000 | If a configured home Wi-Fi join fails and the recovery AP starts, reboot after 30 minutes so the next boot can try that network again. Intentional AP mode with no STA config does not reboot. |
| `STA_RECONNECT_MAX` | 8 | After a successful join, retry STA this many times before the recovery AP |
| `STA_RECONNECT_GAP_MS` | 2000 | Delay between STA reconnect attempts |
| `ESPGROWATT_VERSION` | `1.0.17` | UI version shown on the right side of the page footer |

## `sdkconfig.defaults`

- Custom dual-OTA partition table (`partitions.csv`): `ota_0` / `ota_1`,
  each `0x180000` (1.5 MB). Binary is ~1.2 MB (`0x12fe80`, 21% free in
  smallest partition). Device flash is **8 MB** (`CONFIG_ESPTOOLPY_FLASHSIZE_8MB=y`
  in `sdkconfig.defaults`). A previous build set 16 MB partitions — reverted.
- NimBLE: `CONFIG_BT_ENABLED=y`, `CONFIG_BTDM_CTRL_MODE_BLE_ONLY=y`,
  `CONFIG_BT_BLUEDROID_ENABLED=n`, `CONFIG_BT_NIMBLE_ENABLED=y`.
- `main/CMakeLists.txt`: `REQUIRES bt mqtt`, includes `settings.c`,
  `jk_bms_ble.c`, `mqtt_client_app.c`, `growatt_modbus.c`, `web_ui.c`.

## Build / Flash

```bash
source /home/gtrig/esp/esp-idf/export.sh
cd /home/gtrig/Projects/Personal/Arduino/ESPGrowatt
idf.py build
idf.py flash -p /dev/ttyACM0   # COM port (USB-to-UART, GPIO 43/44); console logs on COM, not ttyACM0 alone
```

After flashing, disconnect USB and join the AP, then browse to
`http://192.168.4.1`.

## Runtime config (persisted)

See [persistence.md](persistence.md) and [web-ui.md](web-ui.md):
`POST /wifi_scan_start` and `GET /wifi_scan` list nearby networks for the Wi-Fi page,
`POST /wifi_config` (SSID/password/channel/max_sta/enabled -> reboot; empty password joins an open network),
`POST /device_id` (header name, persisted, no reboot),
`POST /mqtt_config` (host/port/user/password/growatt_topic/jk_topic/use_tls),
`POST /jk_bms_connect?mac=`, `POST /jk_bms_disconnect`, polling start/stop + `poll_interval_ms`.
