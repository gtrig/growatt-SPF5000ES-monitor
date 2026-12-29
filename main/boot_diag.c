/* Boot diagnostics and deferred OTA health marking (inverter).
 *
 * Boot log: running/next partition, ota state, boot_count, rollback
 * detection, last-panic record. Deferred marking: the image is marked
 * valid only after first successful poll + MQTT connect (or fallback
 * after HEALTH_FALLBACK_MS), or after a graceful no-inverter poll
 * timeout + MQTT connect. A poll timeout with raw=0 bytes
 * and increasing failure_count is not a crash. The health task never
 * returns (vTaskDelete(NULL) after marking exactly once) — returning
 * aborted the task (IllegalInstruction pc=0x40383e8c). Fallback
 * marking keeps the previous immediate-mark behaviour if the health task
 * never fires. Panic capture: __wrap_esp_panic_handler() in
 * panic_capture.c stores the last-panic record in .rtc_noinit RAM;
 * boot_diag_init() persists it to NVS on the next boot. No ESP_LOG /
 * locks / syslog / heap / NVS in panic context — panic_print_str only.
 *
 * 1.3.2-rc5: boot_diag_init() runs before syslog_client_init(), so it
 * only ESP_LOGs. The syslog worker calls boot_diag_syslog_report() once
 * on the first ungated loop (STA IP or AP fallback), before draining
 * later queued messages, so the report is not sitting in the 32-entry
 * drop-oldest queue during the Wi-Fi wait. An RTC breadcrumb is
 * updated from the watchdog heartbeat and polling loop (no NVS).
 */
#include "boot_diag.h"
#include "settings.h"
#include "state.h"
#include "mqtt_client_app.h"
#include "syslog_client.h"
#include "esp_private/panic_internal.h"
#include "esp_attr.h"
#include "xtensa_context.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "boot_diag";
static const char *NS = "settings";

#define HEALTH_POLL_MQTT_WAIT_MS 30000
#define HEALTH_FALLBACK_MS 60000
#define HEALTH_CHECK_STACK 4096
#define HEALTH_CHECK_PRIORITY 8

static volatile uint32_t s_boot_count;
static volatile uint32_t s_rollback_count;
static char s_running_partition[16] = {0};
static volatile int s_ota_state = -1;
static volatile bool s_mark_valid_done = false;
static volatile bool s_health_ok = false;
static char s_health_reason[64] = {0};
static volatile uint64_t s_last_mark_valid_ms = 0;
static volatile bool s_health_check_started = false;
static volatile bool s_health_check_done = false;

/* Volatile RAM panic record (1.3.0-rc6). RTC_NOINIT_ATTR places it in
 * .rtc_noinit — survives reboot (normal .bss is cleared on reset, so
 * the rc4 RAM record was lost before boot_diag_init() could read it).
 * Only written from __wrap_esp_panic_handler() via
 * boot_diag_panic_ram_capture(); only read/persisted from
 * boot_diag_init() (normal task context). */
#define PANIC_RAM_MAGIC 0xA5A5A5A5u
static volatile panic_ram_record_t s_panic_ram RTC_NOINIT_ATTR;

/* Previous-boot breadcrumb snapshot and live RTC breadcrumb (1.3.2-rc5).
 * s_breadcrumb is RTC_NOINIT so it survives a reset; s_prev_breadcrumb
 * is a normal .bss copy taken at boot_diag_init() before the live
 * breadcrumb is reset for this boot. */
static volatile boot_breadcrumb_t s_breadcrumb RTC_NOINIT_ATTR;
static boot_breadcrumb_t s_prev_breadcrumb;
static volatile bool s_prev_breadcrumb_valid = false;
static volatile bool s_syslog_report_done = false;
static volatile bool s_rollback_detected = false;
static volatile bool s_pending_verify = false;
static volatile bool s_last_mark_valid_loaded = false;
static char s_last_running_loaded[16] = {0};
static volatile int s_reset_reason = 0;
static panic_record_t s_last_panic_cached;
static panic_ram_record_t s_ram_panic_cached;
static volatile bool s_ram_panic_cached_valid = false;
static volatile int s_ram_persist_err = 0;
static volatile bool s_init_done = false;

/* Capture a panic in volatile RAM only. ISR-safe: no locks, no heap,
 * no scheduler, no NVS, no g_state/mqtt/polling calls. Reads only
 * panic_info_t fields (reason, description, core, addr, frame,
 * exception). pc = pi->addr (safe: the original handler does the same
 * via panic_get_address); sp = frame->a1 (previous sp) if frame non-null. */
