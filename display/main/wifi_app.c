/* Wi-Fi STA: connect/reconnect, scan results, SNTP synchronisation. */

#include "wifi_app.h"
#include "settings.h"
#include "syslog_client.h"
#include "ota_http.h"

#include <stdio.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include <stdlib.h>
#include <time.h>

static const char *TAG = "wifi";
static EventGroupHandle_t s_events;
static bool s_connected;
/* 1.3.1-rc6: true while esp_wifi_connect() is associating. Guards duplicate
 * do_connect() calls (STA_START + wifi_app_start direct connect, or a
 * delayed reconnect timer firing while association is still in progress)
 * which previously caused ESP_ERR_WIFI_STATE set_config failures and
 * connect churn on a strong RSSI link. Cleared on STA_CONNECTED /
 * STA_DISCONNECTED / GOT_IP. */
static bool s_connecting;
static bool s_scanning;
static char s_ip[16];
static char s_error[64];
static wifi_scan_item_t s_scan[WIFI_SCAN_MAX];
static wifi_ap_record_t s_records[WIFI_SCAN_MAX];
static int s_scan_count;
static bool s_sntp_started;
static int8_t s_last_rssi;
/* 1.3.1-rc1: throttle STA reconnect attempts. Rapid disconnect/reconnect
 * storms (weak RSSI: ping RTT 9-117 ms vs 9-30 ms on inverters) flood
 * esp_wifi_connect() and keep the IP flapping, which starves HTTP even
 * though the Wi-Fi driver is up. A 2 s minimum gap between reconnects
 * preserves STA-only behaviour (no AP fallback) while dampening storms.
 * The first disconnect still reconnects immediately. */
/* 1.3.1-rc3: UINT64_MAX sentinel — the first STA_START / disconnect is
 * exempt from the 2 s throttle (initialising to 0 throttled the first
 * attempt within 2 s of boot).
 * 1.3.1-rc4: root cause of the rc3 deadlock was that STA_START's
 * try_reconnect() set s_last_reconnect_ms, so a STA_DISCONNECTED
 * within 2 s (auth/assoc failure, reason 4, rssi -74) was throttled and
 * never retried — no further STA_START / STA_DISCONNECTED events and
 * wifi_connected stayed 0. The first disconnect since the last
 * successful connection is now exempt, and throttled disconnects arm a
 * 2 s delayed-retry timer instead of deadlocking. */
#define RECONNECT_THROTTLE_MS 2000
static uint64_t s_last_reconnect_ms = UINT64_MAX;
static int s_reconnect_attempts = 0;
static bool s_first_disconnect_exempt = true;
static esp_timer_handle_t s_reconnect_timer = NULL;
/* 1.3.1-rc5: BSSID lock. Two APs share SSID "NukeSolutions" on ch5
 * (98:03:8e:49:3b:66, rssi ~-78) and ch10 (9a:25:4a:ec:e0:90, rssi ~-69).
 * Fast scan picks the strongest at association, then drops with
 * reason=4 (DISASSOC_DUE_TO_INACTIVITY) on a weak/marginal link and
 * flaps between APs (ARP DELAY/INCOMPLETE, ping loss, HTTP timeout/
 * refused). Locking the last good BSSID (best RSSI seen on GOT_IP)
 * stops roaming to a weaker AP and stabilises the MAC/ARP. The lock
 * lives in RAM and is also persisted in NVS settings (wifi_bssid /
 * wifi_channel) on GOT_IP, restored on boot, and cleared on
 * NO_AP_FOUND / RSSI-threshold (3 tries) or AUTH_FAIL/HANDSHAKE
 * failure (wrong password for that AP) or on an explicit join. */
static uint8_t s_last_good_bssid[6] = {0};
static uint8_t s_last_good_channel = 0;
static int8_t s_last_good_rssi = -127;
static bool s_last_good_valid = false;
static int s_locked_attempts = 0; /* NO_AP_FOUND / RSSI-threshold count while locked */
static char s_last_bssid_str[18] = {0};

