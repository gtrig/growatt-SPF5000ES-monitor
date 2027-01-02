#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

/* Syslog levels forwarded to Sloggo (RFC 5424, UDP only, no TLS/auth).
 * Default level is SYSLOG_LEVEL_INFO (config.h SYSLOG_DEFAULT_LEVEL);
 * INFO and above are forwarded by default, DEBUG (0) is available via
 * POST /syslog_config?level=0. */
typedef enum {
    SYSLOG_LEVEL_DEBUG = 0,
    SYSLOG_LEVEL_INFO = 1,
    SYSLOG_LEVEL_WARN = 2,
    SYSLOG_LEVEL_ERROR = 3,
} syslog_level_t;

/* DEBUG carries firmware diagnostics (syslog_client_log/debug/info/warn/
 * error); DEVICE carries inverter/BMS faults and operational events
 * (syslog_client_device_*). Each has its own enable flag and level. */
typedef enum {
    SYSLOG_CHANNEL_DEBUG = 0,
    SYSLOG_CHANNEL_DEVICE = 1,
} syslog_channel_t;

typedef struct {
    bool enabled;
    char host[64];
    int port;
    char tag[32];
    int level;              /* debug channel minimum level, 0..3 */
    bool debug_enabled;
    bool device_enabled;
    int device_level;       /* device channel minimum level, 1..3 */
} syslog_config_t;

/* Initialises the syslog client and starts its low-priority PSRAM task
 * (only when SYSLOG_ENABLED is 1 and the runtime flag is on). No-op
 * when the compile-time flag is off. */
void syslog_client_init(void);
/* Re-reads the runtime syslog config from g_state and updates the worker.
 * Starts the worker if syslog was disabled at boot and is now enabled. */
void syslog_client_update_config(void);
/* Pauses/resumes delivery (OTA). The worker also defers while
 * polling_is_paused() (OTA) or Wi-Fi is not ready (mqtt_client_wifi_ready). */
void syslog_client_pause(bool paused);
bool syslog_client_is_paused(void);
/* Enqueues a message at the given level if >= the runtime level. The
 * RFC 5424 priority is computed from the level (facility 1): DEBUG -> <15>1,
 * INFO -> <14>1, WARN -> <12>1, ERROR -> <11>1, unknown -> <12>1.
 * v1.2.5: the record also carries a real Proc ID (last two MAC bytes as
 * 4 hex digits, never "-"), a monotonic Msg ID ("MSG-%06u"), and one
 * Structured Data element [syslog@32473 level="..." channel="debug|device"
 * tag="..." host="..." port="..."] before the MSG, so Sloggo decodes procId/msgId/structuredData.
 * Non-blocking: drops oldest on a full 32-entry queue. Producers use a
 * 96-byte message buffer and never acquire the app-state mutex. The worker
 * looks up the hostname and formats the 288-byte record outside spinlocks.
 * Callers must not pass Wi-Fi/MQTT passwords, device PINs, or
 * Modbus payloads; the client scrubs password/passwd/pin/token= values and
 * the default password "test1234" as defence in depth. */
void syslog_client_log(int level, const char *fmt, ...);
void syslog_client_debug(const char *fmt, ...);
void syslog_client_info(const char *fmt, ...);
void syslog_client_warn(const char *fmt, ...);
void syslog_client_error(const char *fmt, ...);
/* Device channel: same queue and rules as above, filtered by
 * device_enabled/device_level instead of debug_enabled/level. */
void syslog_client_device_info(const char *fmt, ...);
void syslog_client_device_warn(const char *fmt, ...);
void syslog_client_device_error(const char *fmt, ...);
/* Snapshot of the effective runtime config (compile-time flag and
 * runtime flag both considered). */
void syslog_client_get_config(syslog_config_t *out);
void syslog_client_get_stats(uint32_t *sent, uint32_t *dropped, uint32_t *queued);
/* Detailed counters, exposed via GET /syslog_status. `dropped` is kept
 * backward compatible and includes every drop reason below. `gated` counts
 * loop iterations skipped because delivery was paused or Wi-Fi was not
 * ready. `hostname` is the RFC 5424 field-5 hostname (device_id when set,
 * else the MAC-hex fallback). */
typedef struct {
    uint32_t sent;
    uint32_t dropped;
    uint32_t queued;
    uint32_t resolve_failed;
    uint32_t send_failed;
    uint32_t queue_drops;
    uint32_t dropped_not_started;
    uint32_t dropped_disabled;
    uint32_t dropped_queue_full;
    uint32_t dropped_no_work_buffers;
    uint32_t gated;
    uint32_t poll_failures;
    uint32_t wifi_disconnects;
    uint32_t mqtt_disconnects;
    char hostname[32];
} syslog_stats_t;
void syslog_client_get_stats_ex(syslog_stats_t *out);
void syslog_client_get_hostname(char *out, size_t cap);
bool syslog_client_enabled(void);
