/* RFC 5424 UDP syslog client (inverter). No TLS/auth. A bounded PSRAM
 * queue (32 x 256 B, drop-oldest) is drained by a dedicated low-priority
 * task (PSRAM stack 6 KiB) using non-blocking sendto() with a 100 ms
 * SO_SNDTIMEO. The worker never blocks polling_task, mqtt_client_service,
 * watchdog_heartbeat_task, or the httpd task: enqueue is non-blocking,
 * delivery waits for Wi-Fi readiness and defers while polling_is_paused().
 * Backoff on send/resolve failure: 5 s -> 10 s -> 30 s (capped). */

#include "syslog_client.h"
#include "config.h"
#include "state.h"
#include "mqtt_client_app.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <time.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <lwip/netdb.h>
#include <errno.h>

static const char *TAG = "syslog";

#define SYSLOG_QUEUE_CAP 32
#define SYSLOG_QUEUE_LEN 256
#define SYSLOG_TASK_STACK 6144
#define SYSLOG_TASK_PRIORITY 2
#define SYSLOG_POLL_MS 100
#define SYSLOG_SEND_TIMEOUT_MS 100

static syslog_config_t s_cfg;
static bool s_paused;
static volatile bool s_started;
static portMUX_TYPE s_cfg_mux = portMUX_INITIALIZER_UNLOCKED;
static portMUX_TYPE s_queue_mux = portMUX_INITIALIZER_UNLOCKED;
static portMUX_TYPE s_stats_mux = portMUX_INITIALIZER_UNLOCKED;
static char (*s_queue)[SYSLOG_QUEUE_LEN];
static int s_queue_head = 0;
static int s_queue_tail = 0;
static int s_queue_count = 0;
static uint32_t s_sent = 0;
static uint32_t s_dropped = 0;
static uint32_t s_msg_id = 0; /* Monotonic Msg ID (v1.2.5); incremented under s_queue_mux. */

#if !SYSLOG_ENABLED
/* Compile-time disabled: all entry points are no-ops. */
void syslog_client_init(void) { s_cfg.enabled = false; }
void syslog_client_update_config(void) { }
void syslog_client_pause(bool paused) { (void)paused; }
bool syslog_client_is_paused(void) { return true; }
void syslog_client_log(int level, const char *fmt, ...) { (void)level; (void)fmt; }
void syslog_client_debug(const char *fmt, ...) { (void)fmt; }
void syslog_client_info(const char *fmt, ...) { (void)fmt; }
void syslog_client_warn(const char *fmt, ...) { (void)fmt; }
void syslog_client_error(const char *fmt, ...) { (void)fmt; }
void syslog_client_get_config(syslog_config_t *out) { if (out) memset(out, 0, sizeof(*out)); }
void syslog_client_get_stats(uint32_t *sent, uint32_t *dropped, uint32_t *queued) {
    if (sent) *sent = 0; if (dropped) *dropped = 0; if (queued) *queued = 0;
}
bool syslog_client_enabled(void) { return false; }
#else

static void syslog_lock_cfg(void) { portENTER_CRITICAL(&s_cfg_mux); }
static void syslog_unlock_cfg(void) { portEXIT_CRITICAL(&s_cfg_mux); }
static void syslog_lock_queue(void) { portENTER_CRITICAL(&s_queue_mux); }
static void syslog_unlock_queue(void) { portEXIT_CRITICAL(&s_queue_mux); }
static void syslog_lock_stats(void) { portENTER_CRITICAL(&s_stats_mux); }
static void syslog_unlock_stats(void) { portEXIT_CRITICAL(&s_stats_mux); }

