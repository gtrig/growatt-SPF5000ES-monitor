#pragma once
#include <stdint.h>
#include "driver/uart.h"

#define AP_SSID         "ESPGrowatt-Test"
#define AP_PASSWORD     "test1234"
#define AP_CHANNEL      1
#define AP_MAX_STA      4

#define MODBUS_UART_NUM UART_NUM_1
#define MODBUS_TX_GPIO  17
#define MODBUS_RX_GPIO  18
/* Set to 1 to swap TX/RX pins in software (TTL side only).
 * This does NOT invert the RS-232 side; RS-232 TX/RX are hardware wires
 * through the HW-027 MAX3232. Swapping pins is only useful if the TTL
 * wiring was straight (TTL TXD -> GPIO17, TTL RXD -> GPIO18). */
#define MODBUS_SWAP_TX_RX 1
#define MODBUS_BAUD_RATE 9600
#define MODBUS_SLAVE_ID 1

#define MODBUS_RESPONSE_TIMEOUT_MS 1000
#define MIN_COMMAND_GAP_MS 900
#define POLL_INTERVAL_MS 5000

/* Enabled (v1.1.13): write-test mode is on. The web UI allows toggling
 * holding register 0 between 0x0000 (output enable) and 0x0100
 * (output disable), and POST /write and MQTT command/toggle /
 * command/output are allowed (PIN / PIN token still required). */
#define ENABLE_WRITE_TEST 1

/* Wi-Fi failsafe (v1.1.14): when 1, a Wi-Fi STA failure transition
 * (first disconnect / retries exhausted -> AP fallback) auto-re-enables
 * the output via wifi_failsafe_reenable_output() in main.c when
 * holding[0] reads 0x0100 (output disabled) and polling is enabled.
 * When 0, Wi-Fi failure only falls back to the recovery AP / reboots on
 * the 5-minute AP retry timer without touching holding[0]. The 5-minute
 * AP retry timer (AP_STA_RETRY_REBOOT_MS) applies regardless of this flag.
 * This is a Wi-Fi-failure path only — it is not triggered by MQTT/HTTP
 * toggle requests. */
#define FAILSAFE_OUTPUT 1

#define WEB_PORT 80

/* If STA join fails and the recovery AP starts, reboot after this interval
 * so the next boot can try the configured home Wi-Fi again. */
#define AP_STA_RETRY_REBOOT_MS (5 * 60 * 1000)

/* After a successful join, retry STA this many times before the recovery AP. */
#define STA_RECONNECT_MAX 8
#define STA_RECONNECT_GAP_MS 2000

/* Shown on the right side of the header menu. Bump this whenever the
 * firmware or UI changes. */
#define ESPGROWATT_VERSION "1.3.5"

/* Syslog (v1.2.0): compile-time enablement for RFC 5424 UDP syslog to
 * Sloggo. Runtime settings (syslog_enabled/host/port/tag/level) are in
 * NVS "settings" (see main/settings.c). When SYSLOG_ENABLED is 0,
 * syslog_client is a no-op and its task is not created. */
#define SYSLOG_ENABLED 1
#define SYSLOG_DEFAULT_HOST "10.0.0.2"
/* Legacy default host (pre-v1.2.2): settings_load() migrates a stored
 * SYSLOG_LEGACY_DEFAULT_HOST to SYSLOG_DEFAULT_HOST on first boot after
 * the update, only when the stored value is exactly the legacy default. */
#define SYSLOG_LEGACY_DEFAULT_HOST "logs.arctosweblabs.gr"
#define SYSLOG_DEFAULT_PORT 5514
#define SYSLOG_DEFAULT_TAG "ESPGrowatt"
/* Default runtime level: INFO (1) — INFO/WARN/ERROR are forwarded by
 * default (via syslog_client_info/debug helpers); DEBUG (0) is available
 * via POST /syslog_config?level=0. No passwords/PINs/payloads are sent. */
#define SYSLOG_DEFAULT_LEVEL 1
/* Two syslog channels share the host/port/tag and the master enable flag:
 * "debug" (firmware diagnostics, filtered by SYSLOG_DEFAULT_LEVEL) and
 * "device" (inverter/BMS faults and operational events). The device level
 * is 1..3 (INFO/WARN/ERROR). */
#define SYSLOG_DEFAULT_DEBUG_ENABLED 1
#define SYSLOG_DEFAULT_DEVICE_ENABLED 1
#define SYSLOG_DEFAULT_DEVICE_LEVEL 1