/* Build a wifi_config_t from settings. Locked: bssid_set=1 with the
 * last good BSSID/channel. Unlocked: SSID/password only. Both use
 * WIFI_ALL_CHANNEL_SCAN + failure_retry_cnt=3 (retry the best AP
 * 3 times before moving to the next) and sort by signal. When a
 * password is present, threshold.rssi=-85 refuses weaker APs during
 * scan (they cause reason=4 inactivity drops). */
static void build_sta_config(wifi_config_t *sta, bool locked)
{
    memset(sta, 0, sizeof(*sta));
    display_settings_t *set = settings_get();
    strncpy((char *)sta->sta.ssid, set->wifi_ssid, sizeof(sta->sta.ssid) - 1);
    sta->sta.ssid[sizeof(sta->sta.ssid) - 1] = '\0';
    strncpy((char *)sta->sta.password, set->wifi_pass, sizeof(sta->sta.password) - 1);
    sta->sta.password[sizeof(sta->sta.password) - 1] = '\0';
    sta->sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    sta->sta.failure_retry_cnt = 3;
    sta->sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    if (set->wifi_pass[0]) {
        sta->sta.threshold.rssi = -85;
        sta->sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    }
    if (locked && s_last_good_valid) {
        memcpy(sta->sta.bssid, s_last_good_bssid, sizeof(s_last_good_bssid));
        sta->sta.bssid_set = true;
        sta->sta.channel = s_last_good_channel ? s_last_good_channel : 0;
    }
    ESP_LOGI(TAG, "build_sta_config: locked=%d ssid=%s bssid_set=%d channel=%d rssi_threshold=%d scan=%d retries=%d sort=%d",
              (int)locked, (char *)sta->sta.ssid, (int)sta->sta.bssid_set,
              (int)sta->sta.channel, (int)sta->sta.threshold.rssi,
              (int)sta->sta.scan_method, (int)sta->sta.failure_retry_cnt,
              (int)sta->sta.sort_method);
}

/* Apply the current (locked or unlocked) config and connect. Returns
 * ESP_OK on success. Logs locked vs unlocked so serial captures show
 * which AP the driver was told to use. */

static esp_err_t do_connect(bool locked)
{
    if (s_connecting) {
        ESP_LOGW(TAG, "STA do_connect skipped: already connecting (locked=%d)", (int)locked);
        syslog_client_warn("STA do_connect skipped: already connecting (locked=%d)", (int)locked);
        return ESP_ERR_INVALID_STATE;
    }
    s_connecting = true;
    wifi_config_t sta = {0};
    build_sta_config(&sta, locked);
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &sta);
    if (err != ESP_OK) {
        s_connecting = false;
        ESP_LOGW(TAG, "STA set_config failed: %s (locked=%d)", esp_err_to_name(err), (int)locked);
        syslog_client_warn("STA set_config failed: %s (locked=%d)", esp_err_to_name(err), (int)locked);
        return err;
    }
    if (locked) {
        ESP_LOGI(TAG, "STA locked connect: bssid=%s channel=%d rssi=%d (last good)",
                 s_last_bssid_str, (int)s_last_good_channel, (int)s_last_good_rssi);
        syslog_client_info("STA locked connect: bssid=%s channel=%d rssi=%d (last good)",
                           s_last_bssid_str, (int)s_last_good_channel, (int)s_last_good_rssi);
    } else {
        ESP_LOGI(TAG, "STA unlocked connect: ssid=%s (all-channel scan, 3 retries)",
                 (char *)sta.sta.ssid);
        syslog_client_info("STA unlocked connect: ssid=%s (all-channel scan, 3 retries)",
                           (char *)sta.sta.ssid);
    }
    return esp_wifi_connect();
}

static void clear_last_good(void)
{
    s_last_good_valid = false;
    s_last_good_channel = 0;
    s_last_good_rssi = -127;
    s_locked_attempts = 0;
    memset(s_last_good_bssid, 0, sizeof(s_last_good_bssid));
    s_last_bssid_str[0] = '\0';
    /* 1.3.1-rc6: persist the clear (settings_clear_wifi_lock bypasses
     * settings_save()'s preserve-stored fallback, unlike a plain struct
     * clear which a later unrelated save would resurrect). */
    settings_clear_wifi_lock();
}

