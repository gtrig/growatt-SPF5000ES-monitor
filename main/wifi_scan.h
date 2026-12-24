#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "esp_wifi.h"

#define WIFI_SCAN_MAX_APS 20

typedef struct {
    char ssid[33];
    char bssid[18];
    int8_t rssi;
    uint8_t channel;
    wifi_auth_mode_t authmode;
} wifi_scan_entry_t;

void wifi_scan_init(void);
esp_err_t wifi_scan_start(void);
bool wifi_scan_is_running(void);
const char *wifi_scan_last_error(void);
uint16_t wifi_scan_get_results(wifi_scan_entry_t *out, uint16_t max_count);
const char *wifi_scan_auth_name(wifi_auth_mode_t authmode);