void boot_diag_panic_ram_capture(const void *info)
{
    const panic_info_t *pi = (const panic_info_t *)info;
    if (!pi) return;
    if (s_panic_ram.magic != PANIC_RAM_MAGIC) s_panic_ram.generation = 0;
    s_panic_ram.valid = true;
    s_panic_ram.magic = PANIC_RAM_MAGIC;
    s_panic_ram.generation++;
    if (pi->reason) strncpy(s_panic_ram.reason, pi->reason, sizeof(s_panic_ram.reason)-1);
    else s_panic_ram.reason[0] = '\0';
    if (pi->description) strncpy(s_panic_ram.description, pi->description, sizeof(s_panic_ram.description)-1);
    else s_panic_ram.description[0] = '\0';
    s_panic_ram.core = pi->core;
    s_panic_ram.pc = pi->addr ? (uint32_t)(uintptr_t)pi->addr : 0;
    s_panic_ram.sp = pi->frame ? ((XtExcFrame *)pi->frame)->a1 : 0;
    s_panic_ram.exception = (int)pi->exception;
}

bool boot_diag_panic_ram_get(panic_ram_record_t *out)
{
    if (!out) return false;
    /* 1.3.0-rc6: magic guards against stale garbage after a cold reset
     * (.rtc_noinit is not zeroed at boot). generation>0 required so
     * boot_diag_init() logs even if valid was not set (e.g. capture
     * interrupted) — test path for "Last panic (RAM)" visibility. */
    if (s_panic_ram.magic != PANIC_RAM_MAGIC || s_panic_ram.generation == 0) return false;
    *out = *(panic_ram_record_t *)&s_panic_ram;
    return true;
}

/* Persist the volatile RAM panic record to NVS (normal task context).
 * No-op if this generation was already persisted. Does not clear the
 * RAM record (next panic overwrites it). */
esp_err_t boot_diag_panic_ram_persist(void)
{
    panic_ram_record_t ram;
    if (!boot_diag_panic_ram_get(&ram)) return ESP_OK;
    nvs_handle_t h = 0;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGW(TAG, "panic_ram_persist: nvs_open failed");
        return ESP_FAIL;
    }
    uint32_t persisted_gen = 0;
    nvs_get_u32(h, "last_panic_generation", &persisted_gen);
    if (ram.generation <= persisted_gen) {
        nvs_close(h);
        return ESP_OK;
    }
    uint32_t prev_count = 0;
    nvs_get_u32(h, "last_panic_count", &prev_count);
    nvs_set_u32(h, "last_panic_count", prev_count + 1);
    nvs_set_u32(h, "last_panic_generation", ram.generation);
    nvs_set_u32(h, "last_panic_pc", ram.pc);
    nvs_set_u32(h, "last_panic_sp", ram.sp);
    nvs_set_i32(h, "last_panic_core", ram.core);
    nvs_set_i32(h, "last_panic_exc", ram.exception);
    if (ram.reason[0]) nvs_set_str(h, "last_panic_reason", ram.reason);
    if (ram.description[0]) nvs_set_str(h, "last_panic_desc", ram.description);
    esp_err_t commit_err = nvs_commit(h);
    nvs_close(h);
    if (commit_err != ESP_OK) {
        ESP_LOGW(TAG, "panic_ram_persist: nvs_commit failed err=%d", (int)commit_err);
        return commit_err;
    }
    ESP_LOGI(TAG, "panic_ram_persist: persisted RAM panic (generation=%u, count=%u, reason=%s, pc=0x%08x)",
              ram.generation, prev_count + 1, ram.reason[0] ? ram.reason : "(none)", ram.pc);
    return ESP_OK;
}

