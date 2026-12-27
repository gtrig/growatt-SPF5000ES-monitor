#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Syslog levels forwarded to Sloggo (RFC 5424, UDP only, no TLS/auth).
 * Default level is SYSLOG_LEVEL_WARN (ui_common.h SYSLOG_DEFAULT_LEVEL);
 * only WARN/ERROR callers are forwarded unless the runtime level is lowered. */
typedef enum {
    SYSLOG_LEVEL_DEBUG = 0,
    SYSLOG_LEVEL_INFO = 1,
    SYSLOG_LEVEL_WARN = 2,
    SYSLOG_LEVEL_ERROR = 3,
} syslog_level_t;

typedef struct {
    bool enabled;
    char host[64];
    int port;
    char tag[32];
    int level;
} syslog_config_t;

/* Initialises the syslog client and starts its low-priority PSRAM task
 * (only when SYSLOG_ENABLED is 1 and the runtime flag is on). No-op
 * when the compile-time flag is off. */
void syslog_client_init(void);
/* Re-reads the runtime syslog config from settings_get() and updates the worker. */
void syslog_client_update_config(void);
/* Pauses/resumes delivery (OTA). The worker also defers while
 * mqtt_mon_is_paused() (OTA) or Wi-Fi is not connected (wifi_app_connected). */
void syslog_client_pause(bool paused);
bool syslog_client_is_paused(void);
/* Enqueues a message at the given level if >= the runtime level.
 * Non-blocking: drops oldest on a full queue (32 x 256 B) and never blocks
 * the caller. Callers must not pass Wi-Fi/MQTT passwords, device PINs, or
 * MQTT payloads; the client scrubs password/passwd/pin/token= values and
 * the default password "test1234" as defence in depth. */
void syslog_client_log(int level, const char *fmt, ...);
void syslog_client_warn(const char *fmt, ...);
void syslog_client_error(const char *fmt, ...);
/* Snapshot of the effective runtime config (compile-time flag and
 * runtime flag both considered). */
void syslog_client_get_config(syslog_config_t *out);
void syslog_client_get_stats(uint32_t *sent, uint32_t *dropped, uint32_t *queued);
bool syslog_client_enabled(void);