static uint64_t now_ms_u64(void)
{
    return (uint64_t)(esp_timer_get_time() / 1000);
}

static bool try_reconnect(void)
{
    uint64_t now = now_ms_u64();
    if (s_last_reconnect_ms != UINT64_MAX && now - s_last_reconnect_ms < RECONNECT_THROTTLE_MS) {
        ESP_LOGW(TAG, "STA reconnect throttled (last %llu ms ago, attempts=%d)",
                 (unsigned long long)(now - s_last_reconnect_ms), s_reconnect_attempts);
        syslog_client_warn("STA reconnect throttled (last %llu ms ago, attempts=%d)",
                            (unsigned long long)(now - s_last_reconnect_ms), s_reconnect_attempts);
        return false;
    }
    s_last_reconnect_ms = now;
    s_reconnect_attempts++;
    ESP_LOGI(TAG, "STA reconnect allowed: last_reconnect=%llu attempts=%d", (unsigned long long)now, s_reconnect_attempts);
    return true;
}

/* 1.3.1-rc4: the first STA_DISCONNECTED since the last successful
 * connection (STA_CONNECTED / GOT_IP) is exempt from the 2 s throttle.
 * This prevents a disconnect within 2 s of STA_START / a connect attempt
 * (auth/assoc failure, reason 4) from deadlocking the device. */
static bool try_reconnect_first_disconnect(void)
{
    if (s_first_disconnect_exempt) {
        s_first_disconnect_exempt = false;
        if (try_reconnect()) return true;
        /* First disconnect arrived within 2 s of a previous attempt:
         * still exempt (attempt now), not a deadlock. */
        s_last_reconnect_ms = now_ms_u64();
        s_reconnect_attempts++;
        return true;
    }
    return try_reconnect();
}

static void reconnect_timer_cb(void *arg)
{
    (void)arg;
    if (!settings_get()->wifi_ssid[0]) return;
    if (s_connecting) {
        ESP_LOGI(TAG, "STA reconnect timer: already connecting, skipping");
        syslog_client_info("STA reconnect timer: already connecting, skipping");
        return;
    }
    if (s_connected) {
        ESP_LOGI(TAG, "STA reconnect timer: already connected, skipping");
        syslog_client_info("STA reconnect timer: already connected, skipping");
        return;
    }
    if (try_reconnect()) {
        ESP_LOGW(TAG, "STA reconnect attempt %d (delayed timer after throttle)", s_reconnect_attempts);
        syslog_client_warn("STA reconnect attempt %d (delayed timer after throttle)", s_reconnect_attempts);
        do_connect(s_last_good_valid);
    } else {
        uint64_t elapsed = now_ms_u64() - s_last_reconnect_ms;
        uint64_t delay = elapsed < RECONNECT_THROTTLE_MS ? RECONNECT_THROTTLE_MS - elapsed : RECONNECT_THROTTLE_MS;
        if (s_reconnect_timer) esp_timer_start_once(s_reconnect_timer, delay * 1000);
    }
}

