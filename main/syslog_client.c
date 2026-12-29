/* RFC 5424 UDP syslog client (inverter). No TLS/auth. A bounded PSRAM
 * queue (32 x 256 B, drop-oldest) is drained by a dedicated low-priority
 * task (PSRAM stack 6 KiB) using non-blocking sendto() with a 100 ms
 * SO_SNDTIMEO. The worker never blocks polling_task, mqtt_client_service,
 * watchdog_heartbeat_task, or the httpd task: enqueue is non-blocking,
 * delivery waits for Wi-Fi readiness and defers while polling_is_paused().
 * 1.3.2-rc5: on the first ungated loop the worker calls
 * boot_diag_syslog_report() before draining later queued messages, so
 * the boot/panic report is not dropped while waiting for STA IP / AP.
 * Backoff on send/resolve failure: 5 s -> 10 s -> 30 s (capped). */

#include "syslog_client.h"
#include "config.h"
#include "state.h"
#include "mqtt_client_app.h"
#include "boot_diag.h"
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
static uint32_t s_resolve_failed = 0;
static uint32_t s_send_failed = 0;
static uint32_t s_queue_drops = 0;
static uint32_t s_dropped_not_started = 0;
static uint32_t s_dropped_disabled = 0;
static uint32_t s_dropped_queue_full = 0;
static uint32_t s_dropped_no_work_buffers = 0;
static uint32_t s_gated = 0;
static uint32_t s_poll_failures = 0;
static uint32_t s_wifi_disconnects = 0;
static uint32_t s_mqtt_disconnects = 0;
static uint64_t s_last_gated_log_ms = 0;
static bool s_hostname_fallback_warned = false;
static uint32_t s_msg_id = 0; /* Monotonic Msg ID (v1.2.5); incremented under s_queue_mux. */

/* Scratch buffers for syslog_client_log_v(), allocated once in
 * syslog_client_init() (PSRAM, matching the queue allocation) and reused
 * under s_queue_mux. They must not be on the caller task stack: the
 * previous stack-local record[2048] / sd[512] / msg[352] exceeded the
 * ~4 KiB main-task stack and caused a boot-loop stack overflow. */
static char *s_work_msg;      /* SYSLOG_QUEUE_LEN - 160 */
static char *s_work_ts;       /* 32 */
static char *s_work_hostname; /* 32 */
static char *s_work_tag;      /* 32 */
static char *s_work_host;     /* 64 */
static char *s_work_tag_esc;  /* 64 */
static char *s_work_host_esc; /* 128 */
static char *s_work_sd;       /* 512 */
static char *s_work_proc_id;  /* 16 */
static char *s_work_msg_id;   /* 16 */

#define SYSLOG_WORK_TS_SIZE 32
#define SYSLOG_WORK_HOSTNAME_SIZE 32
#define SYSLOG_WORK_TAG_SIZE 32
#define SYSLOG_WORK_HOST_SIZE 64
#define SYSLOG_WORK_TAG_ESC_SIZE 64
#define SYSLOG_WORK_HOST_ESC_SIZE 128
#define SYSLOG_WORK_SD_SIZE 512
#define SYSLOG_WORK_PROC_ID_SIZE 16
#define SYSLOG_WORK_MSG_ID_SIZE 16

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

/* RFC 5424 field 5 hostname: the device identifier (g_state->device_id)
 * when non-empty, preserving UTF-8 bytes; otherwise the MAC-hex fallback.
 * The tag is never used as hostname. Copy under app_state_take_lock()
 * (same pattern as other g_state reads) to avoid races. */
