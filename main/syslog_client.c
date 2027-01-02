/* RFC 5424 UDP syslog client (inverter). No TLS/auth. A bounded PSRAM
 * queue (32 entries, drop-oldest) is drained by a dedicated low-priority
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

#if !SYSLOG_ENABLED
/* Compile-time disabled: all entry points are no-ops. */
void syslog_client_init(void) { }
void syslog_client_update_config(void) { }
void syslog_client_pause(bool paused) { (void)paused; }
bool syslog_client_is_paused(void) { return true; }
void syslog_client_log(int level, const char *fmt, ...) { (void)level; (void)fmt; }
void syslog_client_debug(const char *fmt, ...) { (void)fmt; }
void syslog_client_info(const char *fmt, ...) { (void)fmt; }
void syslog_client_warn(const char *fmt, ...) { (void)fmt; }
void syslog_client_error(const char *fmt, ...) { (void)fmt; }
void syslog_client_device_info(const char *fmt, ...) { (void)fmt; }
void syslog_client_device_warn(const char *fmt, ...) { (void)fmt; }
void syslog_client_device_error(const char *fmt, ...) { (void)fmt; }
void syslog_client_get_config(syslog_config_t *out) { if (out) memset(out, 0, sizeof(*out)); }
void syslog_client_get_stats(uint32_t *sent, uint32_t *dropped, uint32_t *queued) {
    if (sent) *sent = 0;
    if (dropped) *dropped = 0;
    if (queued) *queued = 0;
}
void syslog_client_get_stats_ex(syslog_stats_t *out) { if (out) memset(out, 0, sizeof(*out)); }
void syslog_client_get_hostname(char *out, size_t cap) { if (out && cap) out[0] = '\0'; }
bool syslog_client_enabled(void) { return false; }
#else

static const char *TAG = "syslog";

#define SYSLOG_QUEUE_CAP 32
#define SYSLOG_RECORD_LEN 288
#define SYSLOG_MSG_LEN (SYSLOG_RECORD_LEN - 192)
#define SYSLOG_TASK_STACK 6144
#define SYSLOG_TASK_PRIORITY 2
#define SYSLOG_POLL_MS 100
#define SYSLOG_SEND_TIMEOUT_MS 100

typedef struct {
    time_t timestamp;
    uint32_t msg_id;
    int level;
    syslog_channel_t channel;
    syslog_config_t cfg;
    char msg[SYSLOG_MSG_LEN];
} syslog_entry_t;

/* Only the worker uses this PSRAM scratch. Producers may already hold
 * the app-state mutex, so they must never look up the hostname. */
typedef struct {
    syslog_entry_t entry;
    char record[SYSLOG_RECORD_LEN];
    char ts[32];
    char hostname[32];
    char tag_esc[64];
    char host_esc[128];
    char sd[512];
    char proc_id[16];
    char msg_id[16];
} syslog_work_t;

/* One short critical section at a time, for scalar updates and fixed-size
 * copies only. Never wait, format, or log with this spinlock held. */
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static void syslog_lock(void) { portENTER_CRITICAL(&s_mux); }
static void syslog_unlock(void) { portEXIT_CRITICAL(&s_mux); }

static syslog_config_t s_cfg;
static bool s_paused;
static bool s_started;
static syslog_entry_t *s_queue;
static syslog_work_t *s_work;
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
static uint32_t s_msg_id = 0;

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

static time_t syslog_timestamp(void)
{
    time_t now = time(NULL);
    /* Before SNTP sync, map monotonic time onto the epoch. */
    return now >= 1700000000 ? now : (time_t)(esp_timer_get_time() / 1000000);
}

/* RFC 5424 field 5 hostname: the device identifier (g_state->device_id)
 * when non-empty, preserving UTF-8 bytes; otherwise the MAC-hex fallback.
 * The tag is never used as hostname. Copy under app_state_take_lock()
 * (same pattern as other g_state reads) to avoid races. */
