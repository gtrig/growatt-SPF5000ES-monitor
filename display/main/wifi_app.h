#pragma once

#include <stdbool.h>
#include <stdint.h>

#define WIFI_SCAN_MAX 12

typedef struct {
    char ssid[33];
    int rssi;
    bool open;
} wifi_scan_item_t;

void wifi_app_start(void);
bool wifi_app_connected(void);
const char *wifi_app_ip(void);
const char *wifi_app_error(void);
void wifi_app_connect(const char *ssid, const char *password);
void wifi_app_scan_start(void);
bool wifi_app_scanning(void);
int wifi_app_scan_count(void);
const wifi_scan_item_t *wifi_app_scan_item(int index);