/* Panic record NVS keys: "last_panic_*" (separate from settings keys). */
static void panic_load_record(panic_record_t *rec)
{
    if (!rec) return;
    memset(rec, 0, sizeof(*rec));
    nvs_handle_t h = 0;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) { rec->valid = false; return; }
    nvs_get_u32(h, "last_panic_count", &rec->panic_count);
    uint32_t pc = 0, sp = 0, uptime = 0, heap = 0, largest = 0;
    nvs_get_u32(h, "last_panic_pc", &pc);
    nvs_get_u32(h, "last_panic_sp", &sp);
    nvs_get_u32(h, "last_panic_uptime", &uptime);
    nvs_get_u32(h, "last_panic_heap", &heap);
    nvs_get_u32(h, "last_panic_largest", &largest);
    int32_t core = 0, exc = 0;
    nvs_get_i32(h, "last_panic_core", &core);
    nvs_get_i32(h, "last_panic_exc", &exc);
    uint8_t ota = 0, wifi = 0, mqtt = 0, paused = 0, enabled = 0;
    nvs_get_u8(h, "last_panic_ota", &ota);
    nvs_get_u8(h, "last_panic_wifi", &wifi);
    nvs_get_u8(h, "last_panic_mqtt", &mqtt);
    nvs_get_u8(h, "last_panic_paused", &paused);
    nvs_get_u8(h, "last_panic_poll_enabled", &enabled);
    size_t len = 0;
    if (nvs_get_str(h, "last_panic_reason", NULL, &len) == ESP_OK && len > 0) {
        nvs_get_str(h, "last_panic_reason", rec->reason, &len);
        if (len >= sizeof(rec->reason)) rec->reason[sizeof(rec->reason)-1] = '\0';
    }
    if (nvs_get_str(h, "last_panic_desc", NULL, &len) == ESP_OK && len > 0) {
        nvs_get_str(h, "last_panic_desc", rec->description, &len);
        if (len >= sizeof(rec->description)) rec->description[sizeof(rec->description)-1] = '\0';
    }
    if (nvs_get_str(h, "last_panic_task", NULL, &len) == ESP_OK && len > 0) {
        nvs_get_str(h, "last_panic_task", rec->task, &len);
        if (len >= sizeof(rec->task)) rec->task[sizeof(rec->task)-1] = '\0';
    }
    nvs_close(h);
    rec->pc = pc; rec->sp = sp; rec->uptime_ms = uptime; rec->free_heap = heap;
    rec->largest_free = largest; rec->core = core; rec->exception = exc;
    rec->ota_active = ota != 0; rec->wifi_active = wifi != 0; rec->mqtt_active = mqtt != 0;
    rec->polling_paused = paused != 0; rec->polling_enabled = enabled != 0;
    rec->valid = rec->panic_count > 0 || rec->reason[0] != '\0';
}

void boot_diag_get_last_panic(panic_record_t *out) { panic_load_record(out); }

const char *boot_diag_reset_reason_str(int reason)
{
    switch ((esp_reset_reason_t)reason) {
        case ESP_RST_UNKNOWN: return "unknown";
        case ESP_RST_POWERON: return "power-on";
        case ESP_RST_EXT: return "external pin";
        case ESP_RST_SW: return "software reset";
        case ESP_RST_PANIC: return "panic";
        case ESP_RST_INT_WDT: return "interrupt watchdog";
        case ESP_RST_TASK_WDT: return "task watchdog";
        case ESP_RST_WDT: return "other watchdog";
        case ESP_RST_DEEPSLEEP: return "deep sleep";
        case ESP_RST_BROWNOUT: return "brownout";
        case ESP_RST_SDIO: return "sdio";
        case ESP_RST_USB: return "usb";
        case ESP_RST_JTAG: return "jtag";
        case ESP_RST_EFUSE: return "efuse";
        case ESP_RST_PWR_GLITCH: return "power glitch";
        case ESP_RST_CPU_LOCKUP: return "cpu lockup";
        default: return "other";
    }
}

static void breadcrumb_copy_from_rtc(boot_breadcrumb_t *out)
{
    out->magic = s_breadcrumb.magic;
    out->seq = s_breadcrumb.seq;
    out->uptime_ms = s_breadcrumb.uptime_ms;
    out->free_heap = s_breadcrumb.free_heap;
    out->largest_free = s_breadcrumb.largest_free;
    for (size_t i = 0; i < sizeof(out->action); i++) {
        out->action[i] = s_breadcrumb.action[i];
    }
    out->action[sizeof(out->action) - 1] = '\0';
}

static void breadcrumb_snapshot_prev(void)
{
    s_prev_breadcrumb_valid = false;
    memset(&s_prev_breadcrumb, 0, sizeof(s_prev_breadcrumb));
    if (s_breadcrumb.magic != BOOT_BREADCRUMB_MAGIC) return;
    breadcrumb_copy_from_rtc(&s_prev_breadcrumb);
    if (s_prev_breadcrumb.seq == 0 && s_prev_breadcrumb.uptime_ms == 0) return;
    s_prev_breadcrumb_valid = true;
}