static void syslog_hostname(char *out, size_t cap)
{
    if (cap < 2) return;
    char device_id[32] = {0};
    if (g_state) {
        app_state_take_lock();
        strncpy(device_id, g_state->device_id, sizeof(device_id) - 1);
        device_id[sizeof(device_id) - 1] = '\0';
        app_state_give_lock();
    }
    if (device_id[0]) {
        strncpy(out, device_id, cap - 1);
        out[cap - 1] = '\0';
        return;
    }
    uint8_t mac[6] = {0};
    if (esp_read_mac(mac, ESP_MAC_BASE) == ESP_OK) {
        snprintf(out, cap, "%02x%02x%02x%02x%02x%02x",
                 mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        if (!s_hostname_fallback_warned) {
            s_hostname_fallback_warned = true;
            ESP_LOGW(TAG, "Syslog hostname: device_id empty, using MAC-hex fallback");
            syslog_client_warn("Syslog hostname: device_id empty, using MAC-hex fallback");
        }
        return;
    }
    strncpy(out, "unknown", cap - 1);
    out[cap - 1] = '\0';
    if (!s_hostname_fallback_warned) {
        s_hostname_fallback_warned = true;
        ESP_LOGW(TAG, "Syslog hostname: device_id empty and MAC unreadable, using 'unknown'");
        syslog_client_warn("Syslog hostname: device_id empty and MAC unreadable, using 'unknown'");
    }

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

/* Allocate the syslog_client_log_v() scratch buffers once (PSRAM,
 * MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, matching s_queue). Returns false
 * if any allocation fails; all pointers are reset on failure. The buffers
 * are reused under s_queue_mux, so no stack allocation is made in
 * syslog_client_log_v(). */
static bool syslog_alloc_work_buffers(void)
{
    if (s_work_msg) return true; /* Already allocated. */
    s_work_msg = heap_caps_malloc(SYSLOG_QUEUE_LEN - 160, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_work_ts = heap_caps_malloc(32, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_work_hostname = heap_caps_malloc(32, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_work_tag = heap_caps_malloc(32, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_work_host = heap_caps_malloc(64, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_work_tag_esc = heap_caps_malloc(64, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_work_host_esc = heap_caps_malloc(128, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_work_sd = heap_caps_malloc(512, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_work_proc_id = heap_caps_malloc(16, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_work_msg_id = heap_caps_malloc(16, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_work_msg || !s_work_ts || !s_work_hostname || !s_work_tag ||
        !s_work_host || !s_work_tag_esc || !s_work_host_esc || !s_work_sd ||
        !s_work_proc_id || !s_work_msg_id) {
        if (s_work_msg) heap_caps_free(s_work_msg);
        if (s_work_ts) heap_caps_free(s_work_ts);
        if (s_work_hostname) heap_caps_free(s_work_hostname);
        if (s_work_tag) heap_caps_free(s_work_tag);
        if (s_work_host) heap_caps_free(s_work_host);
        if (s_work_tag_esc) heap_caps_free(s_work_tag_esc);
        if (s_work_host_esc) heap_caps_free(s_work_host_esc);
        if (s_work_sd) heap_caps_free(s_work_sd);
        if (s_work_proc_id) heap_caps_free(s_work_proc_id);
        if (s_work_msg_id) heap_caps_free(s_work_msg_id);
        s_work_msg = NULL; s_work_ts = NULL; s_work_hostname = NULL; s_work_tag = NULL;
        s_work_host = NULL; s_work_tag_esc = NULL; s_work_host_esc = NULL;
        s_work_sd = NULL; s_work_proc_id = NULL; s_work_msg_id = NULL;
        return false;
    }
    return true;
}

/* Largest contiguous free block for a heap cap set. With SPIRAM disabled
 * (CONFIG_SPIRAM unset in sdkconfig.defaults), MALLOC_CAP_SPIRAM reports
 * 0 and every PSRAM allocation fails — the failure signature is
 * free_heap ~= internal DRAM only (~192 KiB) with largest_free_psram == 0,
 * not internal-heap fragmentation. Logging the largest free block
 * distinguishes "SPIRAM not enabled" from "PSRAM fragmented". */
static int syslog_largest_free_caps(int caps)
{
    return (int)heap_caps_get_largest_free_block(caps);
}

void syslog_client_init(void)
{
    syslog_read_config();
    s_queue = heap_caps_malloc(SYSLOG_QUEUE_CAP * sizeof(*s_queue), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_queue) {
        ESP_LOGE(TAG, "PSRAM queue allocation failed (free_heap=%d free_internal=%d largest_free_internal=%d largest_free_psram=%d)",
                  (int)esp_get_free_heap_size(), (int)esp_get_free_internal_heap_size(),
                  syslog_largest_free_caps(MALLOC_CAP_INTERNAL),
                  syslog_largest_free_caps(MALLOC_CAP_SPIRAM));
        return;
    }
    if (!syslog_alloc_work_buffers()) {
        ESP_LOGE(TAG, "PSRAM syslog work-buffer allocation failed (free_heap=%d free_internal=%d largest_free_internal=%d largest_free_psram=%d)",
                  (int)esp_get_free_heap_size(), (int)esp_get_free_internal_heap_size(),
                  syslog_largest_free_caps(MALLOC_CAP_INTERNAL),
                  syslog_largest_free_caps(MALLOC_CAP_SPIRAM));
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
        ESP_LOGE(TAG, "syslog task creation failed: %d (free_heap=%d free_internal=%d largest_free_internal=%d largest_free_psram=%d)",
                  (int)ret, (int)esp_get_free_heap_size(), (int)esp_get_free_internal_heap_size(),
                  syslog_largest_free_caps(MALLOC_CAP_INTERNAL),
                  syslog_largest_free_caps(MALLOC_CAP_SPIRAM));
        s_started = false;
        return;
    }
    char hostname[32] = {0};
    syslog_hostname(hostname, sizeof(hostname));
    ESP_LOGI(TAG, "syslog task started (host=%s port=%d tag=%s level=%d hostname=%s)",
              s_cfg.host, s_cfg.port, s_cfg.tag, s_cfg.level, hostname);
    /* s_started is already true here, so this enqueues via the new INFO helper. */
    syslog_client_info("syslog task started host=%s port=%d tag=%s level=%d hostname=%s",
                       s_cfg.host, s_cfg.port, s_cfg.tag, s_cfg.level, hostname);
}

void syslog_client_update_config(void)
{
    syslog_read_config();
    char hostname[32] = {0};
    syslog_hostname(hostname, sizeof(hostname));
    ESP_LOGI(TAG, "syslog config updated: enabled=%d host=%s port=%d tag=%s level=%d hostname=%s",
             s_cfg.enabled, s_cfg.host, s_cfg.port, s_cfg.tag, s_cfg.level, hostname);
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
    if (!s_started || !s_queue || !fmt) {
        syslog_lock_stats();
        if (!s_started) s_dropped_not_started++;
        else if (!s_queue || !fmt) s_dropped_no_work_buffers++;
        syslog_unlock_stats();
        return;
    }
    if (!s_work_msg || !s_work_ts || !s_work_hostname || !s_work_tag ||
        !s_work_host || !s_work_tag_esc || !s_work_host_esc || !s_work_sd ||
        !s_work_proc_id || !s_work_msg_id) {
        syslog_lock_stats();
        s_dropped_no_work_buffers++;
        syslog_unlock_stats();
        return;
    }
    syslog_lock_cfg();
    int cfg_level = s_cfg.level;
    bool enabled = s_cfg.enabled;
    syslog_unlock_cfg();
    if (!enabled) {
        syslog_lock_stats();
        s_dropped_disabled++;
        s_dropped++;
        syslog_unlock_stats();
        return;
    }
    if (level < cfg_level) return;
    syslog_lock_queue();
    if (s_queue_count == SYSLOG_QUEUE_CAP) {
        /* Drop-oldest: advance head, free one slot, count as dropped. */
        s_queue_head = (s_queue_head + 1) % SYSLOG_QUEUE_CAP;
        if (s_queue_count > 0) s_queue_count--;
        syslog_lock_stats();
        s_dropped++;
        s_queue_drops++;
        s_dropped_queue_full++;
        syslog_unlock_stats();
    }
    if (s_queue_count < SYSLOG_QUEUE_CAP) {
        /* Build the RFC 5424 record at enqueue time, directly into the
         * 256-byte queue entry (SYSLOG_QUEUE_LEN) — no record[2048] and
         * no other stack buffers. Truncation is handled explicitly. */
        vsnprintf(s_work_msg, SYSLOG_QUEUE_LEN - 160, fmt, args);
        /* Diagnostic counters: count poll/Wi-Fi/MQTT failures forwarded via syslog. */
        syslog_lock_stats();
        if (strstr(s_work_msg, "Poll completed") || strstr(s_work_msg, " failed after") || strstr(s_work_msg, "poll chunk")) {
            s_poll_failures++;
        }
        if (strstr(s_work_msg, "STA disconnected")) {
            s_wifi_disconnects++;
        }
        if (strstr(s_work_msg, "MQTT disconnected") || strstr(s_work_msg, "MQTT error")) {
            s_mqtt_disconnects++;
        }
        syslog_unlock_stats();
        syslog_scrub(s_work_msg);
        int port = SYSLOG_DEFAULT_PORT;
        syslog_format_timestamp(s_work_ts, SYSLOG_WORK_TS_SIZE);
        syslog_hostname(s_work_hostname, SYSLOG_WORK_HOSTNAME_SIZE);
        syslog_lock_cfg();
        strncpy(s_work_tag, s_cfg.tag[0] ? s_cfg.tag : SYSLOG_DEFAULT_TAG, SYSLOG_WORK_TAG_SIZE - 1);
        s_work_tag[SYSLOG_WORK_TAG_SIZE - 1] = '\0';
        strncpy(s_work_host, s_cfg.host[0] ? s_cfg.host : SYSLOG_DEFAULT_HOST, SYSLOG_WORK_HOST_SIZE - 1);
        s_work_host[SYSLOG_WORK_HOST_SIZE - 1] = '\0';
        port = (s_cfg.port > 0 && s_cfg.port <= 65535) ? s_cfg.port : SYSLOG_DEFAULT_PORT;
        syslog_unlock_cfg();
        /* v1.2.5: real Proc ID, monotonic Msg ID, and Structured Data. */
        syslog_escape_sd(s_work_tag, s_work_tag_esc, SYSLOG_WORK_TAG_ESC_SIZE);
        syslog_escape_sd(s_work_host, s_work_host_esc, SYSLOG_WORK_HOST_ESC_SIZE);
        snprintf(s_work_sd, SYSLOG_WORK_SD_SIZE,
                 "[syslog@32473 level=\"%s\" tag=\"%s\" host=\"%s\" port=\"%d\"]",
                 syslog_level_name(level), s_work_tag_esc, s_work_host_esc, port);
        syslog_proc_id(s_work_proc_id, SYSLOG_WORK_PROC_ID_SIZE);
        s_msg_id++; /* Increment under s_queue_mux (already held). */
        snprintf(s_work_msg_id, SYSLOG_WORK_MSG_ID_SIZE, "MSG-%06lu", s_msg_id);
        int written = snprintf(s_queue[s_queue_tail], SYSLOG_QUEUE_LEN,
                 "<%d>1 %s %s %s %s %s %s %s", syslog_priority_for_level(level),
                 s_work_ts, s_work_hostname, s_work_tag, s_work_proc_id,
                 s_work_msg_id, s_work_sd, s_work_msg);
        if (written < 0) {
            s_queue[s_queue_tail][0] = '\0';
        } else if (written >= SYSLOG_QUEUE_LEN) {
            /* snprintf already truncated and NUL-terminated; enforce the
             * terminator at the last byte. */
            s_queue[s_queue_tail][SYSLOG_QUEUE_LEN - 1] = '\0';
        }
        s_queue_tail = (s_queue_tail + 1) % SYSLOG_QUEUE_CAP;
        s_queue_count++;
    } else {
        syslog_lock_stats();
        s_dropped++;
        s_queue_drops++;
        s_dropped_queue_full++;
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

void syslog_client_get_stats_ex(syslog_stats_t *out)
{
    if (!out) return;
    syslog_lock_stats();
    out->sent = s_sent;
    out->dropped = s_dropped;
    out->resolve_failed = s_resolve_failed;
    out->send_failed = s_send_failed;
    out->queue_drops = s_queue_drops;
    out->dropped_not_started = s_dropped_not_started;
    out->dropped_disabled = s_dropped_disabled;
    out->dropped_queue_full = s_dropped_queue_full;
    out->dropped_no_work_buffers = s_dropped_no_work_buffers;
    out->gated = s_gated;
    out->poll_failures = s_poll_failures;
    out->wifi_disconnects = s_wifi_disconnects;
    out->mqtt_disconnects = s_mqtt_disconnects;
    syslog_unlock_stats();
    syslog_lock_queue();
    out->queued = (uint32_t)s_queue_count;
    syslog_unlock_queue();
    syslog_client_get_hostname(out->hostname, sizeof(out->hostname));
}

void syslog_client_get_hostname(char *out, size_t cap)
{
    syslog_hostname(out, cap);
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
    int sock = -1;
    uint64_t last_socket_fail_ms = 0;
    int backoff_idx = 0;
    int backoff_delays[] = {5000, 10000, 30000};
    bool boot_report_done = false;
    /* No early exit on !s_started: s_started is set before the task is
     * created, and the task must not return (FreeRTOS "Task should not
     * return"). The loop runs until the task is destroyed at reboot. */
    while (true) {
        if (sock < 0) {
            sock = socket(AF_INET, SOCK_DGRAM, 0);
            if (sock < 0) {
                uint64_t now = esp_timer_get_time() / 1000;
                if (now - last_socket_fail_ms >= 30000 || last_socket_fail_ms == 0) {
                    last_socket_fail_ms = now;
                    ESP_LOGE(TAG, "socket() failed: errno=%d (retrying)", errno);
                    syslog_client_error("socket() failed: errno=%d (retrying)", errno);
                }
                vTaskDelay(1000 / portTICK_PERIOD_MS);
                continue;
            }
            struct timeval timeout = {0, SYSLOG_SEND_TIMEOUT_MS * 1000};
            setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (void *)&timeout, sizeof(timeout));
        }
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
        bool gated_paused = polling_is_paused() || s_paused;
        bool gated_wifi = !mqtt_client_wifi_ready();
        if (gated_paused || gated_wifi) {
            uint64_t now = esp_timer_get_time() / 1000;
            syslog_lock_stats();
            s_gated++;
            bool should_log = now - s_last_gated_log_ms >= 10000 || s_last_gated_log_ms == 0;
            if (should_log) s_last_gated_log_ms = now;
            syslog_unlock_stats();
            if (should_log) {
                uint32_t gated_count;
                syslog_lock_stats();
                gated_count = s_gated;
                syslog_unlock_stats();
                ESP_LOGW(TAG, "syslog gated: paused=%d wifi_ready=%d enabled=%d host=%s port=%d gated=%lu",
                         (int)gated_paused, (int)!gated_wifi, (int)enabled, host, port,
                         (unsigned long)gated_count);
                syslog_client_warn("syslog gated: paused=%d wifi_ready=%d enabled=%d host=%s port=%d gated=%lu",
                                   (int)gated_paused, (int)!gated_wifi, (int)enabled, host, port,
                                   (unsigned long)gated_count);
            }
            vTaskDelay(SYSLOG_POLL_MS / portTICK_PERIOD_MS);
            continue;
        }
        /* 1.3.2-rc5: emit the boot/panic report only after the worker is
         * allowed to send (STA IP or AP fallback). Enqueueing it earlier
         * left those lines at the head of the 32-entry drop-oldest queue,
         * so polling/JK-BMS/health/watchdog logs during the Wi-Fi wait
         * could drop them. Call outside s_queue_mux: the report itself
         * enqueues via syslog_client_* and would deadlock if the mux
         * were held. Idempotent; AP mode is treated as Wi-Fi ready. */
        if (!boot_report_done) {
            boot_report_done = true;
            boot_diag_syslog_report();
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
            ESP_LOGW(TAG, "resolve %s:%d failed (errno=%d) resolve_failed=%lu backoff_idx=%d",
                     host, port, errno, (unsigned long)s_resolve_failed, backoff_idx);
            syslog_lock_stats();
            s_resolve_failed++;
            syslog_unlock_stats();
            /* Keep the entry: re-queue at tail and back off. */
            syslog_lock_queue();
            if (s_queue_count < SYSLOG_QUEUE_CAP) {
                memcpy(s_queue[s_queue_tail], msg, sizeof(msg));
                s_queue_tail = (s_queue_tail + 1) % SYSLOG_QUEUE_CAP;
                s_queue_count++;
            }
            syslog_unlock_queue();
            int next_idx = backoff_idx < 2 ? backoff_idx + 1 : 2;
            ESP_LOGW(TAG, "syslog resolve failure: re-queued entry, backoff %d -> %d (%d ms)",
                     backoff_idx, next_idx, backoff_delays[backoff_idx < 2 ? backoff_idx : 2]);
            syslog_client_warn("syslog resolve failure: re-queued entry, backoff %d -> %d (%d ms)",
                               backoff_idx, next_idx, backoff_delays[backoff_idx < 2 ? backoff_idx : 2]);
            vTaskDelay(backoff_delays[backoff_idx < 2 ? backoff_idx : 2] / portTICK_PERIOD_MS);
            backoff_idx = next_idx;
            continue;
        }
        ssize_t n = sendto(sock, msg, strlen(msg), 0, (const struct sockaddr *)&addr, sizeof(addr));
        if (n > 0) {
            syslog_lock_stats();
            s_sent++;
            syslog_unlock_stats();
            backoff_idx = 0;
        } else {
            ESP_LOGW(TAG, "sendto %s:%d failed: %d (%s) send_failed=%lu dropped=%lu backoff_idx=%d",
                     host, port, errno, strerror(errno), (unsigned long)s_send_failed, (unsigned long)s_dropped, backoff_idx);
            syslog_lock_stats();
            s_send_failed++;
            s_dropped++;
            syslog_unlock_stats();
            int next_idx = backoff_idx < 2 ? backoff_idx + 1 : 2;
            ESP_LOGW(TAG, "syslog send failure: dropping entry, backoff %d -> %d (%d ms)",
                     backoff_idx, next_idx, backoff_delays[backoff_idx < 2 ? backoff_idx : 2]);
            syslog_client_warn("syslog send failure: dropping entry, backoff %d -> %d (%d ms)",
                               backoff_idx, next_idx, backoff_delays[backoff_idx < 2 ? backoff_idx : 2]);
            vTaskDelay(backoff_delays[backoff_idx < 2 ? backoff_idx : 2] / portTICK_PERIOD_MS);
            backoff_idx = next_idx;
        }
    }
    if (sock >= 0) close(sock);
    s_started = false;
}
#endif
