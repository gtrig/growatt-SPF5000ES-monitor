#include "wifi_scan.h"

#include <stdio.h>
#include <string.h>
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "wifi_scan";

static SemaphoreHandle_t s_lock;
static wifi_scan_entry_t s_results[WIFI_SCAN_MAX_APS];
static uint16_t s_count = 0;
static volatile bool s_scanning = false;
static char s_error[64] = {0};

const char *wifi_scan_auth_name(wifi_auth_mode_t authmode)
{
    switch (authmode) {
    case WIFI_AUTH_OPEN: return "Open";
    case WIFI_AUTH_WEP: return "WEP";
    case WIFI_AUTH_WPA_PSK: return "WPA";
    case WIFI_AUTH_WPA2_PSK: return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2";
    case WIFI_AUTH_WPA3_PSK: return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3";
    default: return "Secured";
    }
}

static void wifi_scan_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    if (event_base != WIFI_EVENT || event_id != WIFI_EVENT_SCAN_DONE) {
        return;
    }

    const wifi_event_sta_scan_done_t *done = (const wifi_event_sta_scan_done_t *)event_data;
    uint16_t found = 0;
    wifi_ap_record_t *records = NULL;

    if (!done || done->status == 0) {
        if (esp_wifi_scan_get_ap_num(&found) != ESP_OK) {
            found = 0;
        }
        if (found > 0) {
            records = heap_caps_calloc(found, sizeof(*records), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            uint16_t got = found;
            if (!records) {
                esp_wifi_clear_ap_list();
                found = 0;
            } else if (esp_wifi_scan_get_ap_records(&got, records) != ESP_OK) {
                esp_wifi_clear_ap_list();
                found = 0;
            } else {
                found = got;
            }
        } else {
            esp_wifi_clear_ap_list();
        }
    } else {
        esp_wifi_clear_ap_list();
        found = 0;
    }

    if (s_lock) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
    s_count = 0;
    for (uint16_t i = 0; i < found; i++) {
        wifi_scan_entry_t entry;
        memset(&entry, 0, sizeof(entry));
        strncpy(entry.ssid, (const char *)records[i].ssid, sizeof(entry.ssid) - 1);
        snprintf(entry.bssid, sizeof(entry.bssid), "%02x:%02x:%02x:%02x:%02x:%02x",
                 records[i].bssid[0], records[i].bssid[1], records[i].bssid[2],
                 records[i].bssid[3], records[i].bssid[4], records[i].bssid[5]);
        entry.rssi = records[i].rssi;
        entry.channel = records[i].primary;
        entry.authmode = records[i].authmode;

        if (s_count < WIFI_SCAN_MAX_APS) {
            s_results[s_count++] = entry;
        } else {
            uint16_t weakest = 0;
            for (uint16_t k = 1; k < s_count; k++) {
                if (s_results[k].rssi < s_results[weakest].rssi) {
                    weakest = k;
                }
            }
            if (entry.rssi > s_results[weakest].rssi) {
                s_results[weakest] = entry;
            }
        }
    }
    for (uint16_t i = 0; i < s_count; i++) {
        for (uint16_t j = i + 1; j < s_count; j++) {
            if (s_results[j].rssi > s_results[i].rssi) {
                wifi_scan_entry_t tmp = s_results[i];
                s_results[i] = s_results[j];
                s_results[j] = tmp;
            }
        }
    }
    heap_caps_free(records);
    s_scanning = false;
    if (done && done->status != 0) {
        snprintf(s_error, sizeof(s_error), "Scan failed");
    } else if (s_count == 0) {
        snprintf(s_error, sizeof(s_error), "No networks found");
    } else {
        s_error[0] = '\0';
    }
    if (s_lock) {
        xSemaphoreGive(s_lock);
    }
    ESP_LOGI(TAG, "Scan finished: %u networks", (unsigned)s_count);
}

void wifi_scan_init(void)
{
    if (!s_lock) {
        s_lock = xSemaphoreCreateMutex();
    }
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, WIFI_EVENT_SCAN_DONE, wifi_scan_event_handler, NULL, NULL));
}

static bool sta_is_connected(void)
{
    wifi_ap_record_t ap = {0};
    return esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
}

static esp_err_t wifi_scan_ensure_sta(void)
{
    wifi_mode_t mode = WIFI_MODE_NULL;
    esp_err_t err = esp_wifi_get_mode(&mode);
    if (err != ESP_OK) {
        return err;
    }
    if (mode == WIFI_MODE_STA) {
        return ESP_OK;
    }
    if (!esp_netif_get_handle_from_ifkey("WIFI_STA_DEF")) {
        if (!esp_netif_create_default_wifi_sta()) {
            return ESP_FAIL;
        }
    }
    if (mode != WIFI_MODE_APSTA) {
        /* SoftAP scan needs a station interface. Keep the AP up for the dashboard. */
        esp_err_t err = esp_wifi_set_mode(WIFI_MODE_APSTA);
        if (err != ESP_OK) {
            return err;
        }
    }
    if (!sta_is_connected()) {
        /* Do not auto-join a previously stored network while listing APs. */
        wifi_config_t empty = {0};
        (void)esp_wifi_set_config(WIFI_IF_STA, &empty);
    }
    return ESP_OK;
}

esp_err_t wifi_scan_start(void)
{
    if (s_scanning) {
        return ESP_OK;
    }
    esp_err_t err = wifi_scan_ensure_sta();
    if (err != ESP_OK) {
        snprintf(s_error, sizeof(s_error), "Could not start scan");
        ESP_LOGE(TAG, "STA enable failed: %s", esp_err_to_name(err));
        return err;
    }

    wifi_scan_config_t scan_config = {
        .ssid = NULL,
        .bssid = NULL,
        .channel = 0,
        .show_hidden = true,
        .scan_type = WIFI_SCAN_TYPE_ACTIVE,
    };
    if (s_lock) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
    s_scanning = true;
    s_error[0] = '\0';
    if (s_lock) {
        xSemaphoreGive(s_lock);
    }

    err = esp_wifi_scan_start(&scan_config, false);
    if (err != ESP_OK) {
        s_scanning = false;
        snprintf(s_error, sizeof(s_error), "Scan failed");
        ESP_LOGE(TAG, "esp_wifi_scan_start failed: %s", esp_err_to_name(err));
    } else {
        ESP_LOGI(TAG, "Wi-Fi scan started");
    }
    return err;
}

bool wifi_scan_is_running(void)
{
    return s_scanning;
}

const char *wifi_scan_last_error(void)
{
    return s_error;
}

uint16_t wifi_scan_get_results(wifi_scan_entry_t *out, uint16_t max_count)
{
    if (!out || max_count == 0) {
        return 0;
    }
    if (s_lock) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
    uint16_t n = s_count < max_count ? s_count : max_count;
    memcpy(out, s_results, n * sizeof(wifi_scan_entry_t));
    if (s_lock) {
        xSemaphoreGive(s_lock);
    }
    return n;
}
