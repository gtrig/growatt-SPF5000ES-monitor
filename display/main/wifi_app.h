#pragma once

#include <stdbool.h>
#include <stdint.h>

#define WIFI_SCAN_MAX 12

typedef struct {
    char ssid[33];
    int rssi;
    bool open;
} wifi_scan_item_t;

/* Initialises netif, event loop, Wi-Fi STA and connects if configured. */
void wifi_app_start(void);
/* Returns whether Wi-Fi STA is connected. */
bool wifi_app_connected(void);
/* Returns the last good BSSID (hex "xx:xx:..." string) as a lock target,
 * or NULL if no lock is active. */
const char *wifi_app_last_bssid(void);
/* Returns whether a BSSID lock is active. */
bool wifi_app_locked(void);
/* Returns the STA IP address string. */
const char *wifi_app_ip(void);
/* Returns the last Wi-Fi error string. */
const char *wifi_app_error(void);
/* Returns the last known STA RSSI in dBm, or 0 if unknown. */
int wifi_app_rssi(void);
/* Disconnects and connects to the given SSID/password. */
void wifi_app_connect(const char *ssid, const char *password);
/* Starts a Wi-Fi network scan. */
void wifi_app_scan_start(void);
/* Returns whether a scan is in progress. */
bool wifi_app_scanning(void);
/* Returns the number of networks found in the last scan. */
int wifi_app_scan_count(void);
/* Returns the scan entry at index, or NULL if out of range. */
const wifi_scan_item_t *wifi_app_scan_item(int index);
