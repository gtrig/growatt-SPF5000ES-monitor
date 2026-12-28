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
static int8_t s_last_rssi;

/* Log the connected AP's RSSI (and SSID/BSSID/channel) via
 * esp_wifi_sta_get_ap_info(). Called on IP_EVENT_STA_GOT_IP: the
 * WIFI_EVENT_STA_CONNECTED event carries no RSSI, so the RSSI is
 * only observable after association + DHCP. */
static void log_connected_ap_info(void)
{
    wifi_ap_record_t ap = {0};
    if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK) {
        ESP_LOGW(TAG, "STA ap_info unavailable (rssi unknown)");
        syslog_client_warn("STA ap_info unavailable (rssi unknown)");
        return;
    }
    s_last_rssi = ap.rssi;
    char ssid[33] = {0};
    if (ap.ssid[0]) {
        strncpy(ssid, (char *)ap.ssid, sizeof(ssid) - 1);
        ssid[sizeof(ssid) - 1] = '\0';
    }
    char bssid[18] = {0};
    snprintf(bssid, sizeof(bssid), "%02x:%02x:%02x:%02x:%02x:%02x",
             ap.bssid[0], ap.bssid[1], ap.bssid[2], ap.bssid[3], ap.bssid[4], ap.bssid[5]);
    ESP_LOGI(TAG, "STA connected: ssid=%s bssid=%s channel=%d rssi=%d dBm",
             ssid, bssid, (int)ap.primary, (int)ap.rssi);
    syslog_client_info("STA connected: ssid=%s bssid=%s channel=%d rssi=%d dBm",
                       ssid, bssid, (int)ap.primary, (int)ap.rssi);
}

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
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED) {
        /* No RSSI in the STA_CONNECTED event; log the association, then
         * log RSSI from esp_wifi_sta_get_ap_info() on GOT_IP. */
        wifi_event_sta_connected_t *conn = data;
        ESP_LOGI(TAG, "STA connected event: channel=%d aid=%d",
                 conn ? (int)conn->channel : 0, conn ? (int)conn->aid : 0);
        syslog_client_info("STA connected event: channel=%d aid=%d",
                           conn ? (int)conn->channel : 0, conn ? (int)conn->aid : 0);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_event_sta_disconnected_t *disc = data;
        int8_t rssi = disc ? disc->rssi : 0;
        if (disc) s_last_rssi = disc->rssi;
        char ssid[33] = {0};
        if (disc && disc->ssid_len > 0 && disc->ssid_len < sizeof(ssid)) {
            memcpy(ssid, disc->ssid, disc->ssid_len);
            ssid[disc->ssid_len] = '\0';
        }
        char bssid[18] = {0};
        if (disc) {
            snprintf(bssid, sizeof(bssid), "%02x:%02x:%02x:%02x:%02x:%02x",
                     disc->bssid[0], disc->bssid[1], disc->bssid[2], disc->bssid[3],
                     disc->bssid[4], disc->bssid[5]);
        }
        ESP_LOGW(TAG, "STA disconnected: reason=%d rssi=%d ssid=%s bssid=%s",
                 disc ? (int)disc->reason : 0xff, (int)rssi, ssid, bssid);
        syslog_client_warn("STA disconnected: reason=%d rssi=%d ssid=%s bssid=%s",
                           disc ? (int)disc->reason : 0xff, (int)rssi, ssid, bssid);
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
        log_connected_ap_info();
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
/* Returns the last known STA RSSI in dBm, or 0 if unknown. */
int wifi_app_rssi(void) { return s_last_rssi; }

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