void boot_diag_breadcrumb_update(const char *action)
{
    s_breadcrumb.uptime_ms = app_now_ms();
    s_breadcrumb.free_heap = esp_get_free_internal_heap_size();
    s_breadcrumb.largest_free = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    if (action && action[0]) {
        strncpy((char *)s_breadcrumb.action, action, sizeof(s_breadcrumb.action) - 1);
        s_breadcrumb.action[sizeof(s_breadcrumb.action) - 1] = '\0';
    } else if (s_breadcrumb.action[0] == '\0' || s_breadcrumb.magic != BOOT_BREADCRUMB_MAGIC) {
        const char *name = pcTaskGetName(NULL);
        strncpy((char *)s_breadcrumb.action, name ? name : "task", sizeof(s_breadcrumb.action) - 1);
        s_breadcrumb.action[sizeof(s_breadcrumb.action) - 1] = '\0';
    }
    s_breadcrumb.seq++;
    s_breadcrumb.magic = BOOT_BREADCRUMB_MAGIC;
}

bool boot_diag_breadcrumb_get_prev(boot_breadcrumb_t *out)
{
    if (!out) return false;
    if (!s_prev_breadcrumb_valid) {
        memset(out, 0, sizeof(*out));
        return false;
    }
    *out = s_prev_breadcrumb;
    return true;
}

/* 1.3.0-rc6: panic NVS write moved out of panic context into
 * boot_diag_panic_ram_persist() above. No panic-time NVS access here. */
static const char *ota_state_name(int state)
{
    switch (state) {
        case ESP_OTA_IMG_NEW: return "NEW";
        case ESP_OTA_IMG_PENDING_VERIFY: return "PENDING_VERIFY";
        case ESP_OTA_IMG_VALID: return "VALID";
        case ESP_OTA_IMG_INVALID: return "INVALID";
        case ESP_OTA_IMG_ABORTED: return "ABORTED";
        default: return "UNDEFINED";
    }
}