static void syslog_scrub(char *msg)
{
    /* Defence in depth: redact "password=/passwd=/pin=/token=" values and
     * the insecure default password. Callers must not pass secrets; this
     * only catches accidental leaks, not arbitrary payloads.
     *
     * A key is only redacted when it is immediately followed by '=' (so a
     * "pin" substring inside a value such as "HomePinNet" or "MyPinDevice",
     * or "SOC=100%", does not trigger redaction). The search advances
     * monotonically past the redacted value (val_end) and never rescans
     * from the start of the message, so a single occurrence cannot loop
     * forever. A bounded iteration cap is a final safety net. */
    const char *keys[] = {"password", "passwd", "pin", "token"};
    for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
        const char *key = keys[k];
        size_t key_len = strlen(key);
        char *search = msg;
        int iterations = 0;
        while (*search && iterations < 32) {
            char *found = NULL;
            for (char *i = search; i + key_len <= msg + strlen(msg); i++) {
                if (strncasecmp(i, key, key_len) == 0) { found = i; break; }
            }
            if (!found) break;
            if (*(found + key_len) != '=') {
                /* Substring occurrence not a field: skip past it. */
                search = found + key_len;
                iterations++;
                continue;
            }
            char *val_start = found + key_len + 1;
            char *val_end = val_start;
            while (*val_end && *val_end != ' ' && *val_end != ',' && *val_end != ';' && *val_end != '<') val_end++;
            if (val_start == val_end) {
                /* Empty value: advance past this occurrence and continue. */
                search = val_end;
                iterations++;
                continue;
            }
            size_t len = (size_t)(val_end - val_start);
            char *red = "[REDACTED]";
            size_t red_len = strlen(red);
            if (red_len <= len) {
                memcpy(val_start, red, red_len);
                memset(val_start + red_len, ' ', len - red_len);
            }
            /* Advance monotonically past the value regardless of whether it
             * was redacted (red_len > len) or not. */
            if (val_end <= search) break;
            search = val_end;
            iterations++;
        }
    }
    /* Default password: bounded, advance past each hit. */
    char *search = msg;
    int iterations = 0;
    while (*search && iterations < 8) {
        char *hit = strstr(search, "test1234");
        if (!hit) break;
        size_t len = strlen("test1234");
        char *red = "[REDACTED]";
        if (strlen(red) <= len) {
            memcpy(hit, red, strlen(red));
            memset(hit + strlen(red), ' ', len - strlen(red));
        }
        search = hit + len;
        iterations++;
    }
}

static void syslog_format_timestamp(char *out, size_t cap)
{
    time_t now = time(NULL);
    if (now >= 1700000000) {
        struct tm t;
        gmtime_r(&now, &t);
        strftime(out, cap, "%Y-%m-%dT%H:%M:%SZ", &t);
    } else {
        /* Fallback: esp_timer monotonic time mapped onto the epoch
         * (SNTP may not be synced yet). */
        uint64_t us = esp_timer_get_time();
        uint64_t secs = us / 1000000u;
        time_t secs_t = (time_t)secs;
        struct tm t;
        gmtime_r(&secs_t, &t);
        strftime(out, cap, "%Y-%m-%dT%H:%M:%SZ", &t);
    }
}

