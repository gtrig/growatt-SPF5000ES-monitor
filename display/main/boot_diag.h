#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_ota_ops.h"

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
} panic_record_t;

/* Volatile RAM panic record (1.3.0-rc5): stored in .rtc_noinit so it
 * survives a reboot (normal .bss is cleared on reset — the rc4 RAM
 * record was lost, so "Last panic (RAM)" never appeared). generation
 * increments on each panic; NVS stores last_persisted_generation to
 * avoid duplicate writes. magic validates the record after boot. */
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
} panic_ram_record_t;

typedef struct {
    uint32_t boot_count;
    uint32_t rollback_count;
    char running_partition[16];
    int ota_state;
    bool mark_valid_done;
    bool health_ok;
    char health_reason[64];
    uint64_t last_boot_ms;
    uint64_t last_mark_valid_ms;
} boot_diag_info_t;

void boot_diag_init(void);
/* 1.3.0-rc9: health-check task never returns (vTaskDelete(NULL) after
 * marking exactly once); time-based 15 s marking. */
void boot_diag_start_health_check(void);
void boot_diag_mark_valid(bool health_ok, const char *reason);
void boot_diag_get_info(boot_diag_info_t *out);
void boot_diag_get_last_panic(panic_record_t *out);
void boot_diag_panic_ram_capture(const void *info);
bool boot_diag_panic_ram_get(panic_ram_record_t *out);
esp_err_t boot_diag_panic_ram_persist(void);