void boot_diag_init(void)
{
    /* Snapshot the previous boot's RTC breadcrumb before this boot
     * overwrites it. Cold-boot garbage is rejected by magic. */
    breadcrumb_snapshot_prev();
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    esp_err_t state_err = ESP_FAIL;
    if (running) {
        state_err = esp_ota_get_state_partition(running, &state);
    }
    s_ota_state = (state_err == ESP_OK) ? (int)state : -1;
    s_boot_count = boot_diag_load_boot_count() + 1;
    s_rollback_count = boot_diag_load_rollback_count();
    char last_running[16] = {0};
    bool last_mark_valid = false;
    boot_diag_load_last_running(last_running, sizeof(last_running), &last_mark_valid);
    s_rollback_detected = false;
    s_pending_verify = false;
    s_last_mark_valid_loaded = last_mark_valid;
    memset(s_last_running_loaded, 0, sizeof(s_last_running_loaded));
    if (last_running[0]) strncpy(s_last_running_loaded, last_running, sizeof(s_last_running_loaded) - 1);
    if (last_running[0] && running && strcmp(last_running, running->label) != 0 && !last_mark_valid) {
        s_rollback_detected = true;
        s_rollback_count++;
        ESP_LOGW(TAG, "Rollback detected: last_running=%s last_mark_valid=%d current=%s boot_count=%u rollback_count=%u",
                 last_running, (int)last_mark_valid, running->label, s_boot_count, s_rollback_count);
        boot_diag_persist_rollback_count(s_rollback_count);
    }
    if (running) strncpy(s_running_partition, running->label, sizeof(s_running_partition)-1);
    boot_diag_persist_boot_count(s_boot_count);
    boot_diag_persist_last_running(s_running_partition[0] ? s_running_partition : "unknown", false);
    esp_reset_reason_t reason = esp_reset_reason();
    s_reset_reason = (int)reason;
    if (s_ota_state == ESP_OTA_IMG_PENDING_VERIFY) {
        /* PENDING_VERIFY image — a crash/watchdog before
         * boot_diag_mark_valid() rolls back. Log explicitly before any
         * health-check marking. Syslog replay is deferred. */
        s_pending_verify = true;
        ESP_LOGW(TAG, "PENDING_VERIFY image on boot (ota_state=%d): health check required before mark valid", s_ota_state);
    }
    ESP_LOGI(TAG, "Boot: running=%s next=%s ota_state=%s(%d) boot_count=%u rollback_count=%u reset_reason=%s(%d) last_mark_valid=%d",
             running ? running->label : "unknown", next ? next->label : "none",
             ota_state_name(s_ota_state), s_ota_state, s_boot_count, s_rollback_count,
             boot_diag_reset_reason_str((int)reason), (int)reason, (int)last_mark_valid);
    /* Defer RAM panic persistence to normal boot context.
     * Persist the volatile RAM record to NVS, then log it below.
     * RAM is not cleared — the next panic overwrites it.
     * Syslog of these lines is replayed by the syslog worker once it
     * is allowed to send. */
    panic_ram_record_t ram_panic;
    s_ram_panic_cached_valid = false;
    s_ram_persist_err = 0;
    memset(&s_ram_panic_cached, 0, sizeof(s_ram_panic_cached));
    if (boot_diag_panic_ram_get(&ram_panic)) {
        s_ram_panic_cached = ram_panic;
        s_ram_panic_cached_valid = true;
        esp_err_t persist_err = boot_diag_panic_ram_persist();
        s_ram_persist_err = (int)persist_err;
        if (persist_err != ESP_OK) {
            ESP_LOGW(TAG, "panic_ram_persist failed: %d", (int)persist_err);
        }
        ESP_LOGE(TAG, "Last panic (RAM): reason=%s desc=%s core=%d pc=0x%08x sp=0x%08x exc=%d generation=%u",
                 ram_panic.reason[0] ? ram_panic.reason : "(none)",
                 ram_panic.description[0] ? ram_panic.description : "(none)",
                 ram_panic.core, ram_panic.pc, ram_panic.sp, ram_panic.exception, ram_panic.generation);
    }
    panic_record_t last_panic;
    panic_load_record(&last_panic);
    s_last_panic_cached = last_panic;
    if (last_panic.valid) {
        ESP_LOGE(TAG, "Last panic: reason=%s desc=%s task=%s core=%d pc=0x%08x sp=0x%08x exc=%d uptime=%llu heap=%u largest=%u ota=%d wifi=%d mqtt=%d polling_paused=%d poll_enabled=%d count=%u",
                 last_panic.reason[0] ? last_panic.reason : "(none)",
                 last_panic.description[0] ? last_panic.description : "(none)",
                 last_panic.task[0] ? last_panic.task : "(none)", last_panic.core,
                 last_panic.pc, last_panic.sp, last_panic.exception,
                 (unsigned long long)last_panic.uptime_ms, last_panic.free_heap, last_panic.largest_free,
                 (int)last_panic.ota_active, (int)last_panic.wifi_active, (int)last_panic.mqtt_active,
                 (int)last_panic.polling_paused, (int)last_panic.polling_enabled, last_panic.panic_count);
        /* Do not clear the record here — next panic overwrites it. */
    } else if (reason == ESP_RST_PANIC || reason == ESP_RST_TASK_WDT || reason == ESP_RST_INT_WDT) {
        ESP_LOGW(TAG, "Boot after panic/watchdog reset (reason=%s/%d) with no persisted panic record",
                 boot_diag_reset_reason_str((int)reason), (int)reason);
    } else if (reason == ESP_RST_SW) {
        ESP_LOGI(TAG, "Clean restart (esp_restart, reason=%s/%d)",
                 boot_diag_reset_reason_str((int)reason), (int)reason);
    }
    if (s_prev_breadcrumb_valid) {
        ESP_LOGW(TAG, "Prev breadcrumb: seq=%u uptime=%llu heap=%u largest=%u action=%s",
                 s_prev_breadcrumb.seq, (unsigned long long)s_prev_breadcrumb.uptime_ms,
                 s_prev_breadcrumb.free_heap, s_prev_breadcrumb.largest_free,
                 s_prev_breadcrumb.action[0] ? s_prev_breadcrumb.action : "(none)");
    }
    /* Reset the live breadcrumb for this boot after the previous-boot
     * snapshot. Heartbeat / polling refresh it; no NVS. */
    memset((void *)&s_breadcrumb, 0, sizeof(s_breadcrumb));
    boot_diag_breadcrumb_update("boot");
    s_init_done = true;
}