static void syslog_hostname(char *out, size_t cap)
{
    uint8_t mac[6] = {0};
    if (esp_read_mac(mac, ESP_MAC_BASE) == ESP_OK) {
        snprintf(out, cap, "%02x%02x%02x%02x%02x%02x",
                 mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        return;
    }
    syslog_lock_cfg();
    const char *tag = s_cfg.tag[0] ? s_cfg.tag : SYSLOG_DEFAULT_TAG;
    strncpy(out, tag, cap - 1);
    syslog_unlock_cfg();
    out[cap - 1] = '\0';
}

static void syslog_read_config(void)
{
    syslog_lock_cfg();
    s_cfg.enabled = false;
    s_cfg.port = SYSLOG_DEFAULT_PORT;
    s_cfg.level = SYSLOG_DEFAULT_LEVEL;
    strncpy(s_cfg.host, SYSLOG_DEFAULT_HOST, sizeof(s_cfg.host) - 1);
    s_cfg.host[sizeof(s_cfg.host) - 1] = '\0';
    strncpy(s_cfg.tag, SYSLOG_DEFAULT_TAG, sizeof(s_cfg.tag) - 1);
    s_cfg.tag[sizeof(s_cfg.tag) - 1] = '\0';
    if (g_state) {
        app_state_take_lock();
        s_cfg.enabled = g_state->syslog_enabled;
        if (g_state->syslog_host[0]) {
            strncpy(s_cfg.host, g_state->syslog_host, sizeof(s_cfg.host) - 1);
            s_cfg.host[sizeof(s_cfg.host) - 1] = '\0';
        }
        if (g_state->syslog_port > 0 && g_state->syslog_port <= 65535) s_cfg.port = g_state->syslog_port;
        if (g_state->syslog_tag[0]) {
            strncpy(s_cfg.tag, g_state->syslog_tag, sizeof(s_cfg.tag) - 1);
            s_cfg.tag[sizeof(s_cfg.tag) - 1] = '\0';
        }
        if (g_state->syslog_level >= 0 && g_state->syslog_level <= 3) s_cfg.level = g_state->syslog_level;
        app_state_give_lock();
    }
    syslog_unlock_cfg();
}

static void syslog_task(void *arg);

void syslog_client_init(void)
{
    syslog_read_config();
    s_queue = heap_caps_malloc(SYSLOG_QUEUE_CAP * sizeof(*s_queue), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_queue) {
        ESP_LOGE(TAG, "PSRAM queue allocation failed (free_heap=%d free_internal=%d)",
                  (int)esp_get_free_heap_size(), (int)esp_get_free_internal_heap_size());
        return;
    }
    if (!s_cfg.enabled) {
        ESP_LOGI(TAG, "syslog disabled (runtime flag off)");
        return;
    }
    /* Set s_started before creating the task: the new task's first loop
     * iteration must not see s_started == false and exit immediately
     * (FreeRTOS "Task should not return"). Enqueue already checks
     * s_started, so setting it early is safe. */
    s_started = true;
    BaseType_t ret = xTaskCreateWithCaps(syslog_task, "syslog", SYSLOG_TASK_STACK, NULL,
                                          SYSLOG_TASK_PRIORITY, NULL,
                                          MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (ret != pdPASS) {
        ESP_LOGE(TAG, "syslog task creation failed: %d", (int)ret);
        s_started = false;
        return;
    }
    ESP_LOGI(TAG, "syslog task started (host=%s port=%d tag=%s level=%d)",
              s_cfg.host, s_cfg.port, s_cfg.tag, s_cfg.level);
    /* s_started is already true here, so this enqueues via the new INFO helper. */
    syslog_client_info("syslog task started host=%s port=%d tag=%s level=%d",
                       s_cfg.host, s_cfg.port, s_cfg.tag, s_cfg.level);
}

void syslog_client_update_config(void)
{
    syslog_read_config();
    ESP_LOGI(TAG, "syslog config updated: enabled=%d host=%s port=%d tag=%s level=%d",
             s_cfg.enabled, s_cfg.host, s_cfg.port, s_cfg.tag, s_cfg.level);
}

void syslog_client_pause(bool paused) { s_paused = paused; }
bool syslog_client_is_paused(void) { return s_paused; }

/* RFC 5424 priority = facility * 8 + severity (facility 1).
 * Map the internal level to the correct severity: DEBUG -> 7, INFO -> 6,
 * WARN -> 4, ERROR -> 3. Unknown levels default to WARN (4). */
static int syslog_priority_for_level(int level)
{
    switch (level) {
        case SYSLOG_LEVEL_DEBUG: return (1 << 3) + 7;  /* <15>1 */
        case SYSLOG_LEVEL_INFO:  return (1 << 3) + 6;  /* <14>1 */
        case SYSLOG_LEVEL_WARN:  return (1 << 3) + 4;  /* <12>1 */
        case SYSLOG_LEVEL_ERROR: return (1 << 3) + 3;  /* <11>1 */
        default:                 return (1 << 3) + 4;  /* <12>1 */
    }
}

/* Human-readable level name for the v1.2.5 Structured Data element. */
static const char *syslog_level_name(int level)
{
    switch (level) {
        case SYSLOG_LEVEL_DEBUG: return "debug";
        case SYSLOG_LEVEL_INFO:  return "info";
        case SYSLOG_LEVEL_WARN:  return "warn";
        case SYSLOG_LEVEL_ERROR: return "error";
        default:                 return "warn";
    }
}

/* Stable Proc ID (v1.2.5): last two MAC bytes as 4 hex digits, e.g. "d34e".
 * Enqueue runs in caller tasks, so xTaskGetID() is not a stable device
 * identifier; fall back to "0000" if the MAC cannot be read. Never "-". */
static void syslog_proc_id(char *out, size_t cap)
{
    uint8_t mac[6] = {0};
    if (esp_read_mac(mac, ESP_MAC_BASE) == ESP_OK) {
        snprintf(out, cap, "%02x%02x", mac[4], mac[5]);
        return;
    }
    strncpy(out, "0000", cap - 1);
    out[cap - 1] = '\0';
}

/* Escape a Structured Data value per RFC 5424: \ -> \\, " -> \", ] -> \] .
 * Truncates to cap - 1 and always NUL-terminates. */
static void syslog_escape_sd(const char *src, char *dst, size_t cap)
{
    size_t out_len = 0;
    if (cap < 1) return;
    dst[0] = '\0';
    if (!src) return;
    for (const char *p = src; *p && out_len + 1 < cap; p++) {
        if (*p == '\\') {
            if (out_len + 1 < cap - 1) { dst[out_len++] = '\\'; dst[out_len++] = '\\'; }
        } else if (*p == '"') {
            if (out_len + 1 < cap - 1) { dst[out_len++] = '\\'; dst[out_len++] = '"'; }
        } else if (*p == ']') {
            if (out_len + 1 < cap - 1) { dst[out_len++] = '\\'; dst[out_len++] = ']'; }
        } else {
            dst[out_len++] = *p;
        }
    }
    dst[out_len] = '\0';
}

static void syslog_client_log_v(int level, const char *fmt, va_list args)
{
    if (!s_started || !s_queue || !fmt) return;
    char msg[SYSLOG_QUEUE_LEN - 160];
    vsnprintf(msg, sizeof(msg), fmt, args);
    syslog_scrub(msg);
    syslog_lock_cfg();
    int cfg_level = s_cfg.level;
    bool enabled = s_cfg.enabled;
    syslog_unlock_cfg();
    if (!enabled || level < cfg_level) return;
    syslog_lock_queue();
    if (s_queue_count == SYSLOG_QUEUE_CAP) {
        /* Drop-oldest: advance head, free one slot, count as dropped. */
        s_queue_head = (s_queue_head + 1) % SYSLOG_QUEUE_CAP;
        if (s_queue_count > 0) s_queue_count--;
        syslog_lock_stats();
        s_dropped++;
        syslog_unlock_stats();
    }
    if (s_queue_count < SYSLOG_QUEUE_CAP) {
        /* Build the RFC 5424 record at enqueue time. */
        char ts[32];
        char hostname[32];
        char tag[32];
        char host[64];
        int port = SYSLOG_DEFAULT_PORT;
        char tag_esc[64];
        char host_esc[128];
        char sd[192];
        char proc_id[16];
        char msg_id[16];
        syslog_format_timestamp(ts, sizeof(ts));
        syslog_hostname(hostname, sizeof(hostname));
        syslog_lock_cfg();
        strncpy(tag, s_cfg.tag[0] ? s_cfg.tag : SYSLOG_DEFAULT_TAG, sizeof(tag) - 1);
        tag[sizeof(tag) - 1] = '\0';
        strncpy(host, s_cfg.host[0] ? s_cfg.host : SYSLOG_DEFAULT_HOST, sizeof(host) - 1);
        host[sizeof(host) - 1] = '\0';
        port = (s_cfg.port > 0 && s_cfg.port <= 65535) ? s_cfg.port : SYSLOG_DEFAULT_PORT;
        syslog_unlock_cfg();
        /* v1.2.5: real Proc ID, monotonic Msg ID, and Structured Data. */
        syslog_escape_sd(tag, tag_esc, sizeof(tag_esc));
        syslog_escape_sd(host, host_esc, sizeof(host_esc));
        snprintf(sd, sizeof(sd),
                 "[syslog@32473 level=\"%s\" tag=\"%s\" host=\"%s\" port=\"%d\"]",
                 syslog_level_name(level), tag_esc, host_esc, port);
        syslog_proc_id(proc_id, sizeof(proc_id));
        s_msg_id++; /* Increment under s_queue_mux (already held). */
        snprintf(msg_id, sizeof(msg_id), "MSG-%06u", s_msg_id);
        snprintf(s_queue[s_queue_tail], SYSLOG_QUEUE_LEN,
                 "<%d>1 %s %s %s %s %s %s %s", syslog_priority_for_level(level),
                 ts, hostname, tag, proc_id, msg_id, sd, msg);
        s_queue_tail = (s_queue_tail + 1) % SYSLOG_QUEUE_CAP;
        s_queue_count++;
    } else {
        syslog_lock_stats();
        s_dropped++;
        syslog_unlock_stats();
    }
    syslog_unlock_queue();
}

void syslog_client_log(int level, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    syslog_client_log_v(level, fmt, args);
    va_end(args);
}
void syslog_client_debug(const char *fmt, ...)
{
    va_list args; va_start(args, fmt); syslog_client_log_v(SYSLOG_LEVEL_DEBUG, fmt, args); va_end(args);
}
void syslog_client_info(const char *fmt, ...)
{
    va_list args; va_start(args, fmt); syslog_client_log_v(SYSLOG_LEVEL_INFO, fmt, args); va_end(args);
}
void syslog_client_warn(const char *fmt, ...)
{
    va_list args; va_start(args, fmt); syslog_client_log_v(SYSLOG_LEVEL_WARN, fmt, args); va_end(args);
}
void syslog_client_error(const char *fmt, ...)
{
    va_list args; va_start(args, fmt); syslog_client_log_v(SYSLOG_LEVEL_ERROR, fmt, args); va_end(args);
}

void syslog_client_get_config(syslog_config_t *out)
{
    if (!out) return;
    syslog_lock_cfg();
    *out = s_cfg;
    syslog_unlock_cfg();
}
void syslog_client_get_stats(uint32_t *sent, uint32_t *dropped, uint32_t *queued)
{
    syslog_lock_stats();
    uint32_t s = s_sent, d = s_dropped;
    syslog_unlock_stats();
    syslog_lock_queue();
    int q = s_queue_count;
    syslog_unlock_queue();
    if (sent) *sent = s;
    if (dropped) *dropped = d;
    if (queued) *queued = (uint32_t)q;
}
bool syslog_client_enabled(void)
{
    syslog_lock_cfg();
    bool e = s_cfg.enabled && s_started;
    syslog_unlock_cfg();
    return e;
}

static bool syslog_resolve(const char *host, int port, struct sockaddr_in *addr)
{
    memset(addr, 0, sizeof(*addr));
    addr->sin_family = AF_INET;
    addr->sin_port = htons((uint16_t)port);
    uint32_t ip = inet_addr(host);
    if (ip != 0 || strcmp(host, "0.0.0.0") == 0) {
        addr->sin_addr.s_addr = ip;
        return true;
    }
    struct hostent *he = gethostbyname(host);
    if (!he) return false;
    addr->sin_addr.s_addr = *(uint32_t *)he->h_addr_list[0];
    return true;
}

static void syslog_task(void *arg)
{
    (void)arg;
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        ESP_LOGE(TAG, "socket() failed: %d", errno);
        return;
    }
    struct timeval timeout = {0, SYSLOG_SEND_TIMEOUT_MS * 1000};
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (void *)&timeout, sizeof(timeout));
    int backoff_idx = 0;
    int backoff_delays[] = {5000, 10000, 30000};
    /* No early exit on !s_started: s_started is set before the task is
     * created, and the task must not return (FreeRTOS "Task should not
     * return"). The loop runs until the task is destroyed at reboot. */
    while (true) {
        syslog_lock_cfg();
        bool enabled = s_cfg.enabled;
        char host[64];
        int port = s_cfg.port;
        strncpy(host, s_cfg.host, sizeof(host) - 1);
        host[sizeof(host) - 1] = '\0';
        syslog_unlock_cfg();
        if (!enabled || !host[0] || port <= 0) {
            vTaskDelay(SYSLOG_POLL_MS / portTICK_PERIOD_MS);
            continue;
        }
        if (polling_is_paused() || s_paused || !mqtt_client_wifi_ready()) {
            vTaskDelay(SYSLOG_POLL_MS / portTICK_PERIOD_MS);
            continue;
        }
        syslog_lock_queue();
        if (s_queue_count == 0) {
            syslog_unlock_queue();
            vTaskDelay(SYSLOG_POLL_MS / portTICK_PERIOD_MS);
            continue;
        }
        char msg[SYSLOG_QUEUE_LEN];
        memcpy(msg, s_queue[s_queue_head], sizeof(msg));
        s_queue_head = (s_queue_head + 1) % SYSLOG_QUEUE_CAP;
        s_queue_count--;
        syslog_unlock_queue();
        struct sockaddr_in addr;
        if (!syslog_resolve(host, port, &addr)) {
            ESP_LOGW(TAG, "resolve %s:%d failed (errno=%d)", host, port, errno);
            /* Keep the entry: re-queue at tail and back off. */
            syslog_lock_queue();
            if (s_queue_count < SYSLOG_QUEUE_CAP) {
                memcpy(s_queue[s_queue_tail], msg, sizeof(msg));
                s_queue_tail = (s_queue_tail + 1) % SYSLOG_QUEUE_CAP;
                s_queue_count++;
            }
            syslog_unlock_queue();
            vTaskDelay(backoff_delays[backoff_idx < 2 ? backoff_idx : 2] / portTICK_PERIOD_MS);
            if (backoff_idx < 2) backoff_idx++;
            continue;
        }
        ssize_t n = sendto(sock, msg, strlen(msg), 0, (const struct sockaddr *)&addr, sizeof(addr));
        if (n > 0) {
            syslog_lock_stats();
            s_sent++;
            syslog_unlock_stats();
            backoff_idx = 0;
        } else {
            ESP_LOGW(TAG, "sendto %s:%d failed: %d (%s)", host, port, errno, strerror(errno));
            syslog_lock_stats();
            s_dropped++;
            syslog_unlock_stats();
            vTaskDelay(backoff_delays[backoff_idx < 2 ? backoff_idx : 2] / portTICK_PERIOD_MS);
            if (backoff_idx < 2) backoff_idx++;
        }
    }
    close(sock);
    s_started = false;
}
#endif
