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

/* Shown in the page footer. Bump this whenever the firmware or UI changes. */
#define ESPGROWATT_VERSION "1.1.14"