void boot_diag_syslog_report(void)
{
    if (s_syslog_report_done) return;
    s_syslog_report_done = true;

    const char *reason_str = boot_diag_reset_reason_str(s_reset_reason);
    const esp_partition_t *running = esp_ota_get_running_partition();
    uint32_t free_heap = esp_get_free_internal_heap_size();
    uint32_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);

    /* Keep each syslog MSG short: s_work_msg is 96 B. */
    ESP_LOGI(TAG, "boot_diag: reset=%s(%d) boot_count=%u rollback=%u",
             reason_str, s_reset_reason, s_boot_count, s_rollback_count);
    syslog_client_info("boot_diag: reset=%s(%d) boot_count=%u rollback=%u",
                       reason_str, s_reset_reason, s_boot_count, s_rollback_count);

    ESP_LOGI(TAG, "boot_diag: part=%s ota=%s last_mark=%d",
             running ? running->label : (s_running_partition[0] ? s_running_partition : "unknown"),
             ota_state_name(s_ota_state), (int)s_last_mark_valid_loaded);
    syslog_client_info("boot_diag: part=%s ota=%s last_mark=%d",
                       running ? running->label : (s_running_partition[0] ? s_running_partition : "unknown"),
                       ota_state_name(s_ota_state), (int)s_last_mark_valid_loaded);

    ESP_LOGI(TAG, "boot_diag: heap free=%u largest=%u", free_heap, largest);
    syslog_client_info("boot_diag: heap free=%u largest=%u", free_heap, largest);

    if (s_rollback_detected) {
        ESP_LOGW(TAG, "boot_diag: rollback last=%s now=%s count=%u",
                 s_last_running_loaded[0] ? s_last_running_loaded : "unknown",
                 s_running_partition[0] ? s_running_partition : "unknown",
                 s_rollback_count);
        syslog_client_warn("boot_diag: rollback last=%s now=%s count=%u",
                           s_last_running_loaded[0] ? s_last_running_loaded : "unknown",
                           s_running_partition[0] ? s_running_partition : "unknown",
                           s_rollback_count);
    }
    if (s_pending_verify) {
        ESP_LOGW(TAG, "boot_diag: PENDING_VERIFY, health check required");
        syslog_client_warn("boot_diag: PENDING_VERIFY, health check required");
    }

    if (s_prev_breadcrumb_valid) {
        ESP_LOGW(TAG, "boot_diag: crumb seq=%u up=%llu heap=%u act=%s",
                 s_prev_breadcrumb.seq, (unsigned long long)s_prev_breadcrumb.uptime_ms,
                 s_prev_breadcrumb.free_heap,
                 s_prev_breadcrumb.action[0] ? s_prev_breadcrumb.action : "(none)");
        syslog_client_warn("boot_diag: crumb seq=%u up=%llu heap=%u act=%s",
                           s_prev_breadcrumb.seq, (unsigned long long)s_prev_breadcrumb.uptime_ms,
                           s_prev_breadcrumb.free_heap,
                           s_prev_breadcrumb.action[0] ? s_prev_breadcrumb.action : "(none)");
        syslog_client_warn("boot_diag: crumb largest=%u", s_prev_breadcrumb.largest_free);
    } else {
        ESP_LOGI(TAG, "boot_diag: no previous breadcrumb");
        syslog_client_info("boot_diag: no previous breadcrumb");
    }

    if (s_ram_persist_err != 0) {
        ESP_LOGW(TAG, "boot_diag: panic_ram_persist failed: %d", s_ram_persist_err);
        syslog_client_warn("boot_diag: panic_ram_persist failed: %d", s_ram_persist_err);
    }

    panic_ram_record_t ram_panic;
    bool ram_valid = s_ram_panic_cached_valid;
    if (ram_valid) ram_panic = s_ram_panic_cached;
    else ram_valid = boot_diag_panic_ram_get(&ram_panic);
    if (ram_valid) {
        ESP_LOGE(TAG, "boot_diag: RAM panic gen=%u pc=0x%08x core=%d exc=%d",
                 ram_panic.generation, ram_panic.pc, ram_panic.core, ram_panic.exception);
        syslog_client_error("boot_diag: RAM panic gen=%u pc=0x%08x",
                            ram_panic.generation, ram_panic.pc);
        syslog_client_error("boot_diag: RAM panic reason=%.40s",
                            ram_panic.reason[0] ? ram_panic.reason : "(none)");
        syslog_client_error("boot_diag: RAM panic core=%d exc=%d sp=0x%08x",
                            ram_panic.core, ram_panic.exception, ram_panic.sp);
    }

    panic_record_t last_panic = s_last_panic_cached;
    if (!s_init_done) panic_load_record(&last_panic);
    if (last_panic.valid) {
        ESP_LOGE(TAG, "boot_diag: last panic count=%u pc=0x%08x task=%s uptime=%llu heap=%u",
                 last_panic.panic_count, last_panic.pc,
                 last_panic.task[0] ? last_panic.task : "(none)",
                 (unsigned long long)last_panic.uptime_ms, last_panic.free_heap);
        syslog_client_error("boot_diag: last panic count=%u pc=0x%08x",
                            last_panic.panic_count, last_panic.pc);
        syslog_client_error("boot_diag: last panic reason=%.40s",
                            last_panic.reason[0] ? last_panic.reason : "(none)");
        syslog_client_error("boot_diag: last panic task=%s up=%llu heap=%u",
                            last_panic.task[0] ? last_panic.task : "(none)",
                            (unsigned long long)last_panic.uptime_ms,
                            last_panic.free_heap);
    } else if (s_reset_reason == ESP_RST_PANIC || s_reset_reason == ESP_RST_TASK_WDT ||
               s_reset_reason == ESP_RST_INT_WDT) {
        ESP_LOGW(TAG, "boot_diag: %s reset, no persisted panic", reason_str);
        syslog_client_warn("boot_diag: %s reset, no persisted panic", reason_str);
    } else if (s_reset_reason == ESP_RST_SW) {
        ESP_LOGI(TAG, "boot_diag: clean software restart");
        syslog_client_info("boot_diag: clean software restart");
    }
}