static void schedule_delayed_reconnect(void)
{
    if (!s_reconnect_timer) {
        esp_timer_create_args_t args = {
            .callback = reconnect_timer_cb,
            .arg = NULL,
            .dispatch_method = ESP_TIMER_TASK,
            .name = "sta_reconnect",
            .skip_unhandled_events = false,
        };
        esp_err_t create_err = esp_timer_create(&args, &s_reconnect_timer);
        if (create_err != ESP_OK) {
            ESP_LOGW(TAG, "STA reconnect timer creation failed: %s", esp_err_to_name(create_err));
            syslog_client_warn("STA reconnect timer creation failed: %s", esp_err_to_name(create_err));
            return;
        }
    }
    uint64_t elapsed = s_last_reconnect_ms != UINT64_MAX ? now_ms_u64() - s_last_reconnect_ms : 0;
    uint64_t delay = elapsed < RECONNECT_THROTTLE_MS ? RECONNECT_THROTTLE_MS - elapsed : RECONNECT_THROTTLE_MS;
    esp_err_t err = esp_timer_start_once(s_reconnect_timer, delay * 1000);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "STA reconnect timer start failed: %s", esp_err_to_name(err));
        syslog_client_warn("STA reconnect timer start failed: %s", esp_err_to_name(err));
    }
}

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
    /* 1.3.1-rc5: record the last good BSSID/channel only if this RSSI
     * beats the current best (or no lock yet) — a weak first AP must
     * not lock the device to it. Persist the lock in settings so a
     * reboot restores it; the RAM copy is authoritative for reconnects. */
    if (ap.rssi > s_last_good_rssi || !s_last_good_valid) {
        memcpy(s_last_good_bssid, ap.bssid, sizeof(ap.bssid));
        s_last_good_channel = (uint8_t)ap.primary;
        s_last_good_rssi = ap.rssi;
        s_last_good_valid = true;
        s_locked_attempts = 0;
        strncpy(s_last_bssid_str, bssid, sizeof(s_last_bssid_str) - 1);
        s_last_bssid_str[sizeof(s_last_bssid_str) - 1] = '\0';
        display_settings_t *set = settings_get();
        if (set) {
            settings_take_lock();
            strncpy(set->wifi_bssid, bssid, sizeof(set->wifi_bssid) - 1);
            set->wifi_bssid[sizeof(set->wifi_bssid) - 1] = '\0';
            set->wifi_channel = (int)ap.primary;
            settings_give_lock();
            /* 1.3.1-rc6 (rc5 bug): rc5 updated only the RAM lock + settings
             * struct without settings_save(), so every reboot restored
             * locked=0 (log: "STA direct connect attempt 1 ... locked=0" on
             * both rc5 boots, lock only re-created after GOT_IP). Persist
             * now so wifi_app_start() restores the lock on the next boot. */
            settings_save();
        }
        ESP_LOGI(TAG, "STA lock updated: bssid=%s channel=%d rssi=%d dBm",
                 bssid, (int)ap.primary, (int)ap.rssi);
        syslog_client_info("STA lock updated: bssid=%s channel=%d rssi=%d dBm",
                           bssid, (int)ap.primary, (int)ap.rssi);
    }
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
    /* 1.3.1-rc2: esp_wifi_connect() is async and returns immediately; it
     * does not block the event-loop task or starve httpd. The 2 s
     * try_reconnect() throttle is the only rate limiter. STA-only, no AP
     * fallback (see wifi_app_start / STA_DISCONNECTED handling). */
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (settings_get()->wifi_ssid[0]) {
            if (try_reconnect()) {
                ESP_LOGW(TAG, "STA reconnect attempt %d (STA_START)", s_reconnect_attempts);
                syslog_client_warn("STA reconnect attempt %d (STA_START)", s_reconnect_attempts);
                do_connect(s_last_good_valid);
            } else {
                schedule_delayed_reconnect();
            }
        }
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED) {
        s_connecting = false;
        s_first_disconnect_exempt = true;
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
        /* 1.3.1-rc8: heap diagnostic on disconnect — serial only. A drop
         * in largest_free_internal (<6144) starves the MQTT worker and
         * the Wi-Fi null-data allocation; the log makes the ~90 s
         * degradation diagnosable without feeding the syslog queue. */
        ESP_LOGW(TAG, "STA disconnected: reason=%d rssi=%d ssid=%s bssid=%s free_internal=%d largest_free_internal=%d free_heap=%d",
                 disc ? (int)disc->reason : 0xff, (int)rssi, ssid, bssid,
                 (int)esp_get_free_internal_heap_size(),
                 (int)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                 (int)esp_get_free_heap_size());
        syslog_client_warn("STA disconnected: reason=%d rssi=%d ssid=%s bssid=%s",
                           disc ? (int)disc->reason : 0xff, (int)rssi, ssid, bssid);
        s_connecting = false;
        s_connected = false;
        s_ip[0] = '\0';
        /* 1.3.1-rc5: reason-aware lock handling. 201/212 (NO_AP_FOUND /
         * RSSI threshold) while locked means the locked AP is gone —
         * after 3 such attempts, clear the lock and fall back to an
         * unlocked scan. 202/204 (AUTH_FAIL / HANDSHAKE_TIMEOUT) means
         * the password is wrong for this AP — clear the lock so the
         * next attempt scans all APs. Reason 4 (inactivity) keeps the
         * lock: it is the marginal-RSSI drop the lock is meant to fix. */
        uint8_t reason = disc ? disc->reason : 0xff;
        if (reason == 201 || reason == 212) {
            if (s_last_good_valid && ++s_locked_attempts >= 3) {
                ESP_LOGW(TAG, "STA locked BSSID %s unreachable (reason=%d, %d attempts) — clearing lock",
                         s_last_bssid_str, (int)reason, s_locked_attempts);
                syslog_client_warn("STA locked BSSID %s unreachable (reason=%d, %d attempts) — clearing lock",
                                   s_last_bssid_str, (int)reason, s_locked_attempts);
                clear_last_good();
            }
        } else if (reason == 202 || reason == 204) {
            ESP_LOGW(TAG, "STA auth/handshake failure (reason=%d) — clearing BSSID lock", (int)reason);
            syslog_client_warn("STA auth/handshake failure (reason=%d) — clearing BSSID lock", (int)reason);
            clear_last_good();
        }
        if (settings_get()->wifi_ssid[0] && !s_connected) {
            strncpy(s_error, "Wi-Fi disconnected, retrying", sizeof(s_error) - 1);
            bool first_exempt = s_first_disconnect_exempt;
            if (try_reconnect_first_disconnect()) {
                ESP_LOGW(TAG, "STA reconnect attempt %d reason=%d rssi=%d ssid=%s bssid=%s first_disconnect_exempt=%d locked=%d",
                         s_reconnect_attempts, disc ? (int)disc->reason : 0xff, (int)rssi, ssid, bssid, (int)first_exempt, (int)s_last_good_valid);
                syslog_client_warn("STA reconnect attempt %d reason=%d rssi=%d ssid=%s bssid=%s first_disconnect_exempt=%d locked=%d",
                                    s_reconnect_attempts, disc ? (int)disc->reason : 0xff, (int)rssi, ssid, bssid, (int)first_exempt, (int)s_last_good_valid);
                do_connect(s_last_good_valid);
            } else {
                /* Throttled (second+ disconnect): arm delayed retry
                 * instead of deadlocking; try_reconnect() in the timer
                 * callback will succeed after the 2 s window. */
                ESP_LOGW(TAG, "STA reconnect throttled, scheduling delayed retry reason=%d rssi=%d ssid=%s bssid=%s first_disconnect_exempt=%d attempts=%d",
                         disc ? (int)disc->reason : 0xff, (int)rssi, ssid, bssid, (int)first_exempt, s_reconnect_attempts);
                syslog_client_warn("STA reconnect throttled, scheduling delayed retry reason=%d rssi=%d ssid=%s bssid=%s first_disconnect_exempt=%d attempts=%d",
                                    disc ? (int)disc->reason : 0xff, (int)rssi, ssid, bssid, (int)first_exempt, s_reconnect_attempts);
                schedule_delayed_reconnect();
            }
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
        s_connecting = false;
        s_connected = true;
        s_first_disconnect_exempt = true;
        s_error[0] = '\0';
        ESP_LOGI(TAG, "STA IP %s", s_ip);
        syslog_client_info("STA IP %s", s_ip);
        log_connected_ap_info();
        /* 1.3.1-rc5: if the httpd listener failed to start at boot,
         * retry it now that Wi-Fi is up (ota_http_start_if_needed is a
         * no-op if the server is already running or an OTA upload is
         * in flight). This fixes a lost listener after reconnects. */
        ota_http_start_if_needed();
        start_sntp();
    }
}

