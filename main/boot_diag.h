#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_ota_ops.h"

/* Last durable panic. Fields unavailable in panic context remain zero;
 * a previous-boot breadcrumb is a separate, not necessarily related event. */
typedef struct {
    uint32_t panic_count;
    char reason[64];
    char description[64];
    char task[32];
    int core;
    uint32_t pc;
    uint32_t sp;
    int exception;
    uint64_t uptime_ms;
    uint32_t free_heap;
    uint32_t largest_free;
    bool ota_active;
    bool wifi_active;
    bool mqtt_active;
    bool polling_paused;
    bool polling_enabled;
    bool valid;
    uint32_t generation;
} panic_record_t;

/* RTC generation counts captures within one retained-memory epoch.
 * base_count is assigned in normal boot context before the first NVS
 * write, so retries target the same cumulative count across resets. */
typedef struct {
    bool valid;
    uint32_t magic;
    uint32_t generation;
    char reason[64];
    char description[64];
    int core;
    uint32_t pc;
    uint32_t sp;
    int exception;
    uint32_t base_count;
} panic_ram_record_t;

typedef struct {
    uint32_t boot_count;
    uint32_t rollback_count;
    char running_partition[16];
    int ota_state; /* esp_ota_img_states_t, -1 unknown */
    bool mark_valid_done;
    bool health_ok;
    char health_reason[64];
    uint64_t last_boot_ms;
    uint64_t last_mark_valid_ms;
    int reset_reason; /* esp_reset_reason_t, independent of panic history */
    esp_err_t panic_storage_err;
    bool panic_saved_this_boot;
} boot_diag_info_t;

/* Each worker samples only its own stack. No saved task handles. */
typedef enum {
    BOOT_STACK_POLLING,
    BOOT_STACK_JK_BMS,
    BOOT_STACK_SYSLOG,
    BOOT_STACK_COUNT
} boot_stack_task_t;
void boot_diag_sample_stack(boot_stack_task_t task);
int boot_diag_stack_hwm_bytes(boot_stack_task_t task); /* -1 if unavailable */

/* RTC .rtc_noinit breadcrumb (1.3.2-rc5): updated during normal running
 * (watchdog heartbeat / polling loop). Survives panic/watchdog/brownout
 * resets; magic guards cold-boot garbage. No NVS on update. */
typedef struct {
    uint32_t magic;
    uint32_t seq;
    uint64_t uptime_ms;
    uint32_t free_heap;
    uint32_t largest_free;
    char action[32];
} boot_breadcrumb_t;

#define BOOT_BREADCRUMB_MAGIC 0xBCBC0001u

/* Initialise boot diagnostics: log running/next partition, ota state,
 * increment boot_count, detect rollback (running != last_running and
 * previous boot did not mark valid), persist a RAM panic record, and
 * snapshot the last panic / previous-boot breadcrumb. Serial ESP_LOG
 * only — syslog is deferred to boot_diag_syslog_report(), which the
 * syslog worker calls on the first ungated loop. Must be called after
 * nvs_flash_init() and app_state_init(). Safe to call from app_main()
 * only (not from panic handler). */
void boot_diag_init(void);
/* Replay the cached boot diagnostic report over syslog (and serial).
 * Called once by the syslog worker on the first loop where it is not
 * gated (STA IP or AP fallback), before draining later queued messages.
 * Idempotent. Normal task context only (not ISR / panic). */
void boot_diag_syslog_report(void);
/* Human-readable esp_reset_reason() name (panic, task watchdog, …). */
const char *boot_diag_reset_reason_str(int reason);
/* Update the RTC breadcrumb. action==NULL refreshes uptime/heap only.
 * Normal task context; no NVS, no syslog. */
void boot_diag_breadcrumb_update(const char *action);
/* Snapshot of the previous boot's breadcrumb (valid==false if none). */
bool boot_diag_breadcrumb_get_prev(boot_breadcrumb_t *out);
/* Start the deferred health-check task (1.3.0-rc9). Marks the image valid
 * only after first successful poll + MQTT connect (or MQTT fallback), or
 * after a graceful no-inverter poll timeout (poll_failures > 0, no panic
 * since boot) + MQTT connect, or after HEALTH_FALLBACK_MS if neither is
 * met. The task never returns (vTaskDelete(NULL) after marking). Keeps
 * the previous immediate mark as a fallback if the health task cannot be
 * created. */
void boot_diag_start_health_check(void);
/* Mark the running image valid and record it. Idempotent. */
void boot_diag_mark_valid(bool health_ok, const char *reason);
/* Get a snapshot for GET /version. */
void boot_diag_get_info(boot_diag_info_t *out);
/* Get the boot cache only (valid==false if none stored/readable). */
void boot_diag_get_last_panic(panic_record_t *out);
/* Capture a panic in volatile RAM only. Called from
 * __wrap_esp_panic_handler() — no ESP_LOG, no locks, no scheduler, no heap,
 * no NVS, no g_state/mqtt/polling calls. Reads only panic_info_t fields
 * (reason, description, core, addr, frame, exception). */
void boot_diag_panic_ram_capture(const void *info);
/* Get the volatile RAM panic record (valid==false if none captured). */
bool boot_diag_panic_ram_get(panic_ram_record_t *out);
/* Load the durable record and persist a pending capture, at boot only,
 * before starting other tasks. Idempotent; no writes for old captures. */
esp_err_t boot_diag_panic_ram_persist(void);