void boot_diag_mark_valid(bool health_ok, const char *reason)
{
    if (s_mark_valid_done) return;
    s_mark_valid_done = true;
    s_health_ok = health_ok;
    if (reason) strncpy(s_health_reason, reason, sizeof(s_health_reason)-1);
    s_last_mark_valid_ms = app_now_ms();
    /* 1.3.0-rc6: health_ok=false must NOT mark the image valid — it must
     * roll back. Previously this always called
     * esp_ota_mark_app_valid_cancel_rollback(), which cancelled the
     * safety net even when no poll/MQTT health check succeeded. */
    if (health_ok) {
        esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
        ESP_LOGI(TAG, "Deferred mark valid: health_ok=%d reason=%s err=%d", (int)health_ok,
                 reason ? reason : "(none)", (int)err);
        syslog_client_info("Deferred mark valid: health_ok=%d reason=%s err=%d",
                           (int)health_ok, reason ? reason : "(none)", (int)err);
        if (err == ESP_OK) {
            boot_diag_persist_last_running(s_running_partition, true);
            boot_diag_persist_health(health_ok, s_health_reason, s_last_mark_valid_ms);
        }
    } else {
        ESP_LOGW(TAG, "Health check failed: marking invalid and rolling back: reason=%s",
                 reason ? reason : "(none)");
        syslog_client_warn("Health check failed: marking invalid and rolling back: reason=%s",
                            reason ? reason : "(none)");
        esp_err_t err = esp_ota_mark_app_invalid_rollback_and_reboot();
        ESP_LOGW(TAG, "Health check failed: invalid_rollback_and_reboot err=%d", (int)err);
        syslog_client_warn("Health check failed: invalid_rollback_and_reboot err=%d", (int)err);
        if (err != ESP_OK) {
            /* 1.3.0-rc9: rollback may fail (e.g. ESP_ERR_OTA_ROLLBACK_INVALID_STATE
             * when already on ota_0 with no previous image, "Rollback is not
             * possible"). Do NOT reboot/abort — persist health and leave the
             * device running. Only a successful rollback reboots. */
            ESP_LOGW(TAG, "Health check failed: rollback failed (err=%d), leaving device running (no reboot)",
                     (int)err);
            syslog_client_warn("Health check failed: rollback failed (err=%d), leaving device running (no reboot)",
                               (int)err);
            boot_diag_persist_health(health_ok, s_health_reason, s_last_mark_valid_ms);
        }
    }
}

static uint32_t health_panic_generation_snapshot(void)
{
    panic_ram_record_t ram;
    if (boot_diag_panic_ram_get(&ram)) return ram.generation;
    return 0;
}

static bool health_panic_increased(uint32_t baseline_generation)
{
    panic_ram_record_t ram;
    if (!boot_diag_panic_ram_get(&ram)) return false;
    return ram.generation > baseline_generation;
}