/* Initialises netif, event loop, Wi-Fi STA and connects if configured. */
void wifi_app_start(void)
{
    ESP_LOGI(TAG, "wifi_app_start: free_internal=%d largest_free_internal=%d free_heap=%d", (int)esp_get_free_internal_heap_size(), (int)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), (int)esp_get_free_heap_size());
    s_events = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi, NULL));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    /* 1.3.1-rc9: do not set PS here (pre-start); the driver resets PS on
     * esp_wifi_start(). Set WIFI_PS_NONE after start (see below): rc8
     * MIN_MODEM still produced `wifi:m f null` clusters at 44-48 s / 87-91 s
     * when largest_free_internal fell below ~112 (upstream IDFGH-14817 /
     * IDFGH-11615). Mains-powered display: PS saving is irrelevant. */
    esp_err_t txpower_err = esp_wifi_set_max_tx_power(80);
    if (txpower_err != ESP_OK) {
        ESP_LOGW(TAG, "esp_wifi_set_max_tx_power(80) failed: %s", esp_err_to_name(txpower_err));
        syslog_client_warn("esp_wifi_set_max_tx_power(80) failed: %s", esp_err_to_name(txpower_err));
    } else {
        ESP_LOGI(TAG, "STA max TX power set to 20 dBm");
        syslog_client_info("STA max TX power set to 20 dBm");
    }
    /* 1.3.1-rc4: reset throttle state for a fresh boot so the first
     * attempt is never throttled, and arm the delayed-retry timer. */
    s_last_reconnect_ms = UINT64_MAX;
    s_reconnect_attempts = 0;
    s_first_disconnect_exempt = true;
    if (s_reconnect_timer) {
        esp_timer_delete(s_reconnect_timer);
        s_reconnect_timer = NULL;
    }
    display_settings_t *set = settings_get();
    /* 1.3.1-rc5: restore the persisted BSSID/channel lock from NVS so
     * the first connect after a reboot can use the last good AP
     * instead of re-scanning. Only restore when a BSSID was stored. */
    if (set->wifi_bssid[0]) {
        /* Parse "xx:xx:xx:xx:xx:xx" (17 chars) into 6 bytes. */
        bool ok = false;
        uint8_t parsed[6] = {0};
        if (strlen(set->wifi_bssid) == 17) {
            ok = true;
            for (int i = 0; i < 6; i++) {
                char octet[3] = {0};
                memcpy(octet, &set->wifi_bssid[i * 3], 2);
                octet[2] = '\0';
                char *end = NULL;
                long v = strtol(octet, &end, 16);
                if (end == octet || *end != '\0') ok = false;
                else parsed[i] = (uint8_t)v;
            }
        }
        if (ok) {
            memcpy(s_last_good_bssid, parsed, sizeof(s_last_good_bssid));
            s_last_good_channel = (uint8_t)(set->wifi_channel > 0 ? set->wifi_channel : 0);
            s_last_good_rssi = -127; /* unknown until GOT_IP; first good connect updates it */
            s_last_good_valid = true;
            s_locked_attempts = 0;
            strncpy(s_last_bssid_str, set->wifi_bssid, sizeof(s_last_bssid_str) - 1);
            s_last_bssid_str[sizeof(s_last_bssid_str) - 1] = '\0';
            ESP_LOGI(TAG, "STA restored BSSID lock: bssid=%s channel=%d (from NVS)",
                     set->wifi_bssid, set->wifi_channel);
            syslog_client_info("STA restored BSSID lock: bssid=%s channel=%d (from NVS)",
                               set->wifi_bssid, set->wifi_channel);
        }
    }
    if (set->wifi_ssid[0]) {
        /* Use build_sta_config (all-channel scan, 3 retries, signal
         * sort, threshold) instead of a bare ssid/password config. */
        wifi_config_t sta = {0};
        build_sta_config(&sta, s_last_good_valid);
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));
    }
    ESP_ERROR_CHECK(esp_wifi_start());
    /* 1.3.1-rc9: set power-save to NONE after start. rc8 MIN_MODEM still
     * produced `wifi:m f null` clusters at 44-48 s / 87-91 s (null-data
     * allocation failures when largest_free_internal < ~112). The pre-start
     * PS_NONE setting is reset by esp_wifi_start(), so set it after start.
     * Mains-powered display: PS saving is irrelevant; NONE removes the
     * null-data allocation path and TX-queue buffering causing ENOSPC. */
    {
        esp_err_t ps_err = esp_wifi_set_ps(WIFI_PS_NONE);
        wifi_ps_type_t ps_mode = WIFI_PS_MIN_MODEM;
        if (esp_wifi_get_ps(&ps_mode) != ESP_OK) ps_mode = WIFI_PS_MIN_MODEM;
        ESP_LOGI(TAG, "STA power-save set to %d (result=%s, effective=%d)",
                 (int)WIFI_PS_NONE, esp_err_to_name(ps_err), (int)ps_mode);
        syslog_client_info("STA power-save set to NONE (result=%s, effective=%d)",
                           esp_err_to_name(ps_err), (int)ps_mode);
    }
    /* 1.3.1-rc4: connect directly after esp_wifi_start(), not only on
     * WIFI_EVENT_STA_START. A single STA_START throttle could previously
     * stall the first attempt until the first disconnect (which was then
     * itself throttled). Mark this as attempt 1 so the STA_START handler
     * does not duplicate it. */
    if (set->wifi_ssid[0]) {
        s_last_reconnect_ms = now_ms_u64();
        s_reconnect_attempts++;
        ESP_LOGI(TAG, "STA direct connect attempt %d (wifi_app_start, bypassing STA_START throttle) ssid=%s locked=%d",
                 s_reconnect_attempts, set->wifi_ssid, (int)s_last_good_valid);
        syslog_client_info("STA direct connect attempt %d (wifi_app_start, bypassing STA_START throttle) ssid=%s locked=%d",
                           s_reconnect_attempts, set->wifi_ssid, (int)s_last_good_valid);
        do_connect(s_last_good_valid);
    }
}

