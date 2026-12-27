/* Wi-Fi STA: connect/reconnect, scan results, SNTP synchronisation. */

#include "wifi_app.h"
#include "settings.h"
#include "syslog_client.h"

#include <stdio.h>
#include <string.h>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include <stdlib.h>
#include <time.h>

static const char *TAG = "wifi";
static EventGroupHandle_t s_events;
static bool s_connected;
static bool s_scanning;
static char s_ip[16];
static char s_error[64];
static wifi_scan_item_t s_scan[WIFI_SCAN_MAX];
static wifi_ap_record_t s_records[WIFI_SCAN_MAX];
static int s_scan_count;
static bool s_sntp_started;

/* Starts SNTP synchronisation once (sets TZ and fetches pool.ntp.org). */
static void start_sntp(void)
{
    if (s_sntp_started) return;
    setenv("TZ", "EET-2EEST,M3.5.0/3,M10.5.0/4", 1);
    tzset();
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_err_t err = esp_netif_sntp_init(&config);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SNTP start failed: %s", esp_err_to_name(err));
        syslog_client_warn("SNTP start failed: %s", esp_err_to_name(err));
        return;
    }
    s_sntp_started = true;
    ESP_LOGI(TAG, "SNTP started");
    syslog_client_info("SNTP started");
}

/* Wi-Fi/IP event handler: connect/reconnect, handle scans, record IP and start SNTP. */
static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (settings_get()->wifi_ssid[0]) esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_connected = false;
        s_ip[0] = '\0';
        if (settings_get()->wifi_ssid[0]) {
            strncpy(s_error, "Wi-Fi disconnected, retrying", sizeof(s_error) - 1);
            esp_wifi_connect();
        }
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_SCAN_DONE) {
        const wifi_event_sta_scan_done_t *done = data;
        uint16_t found = 0;
        memset(s_records, 0, sizeof(s_records));
        s_scan_count = 0;
        if (done && done->status != 0) {
            strncpy(s_error, "Wi-Fi scan failed", sizeof(s_error) - 1);
            esp_wifi_clear_ap_list();
        } else if (esp_wifi_scan_get_ap_num(&found) == ESP_OK) {
            uint16_t n = found > WIFI_SCAN_MAX ? WIFI_SCAN_MAX : found;
            if (n > 0 && esp_wifi_scan_get_ap_records(&n, s_records) == ESP_OK) {
                for (int i = 0; i < n; i++) {
                    if (!s_records[i].ssid[0]) continue;
                    strncpy(s_scan[s_scan_count].ssid, (char *)s_records[i].ssid, sizeof(s_scan[s_scan_count].ssid) - 1);
                    s_scan[s_scan_count].ssid[sizeof(s_scan[s_scan_count].ssid) - 1] = '\0';
                    s_scan[s_scan_count].rssi = s_records[i].rssi;
                    s_scan[s_scan_count].open = s_records[i].authmode == WIFI_AUTH_OPEN;
                    s_scan_count++;
                }
            } else {
                esp_wifi_clear_ap_list();
            }
            ESP_LOGI(TAG, "scan found %d networks", s_scan_count);
            syslog_client_info("Wi-Fi scan found %d networks", s_scan_count);
            if (s_scan_count == 0) strncpy(s_error, "No networks found", sizeof(s_error) - 1);
            else s_error[0] = '\0';
        }
        s_scanning = false;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&event->ip_info.ip));
        s_connected = true;
        s_error[0] = '\0';
        ESP_LOGI(TAG, "STA IP %s", s_ip);
        syslog_client_info("STA IP %s", s_ip);
        start_sntp();
    }
}

/* Initialises netif, event loop, Wi-Fi STA and connects if configured. */
void wifi_app_start(void)
{
    s_events = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi, NULL));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    display_settings_t *set = settings_get();
    if (set->wifi_ssid[0]) {
        wifi_config_t sta = {0};
        strncpy((char *)sta.sta.ssid, set->wifi_ssid, sizeof(sta.sta.ssid) - 1);
        strncpy((char *)sta.sta.password, set->wifi_pass, sizeof(sta.sta.password) - 1);
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));
    }
    ESP_ERROR_CHECK(esp_wifi_start());
}

/* Returns whether Wi-Fi STA is connected. */
bool wifi_app_connected(void) { return s_connected; }
/* Returns the STA IP address string. */
const char *wifi_app_ip(void) { return s_ip; }
/* Returns the last Wi-Fi error string. */
const char *wifi_app_error(void) { return s_error; }

/* Disconnects and connects to the given SSID/password. */
void wifi_app_connect(const char *ssid, const char *password)
{
    wifi_config_t sta = {0};
    strncpy((char *)sta.sta.ssid, ssid ? ssid : "", sizeof(sta.sta.ssid) - 1);
    strncpy((char *)sta.sta.password, password ? password : "", sizeof(sta.sta.password) - 1);
    strncpy(s_error, "Joining Wi-Fi", sizeof(s_error) - 1);
    esp_wifi_disconnect();
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));
    esp_wifi_connect();
}

/* Starts a Wi-Fi network scan. */
void wifi_app_scan_start(void)
{
    if (s_scanning) return;
    s_scanning = true;
    s_scan_count = 0;
    wifi_scan_config_t scan = { .show_hidden = false };
    esp_err_t err = esp_wifi_scan_start(&scan, false);
    if (err != ESP_OK) {
        s_scanning = false;
        strncpy(s_error, "Wi-Fi scan failed", sizeof(s_error) - 1);
        ESP_LOGW(TAG, "scan start failed: %s", esp_err_to_name(err));
        syslog_client_warn("Wi-Fi scan start failed: %s", esp_err_to_name(err));
    } else {
        ESP_LOGI(TAG, "scan started");
        syslog_client_info("Wi-Fi scan started");
    }
}

/* Returns whether a scan is in progress. */
bool wifi_app_scanning(void) { return s_scanning; }
/* Returns the number of networks found in the last scan. */
int wifi_app_scan_count(void) { return s_scan_count; }
/* Returns the scan entry at index, or NULL if out of range. */
const wifi_scan_item_t *wifi_app_scan_item(int index)
{
    if (index < 0 || index >= s_scan_count) return NULL;
    return &s_scan[index];
}