static void syslog_hostname(char *out, size_t cap)
{
    if (cap < 2) return;
    char device_id[sizeof(g_state->device_id)] = {0};
    if (g_state) {
        app_state_take_lock();
        memcpy(device_id, g_state->device_id, sizeof(device_id) - 1);
        app_state_give_lock();
    }
    if (device_id[0]) {
        strncpy(out, device_id, cap - 1);
        out[cap - 1] = '\0';
        return;
    }
    uint8_t mac[6] = {0};
    syslog_lock();
    bool warn = !s_hostname_fallback_warned;
    s_hostname_fallback_warned = true;
    syslog_unlock();
    if (esp_read_mac(mac, ESP_MAC_BASE) == ESP_OK) {
        snprintf(out, cap, "%02x%02x%02x%02x%02x%02x",
                 mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        if (warn) {
            ESP_LOGW(TAG, "Syslog hostname: device_id empty, using MAC-hex fallback");
            syslog_client_warn("Syslog hostname: device_id empty, using MAC-hex fallback");
        }
        return;
    }
    strncpy(out, "unknown", cap - 1);
    out[cap - 1] = '\0';
    if (warn) {
        ESP_LOGW(TAG, "Syslog hostname: device_id empty and MAC unreadable, using 'unknown'");
        syslog_client_warn("Syslog hostname: device_id empty and MAC unreadable, using 'unknown'");
    }

}

static void syslog_read_config(syslog_config_t *cfg)
{
    *cfg = (syslog_config_t){
        .host = SYSLOG_DEFAULT_HOST,
        .port = SYSLOG_DEFAULT_PORT,
        .tag = SYSLOG_DEFAULT_TAG,
        .level = SYSLOG_DEFAULT_LEVEL,
        .debug_enabled = SYSLOG_DEFAULT_DEBUG_ENABLED,
        .device_enabled = SYSLOG_DEFAULT_DEVICE_ENABLED,
        .device_level = SYSLOG_DEFAULT_DEVICE_LEVEL,
    };
    if (g_state) {
        app_state_take_lock();
        cfg->enabled = g_state->syslog_enabled;
        if (g_state->syslog_host[0]) {
            memcpy(cfg->host, g_state->syslog_host, sizeof(cfg->host) - 1);
            cfg->host[sizeof(cfg->host) - 1] = '\0';
        }
        if (g_state->syslog_port > 0 && g_state->syslog_port <= 65535) cfg->port = g_state->syslog_port;
        if (g_state->syslog_tag[0]) {
            memcpy(cfg->tag, g_state->syslog_tag, sizeof(cfg->tag) - 1);
            cfg->tag[sizeof(cfg->tag) - 1] = '\0';
        }
        if (g_state->syslog_level >= 0 && g_state->syslog_level <= 3) cfg->level = g_state->syslog_level;
        cfg->debug_enabled = g_state->syslog_debug_enabled;
        cfg->device_enabled = g_state->syslog_device_enabled;
        cfg->device_level = g_state->syslog_device_level;
        if (cfg->device_level < SYSLOG_LEVEL_INFO) cfg->device_level = SYSLOG_LEVEL_INFO;
        if (cfg->device_level > SYSLOG_LEVEL_ERROR) cfg->device_level = SYSLOG_LEVEL_ERROR;
        app_state_give_lock();
    }
    syslog_lock();
    s_cfg = *cfg;
    syslog_unlock();
}

static void syslog_task(void *arg);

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

/* Starts the worker once; a no-op if it is already running or the PSRAM
 * buffers are missing. Called at boot and when syslog is enabled later. */
static void syslog_start_task(const syslog_config_t *cfg)
{
    /* Set s_started before creating the task so messages logged during
     * startup are queued. Claiming it under the lock also prevents a
     * second worker. */
    syslog_lock();
    bool start = !s_started && s_queue && s_work;
    if (start) s_started = true;
    syslog_unlock();
    if (!start) return;
    BaseType_t ret = xTaskCreateWithCaps(syslog_task, "syslog", SYSLOG_TASK_STACK, NULL,
                                          SYSLOG_TASK_PRIORITY, NULL,
                                          MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (ret != pdPASS) {
        syslog_lock();
        s_started = false;
        syslog_unlock();
        ESP_LOGE(TAG, "syslog task creation failed: %d (free_heap=%d free_internal=%d largest_free_internal=%d largest_free_psram=%d)",
                  (int)ret, (int)esp_get_free_heap_size(), (int)esp_get_free_internal_heap_size(),
                  syslog_largest_free_caps(MALLOC_CAP_INTERNAL),
                  syslog_largest_free_caps(MALLOC_CAP_SPIRAM));
        return;
    }
    char hostname[32] = {0};
    syslog_hostname(hostname, sizeof(hostname));
    ESP_LOGI(TAG, "syslog task started (host=%s port=%d tag=%s level=%d hostname=%s)",
              cfg->host, cfg->port, cfg->tag, cfg->level, hostname);
    /* s_started is already true here, so this enqueues via the new INFO helper. */
    syslog_client_info("syslog task started host=%s port=%d tag=%s level=%d hostname=%s",
                       cfg->host, cfg->port, cfg->tag, cfg->level, hostname);
}

void syslog_client_init(void)
{
    syslog_config_t cfg;
    syslog_read_config(&cfg);
    s_queue = heap_caps_malloc(SYSLOG_QUEUE_CAP * sizeof(*s_queue), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_queue) {
        ESP_LOGE(TAG, "PSRAM queue allocation failed (free_heap=%d free_internal=%d largest_free_internal=%d largest_free_psram=%d)",
                  (int)esp_get_free_heap_size(), (int)esp_get_free_internal_heap_size(),
                  syslog_largest_free_caps(MALLOC_CAP_INTERNAL),
                  syslog_largest_free_caps(MALLOC_CAP_SPIRAM));
        return;
    }
    s_work = heap_caps_malloc(sizeof(*s_work), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_work) {
        heap_caps_free(s_queue);
        s_queue = NULL;
        ESP_LOGE(TAG, "PSRAM syslog work-buffer allocation failed (free_heap=%d free_internal=%d largest_free_internal=%d largest_free_psram=%d)",
                  (int)esp_get_free_heap_size(), (int)esp_get_free_internal_heap_size(),
                  syslog_largest_free_caps(MALLOC_CAP_INTERNAL),
                  syslog_largest_free_caps(MALLOC_CAP_SPIRAM));
        return;
    }
    if (!cfg.enabled) {
        ESP_LOGI(TAG, "syslog disabled (runtime flag off)");
        return;
    }
    syslog_start_task(&cfg);
}

void syslog_client_update_config(void)
{
    syslog_config_t cfg;
    syslog_read_config(&cfg);
    char hostname[32] = {0};
    syslog_hostname(hostname, sizeof(hostname));
    ESP_LOGI(TAG, "syslog config updated: enabled=%d host=%s port=%d tag=%s debug=%d level=%d device=%d device_level=%d hostname=%s",
             cfg.enabled, cfg.host, cfg.port, cfg.tag, cfg.debug_enabled, cfg.level,
             cfg.device_enabled, cfg.device_level, hostname);
    if (cfg.enabled) syslog_start_task(&cfg);
}

void syslog_client_pause(bool paused)
{
    syslog_lock();
    s_paused = paused;
    syslog_unlock();
}

bool syslog_client_is_paused(void)
{
    syslog_lock();
    bool paused = s_paused;
    syslog_unlock();
    return paused;
}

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

static const char *syslog_channel_name(syslog_channel_t channel)
{
    return channel == SYSLOG_CHANNEL_DEVICE ? "device" : "debug";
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

/* Sole consumer, after copying the queue entry and releasing s_mux.
 * The hostname fallback may enqueue a warning without touching this scratch. */
static void syslog_format_record(syslog_work_t *work)
{
    syslog_entry_t *entry = &work->entry;
    struct tm t;
    gmtime_r(&entry->timestamp, &t);
    strftime(work->ts, sizeof(work->ts), "%Y-%m-%dT%H:%M:%SZ", &t);
    syslog_hostname(work->hostname, sizeof(work->hostname));
    syslog_escape_sd(entry->cfg.tag, work->tag_esc, sizeof(work->tag_esc));
    syslog_escape_sd(entry->cfg.host, work->host_esc, sizeof(work->host_esc));
    snprintf(work->sd, sizeof(work->sd),
             "[syslog@32473 level=\"%s\" channel=\"%s\" tag=\"%s\" host=\"%s\" port=\"%d\"]",
             syslog_level_name(entry->level), syslog_channel_name(entry->channel),
             work->tag_esc, work->host_esc, entry->cfg.port);
    syslog_proc_id(work->proc_id, sizeof(work->proc_id));
    snprintf(work->msg_id, sizeof(work->msg_id), "MSG-%06lu", (unsigned long)entry->msg_id);
    int written = snprintf(work->record, sizeof(work->record),
             "<%d>1 %s %s %s %s %s %s %s", syslog_priority_for_level(entry->level),
             work->ts, work->hostname, entry->cfg.tag, work->proc_id,
             work->msg_id, work->sd, entry->msg);
    if (written < 0) work->record[0] = '\0';
}

static void syslog_client_log_v(syslog_channel_t channel, int level, const char *fmt, va_list args)
{
    bool enqueue = false;
    syslog_lock();
    if (!s_started) {
        s_dropped_not_started++;
    } else if (!s_queue || !s_work || !fmt) {
        s_dropped_no_work_buffers++;
    } else if (!s_cfg.enabled) {
        s_dropped_disabled++;
        s_dropped++;
    } else if (channel == SYSLOG_CHANNEL_DEVICE) {
        enqueue = s_cfg.device_enabled && level >= s_cfg.device_level;
    } else {
        enqueue = s_cfg.debug_enabled && level >= s_cfg.level;
    }
    syslog_unlock();
    if (!enqueue) return;

    char msg[SYSLOG_MSG_LEN] = {0};
    if (vsnprintf(msg, sizeof(msg), fmt, args) < 0) msg[0] = '\0';
    bool poll_failure = strstr(msg, "Poll completed") || strstr(msg, " failed after") || strstr(msg, "poll chunk");
    bool wifi_disconnect = strstr(msg, "STA disconnected") != NULL;
    bool mqtt_disconnect = strstr(msg, "MQTT disconnected") || strstr(msg, "MQTT error");
    syslog_scrub(msg);
    time_t timestamp = syslog_timestamp();

    syslog_lock();
    if (poll_failure) s_poll_failures++;
    if (wifi_disconnect) s_wifi_disconnects++;
    if (mqtt_disconnect) s_mqtt_disconnects++;
    if (s_queue_count == SYSLOG_QUEUE_CAP) {
        s_queue_head = (s_queue_head + 1) % SYSLOG_QUEUE_CAP;
        s_queue_count--;
        s_dropped++;
        s_queue_drops++;
        s_dropped_queue_full++;
    }
    syslog_entry_t *entry = &s_queue[s_queue_tail];
    entry->timestamp = timestamp;
    entry->msg_id = ++s_msg_id;
    entry->level = level;
    entry->channel = channel;
    entry->cfg = s_cfg;
    memcpy(entry->msg, msg, sizeof(msg));
    s_queue_tail = (s_queue_tail + 1) % SYSLOG_QUEUE_CAP;
    s_queue_count++;
    syslog_unlock();
}

void syslog_client_log(int level, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    syslog_client_log_v(SYSLOG_CHANNEL_DEBUG, level, fmt, args);
    va_end(args);
}
void syslog_client_debug(const char *fmt, ...)
{
    va_list args; va_start(args, fmt); syslog_client_log_v(SYSLOG_CHANNEL_DEBUG, SYSLOG_LEVEL_DEBUG, fmt, args); va_end(args);
}
void syslog_client_info(const char *fmt, ...)
{
    va_list args; va_start(args, fmt); syslog_client_log_v(SYSLOG_CHANNEL_DEBUG, SYSLOG_LEVEL_INFO, fmt, args); va_end(args);
}
void syslog_client_warn(const char *fmt, ...)
{
    va_list args; va_start(args, fmt); syslog_client_log_v(SYSLOG_CHANNEL_DEBUG, SYSLOG_LEVEL_WARN, fmt, args); va_end(args);
}
void syslog_client_error(const char *fmt, ...)
{
    va_list args; va_start(args, fmt); syslog_client_log_v(SYSLOG_CHANNEL_DEBUG, SYSLOG_LEVEL_ERROR, fmt, args); va_end(args);
}
void syslog_client_device_info(const char *fmt, ...)
{
    va_list args; va_start(args, fmt); syslog_client_log_v(SYSLOG_CHANNEL_DEVICE, SYSLOG_LEVEL_INFO, fmt, args); va_end(args);
}
void syslog_client_device_warn(const char *fmt, ...)
{
    va_list args; va_start(args, fmt); syslog_client_log_v(SYSLOG_CHANNEL_DEVICE, SYSLOG_LEVEL_WARN, fmt, args); va_end(args);
}
void syslog_client_device_error(const char *fmt, ...)
{
    va_list args; va_start(args, fmt); syslog_client_log_v(SYSLOG_CHANNEL_DEVICE, SYSLOG_LEVEL_ERROR, fmt, args); va_end(args);
}

void syslog_client_get_config(syslog_config_t *out)
{
    if (!out) return;
    syslog_lock();
    *out = s_cfg;
    syslog_unlock();
}
void syslog_client_get_stats(uint32_t *sent, uint32_t *dropped, uint32_t *queued)
{
    syslog_lock();
    uint32_t s = s_sent, d = s_dropped;
    int q = s_queue_count;
    syslog_unlock();
    if (sent) *sent = s;
    if (dropped) *dropped = d;
    if (queued) *queued = (uint32_t)q;
}

void syslog_client_get_stats_ex(syslog_stats_t *out)
{
    if (!out) return;
    syslog_lock();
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
    out->queued = (uint32_t)s_queue_count;
    syslog_unlock();
    syslog_client_get_hostname(out->hostname, sizeof(out->hostname));
}

void syslog_client_get_hostname(char *out, size_t cap)
{
    syslog_hostname(out, cap);
}

bool syslog_client_enabled(void)
{
    syslog_lock();
    bool e = s_cfg.enabled && s_started;
    syslog_unlock();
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
        boot_diag_sample_stack(BOOT_STACK_SYSLOG);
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
        syslog_config_t cfg;
        syslog_client_get_config(&cfg);
        bool enabled = cfg.enabled;
        const char *host = cfg.host;
        int port = cfg.port;
        if (!enabled || !host[0] || port <= 0) {
            vTaskDelay(SYSLOG_POLL_MS / portTICK_PERIOD_MS);
            continue;
        }
        bool gated_paused = polling_is_paused() || syslog_client_is_paused();
        bool gated_wifi = !mqtt_client_wifi_ready();
        if (gated_paused || gated_wifi) {
            uint64_t now = esp_timer_get_time() / 1000;
            syslog_lock();
            uint32_t gated_count = ++s_gated;
            bool should_log = now - s_last_gated_log_ms >= 10000 || s_last_gated_log_ms == 0;
            if (should_log) s_last_gated_log_ms = now;
            syslog_unlock();
            if (should_log) {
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
         * could drop them. Call outside s_mux: the report itself
         * enqueues via syslog_client_* and would deadlock if the mux
         * were held. Idempotent; AP mode is treated as Wi-Fi ready. */
        if (!boot_report_done) {
            boot_report_done = true;
            boot_diag_syslog_report();
        }
        syslog_lock();
        bool have_entry = s_queue_count > 0;
        if (have_entry) {
            s_work->entry = s_queue[s_queue_head];
            s_queue_head = (s_queue_head + 1) % SYSLOG_QUEUE_CAP;
            s_queue_count--;
        }
        syslog_unlock();
        if (!have_entry) {
            vTaskDelay(SYSLOG_POLL_MS / portTICK_PERIOD_MS);
            continue;
        }
        struct sockaddr_in addr;
        if (!syslog_resolve(host, port, &addr)) {
            syslog_lock();
            uint32_t resolve_failed = s_resolve_failed++;
            /* Retry with the original timestamp and ID. If producers have
             * filled the queue, this in-flight entry is the oldest. */
            if (s_queue_count < SYSLOG_QUEUE_CAP) {
                s_queue[s_queue_tail] = s_work->entry;
                s_queue_tail = (s_queue_tail + 1) % SYSLOG_QUEUE_CAP;
                s_queue_count++;
            } else {
                s_dropped++;
                s_queue_drops++;
                s_dropped_queue_full++;
            }
            syslog_unlock();
            ESP_LOGW(TAG, "resolve %s:%d failed (errno=%d) resolve_failed=%lu backoff_idx=%d",
                     host, port, errno, (unsigned long)resolve_failed, backoff_idx);
            int next_idx = backoff_idx < 2 ? backoff_idx + 1 : 2;
            ESP_LOGW(TAG, "syslog resolve failure: re-queued entry, backoff %d -> %d (%d ms)",
                     backoff_idx, next_idx, backoff_delays[backoff_idx < 2 ? backoff_idx : 2]);
            syslog_client_warn("syslog resolve failure: re-queued entry, backoff %d -> %d (%d ms)",
                               backoff_idx, next_idx, backoff_delays[backoff_idx < 2 ? backoff_idx : 2]);
            vTaskDelay(backoff_delays[backoff_idx < 2 ? backoff_idx : 2] / portTICK_PERIOD_MS);
            backoff_idx = next_idx;
            continue;
        }
        syslog_format_record(s_work);
        ssize_t n = sendto(sock, s_work->record, strlen(s_work->record), 0, (const struct sockaddr *)&addr, sizeof(addr));
        if (n > 0) {
            syslog_lock();
            s_sent++;
            syslog_unlock();
            backoff_idx = 0;
        } else {
            syslog_lock();
            uint32_t send_failed = s_send_failed++;
            uint32_t dropped = s_dropped++;
            syslog_unlock();
            ESP_LOGW(TAG, "sendto %s:%d failed: %d (%s) send_failed=%lu dropped=%lu backoff_idx=%d",
                     host, port, errno, strerror(errno), (unsigned long)send_failed, (unsigned long)dropped, backoff_idx);
            int next_idx = backoff_idx < 2 ? backoff_idx + 1 : 2;
            ESP_LOGW(TAG, "syslog send failure: dropping entry, backoff %d -> %d (%d ms)",
                     backoff_idx, next_idx, backoff_delays[backoff_idx < 2 ? backoff_idx : 2]);
            syslog_client_warn("syslog send failure: dropping entry, backoff %d -> %d (%d ms)",
                               backoff_idx, next_idx, backoff_delays[backoff_idx < 2 ? backoff_idx : 2]);
            vTaskDelay(backoff_delays[backoff_idx < 2 ? backoff_idx : 2] / portTICK_PERIOD_MS);
            backoff_idx = next_idx;
        }
    }
}
#endif