static void health_check_task(void *arg)
{
    (void)arg;
    uint64_t start_ms = app_now_ms();
    uint32_t panic_baseline = health_panic_generation_snapshot();
    ESP_LOGI(TAG, "Health check started (poll+MQTT, fallback %d ms, panic_baseline=%u)",
             HEALTH_FALLBACK_MS, panic_baseline);
    syslog_client_info("Health check started (poll+MQTT, fallback %d ms, panic_baseline=%u)",
                       HEALTH_FALLBACK_MS, panic_baseline);
    while (!s_health_check_done) {
        uint64_t now = app_now_ms();
        uint32_t poll_successes = 0;
        uint32_t poll_count = 0;
        uint32_t poll_failures = 0;
        uint32_t failure_count = 0;
        if (g_state) {
            app_state_take_lock();
            poll_successes = g_state->growatt.poll_successes;
            poll_count = g_state->growatt.poll_count;
            poll_failures = g_state->growatt.poll_failures;
            failure_count = g_state->growatt.failure_count;
            app_state_give_lock();
        }
        bool mqtt_enabled = mqtt_client_health_enabled();
        bool mqtt_connected = mqtt_client_is_connected();
        bool panic_increased = health_panic_increased(panic_baseline);
        if (panic_increased) {
            /* A panic was captured since the health check started — not
             * a graceful timeout. Mark invalid; do not mark valid. */
            boot_diag_mark_valid(false, "panic captured during health check");
            s_health_check_done = true;
            break;
        }
        if (poll_successes > 0 && (!mqtt_enabled || mqtt_connected)) {
            boot_diag_mark_valid(true, "first successful poll + MQTT connected");
            s_health_check_done = true;
            break;
        }
        if (poll_successes > 0 && mqtt_enabled && now - start_ms >= HEALTH_POLL_MQTT_WAIT_MS) {
            boot_diag_mark_valid(true, "poll ok, MQTT fallback (not connected)");
            s_health_check_done = true;
            break;
        }
        /* 1.3.0-rc9: graceful no-inverter health. poll_failures > 0
         * means poll_once() completed with failed chunks (Response
         * timeout, raw=0 bytes, failure_count increasing) — the device
         * is alive, polling is running, and MQTT is connected (or not
         * required). This is not a crash and must not trigger a rollback
         * loop. Mark valid only when no panic was captured since boot. */
        if (poll_failures > 0 && failure_count > 0 && (!mqtt_enabled || mqtt_connected)) {
            boot_diag_mark_valid(true, "graceful no-inverter poll timeout + MQTT connected");
            s_health_check_done = true;
            break;
        }
        if (now - start_ms >= HEALTH_FALLBACK_MS) {
            boot_diag_mark_valid(false, "fallback: no successful poll (or MQTT) after 60 s");
            s_health_check_done = true;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    /* 1.3.0-rc9: never return from this task — a return aborts the task
     * (FreeRTOS "should not return") and panics (IllegalInstruction
     * pc=0x40383e8c, as in rc8). Delete self exactly once after marking.
     * boot_diag_mark_valid() is idempotent (s_mark_valid_done guard). */
    vTaskDelete(NULL);
}

void boot_diag_start_health_check(void)
{
    if (s_health_check_started) return;
    s_health_check_started = true;
    BaseType_t ret = xTaskCreate(health_check_task, "health_check", HEALTH_CHECK_STACK, NULL,
                                 HEALTH_CHECK_PRIORITY, NULL);
    if (ret != pdPASS) {
        ESP_LOGE(TAG, "Health check task creation failed: %d — falling back to immediate mark", (int)ret);
        syslog_client_error("Health check task creation failed: %d — falling back to immediate mark", (int)ret);
        boot_diag_mark_valid(false, "fallback: health task creation failed");
    } else {
        ESP_LOGI(TAG, "Health check task created (priority %d stack %d)", HEALTH_CHECK_PRIORITY, HEALTH_CHECK_STACK);
        syslog_client_info("Health check task created (priority %d stack %d)", HEALTH_CHECK_PRIORITY, HEALTH_CHECK_STACK);
    }
}

void boot_diag_get_info(boot_diag_info_t *out)
{
    if (!out) return;
    out->boot_count = s_boot_count;
    out->rollback_count = s_rollback_count;
    strncpy(out->running_partition, s_running_partition, sizeof(out->running_partition)-1);
    out->ota_state = s_ota_state;
    out->mark_valid_done = s_mark_valid_done;
    out->health_ok = s_health_ok;
    strncpy(out->health_reason, s_health_reason, sizeof(out->health_reason)-1);
    out->last_boot_ms = s_boot_count ? app_now_ms() : 0;
    out->last_mark_valid_ms = s_last_mark_valid_ms;
}