/* Returns whether Wi-Fi STA is connected. */
bool wifi_app_connected(void) { return s_connected; }
/* Returns the STA IP address string. */
const char *wifi_app_ip(void) { return s_ip; }
/* Returns the last Wi-Fi error string. */
const char *wifi_app_error(void) { return s_error; }
/* Returns the last known STA RSSI in dBm, or 0 if unknown. */
int wifi_app_rssi(void) { return s_last_rssi; }
/* Returns the last good BSSID string, or NULL if no lock is active. */
const char *wifi_app_last_bssid(void)
{
    return s_last_good_valid && s_last_bssid_str[0] ? s_last_bssid_str : NULL;
}
/* Returns whether a BSSID lock is active. */
bool wifi_app_locked(void) { return s_last_good_valid; }

/* Disconnects and connects to the given SSID/password. An explicit
 * join clears any stale BSSID lock (the new SSID may be on a
 * different AP), resets the first-disconnect exemption, and uses
 * build_sta_config (all-channel scan, 3 retries) so the best AP
 * is picked. */
void wifi_app_connect(const char *ssid, const char *password)
{
    ESP_LOGI(TAG, "wifi_app_connect: ssid=%s password_present=%d locked=%d free_internal=%d largest_free_internal=%d", ssid ? ssid : "(none)", (int)(password && password[0] != '\0'), (int)s_last_good_valid, (int)esp_get_free_internal_heap_size(), (int)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    display_settings_t *set = settings_get();
    if (set) {
        settings_take_lock();
        strncpy(set->wifi_ssid, ssid ? ssid : "", sizeof(set->wifi_ssid) - 1);
        set->wifi_ssid[sizeof(set->wifi_ssid) - 1] = '\0';
        strncpy(set->wifi_pass, password ? password : "", sizeof(set->wifi_pass) - 1);
        set->wifi_pass[sizeof(set->wifi_pass) - 1] = '\0';
        set->wifi_bssid[0] = '\0';
        set->wifi_channel = 0;
        settings_give_lock();
    }
    clear_last_good();
    s_connecting = false;
    s_connected = false;
    s_first_disconnect_exempt = true;
    strncpy(s_error, "Joining Wi-Fi", sizeof(s_error) - 1);
    s_error[sizeof(s_error) - 1] = '\0';
    esp_wifi_disconnect();
    do_connect(false);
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
