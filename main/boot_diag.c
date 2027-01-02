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
#include <stdatomic.h>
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

/* Distinguish a complete capture from an acknowledged one. Neither magic
 * matches the old RTC layout, which replayed even stale records on boot. */
#define PANIC_RAM_MAGIC 0x50414E31u
#define PANIC_RAM_SAVED 0x50414E32u
static volatile panic_ram_record_t s_panic_ram RTC_NOINIT_ATTR;

/* One versioned NVS value: a reset cannot expose a new count with the
 * previous reason/PC, or vice versa. Never merge partial legacy keys. */
#define PANIC_KEY "panic_v1"
_Static_assert(sizeof(PANIC_KEY) <= NVS_KEY_NAME_MAX_SIZE, "panic key too long");
typedef struct {
    uint32_t count, generation, pc, sp;
    int32_t core, exception;
    char reason[64], description[64];
} panic_blob_v1_t;
_Static_assert(sizeof(panic_blob_v1_t) == 152, "change key for new panic format");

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
static bool s_panic_saved_this_boot;

/* One writer per slot. Limit the watermark scan (linear in unused stack)
 * even when the syslog queue is full or polling is disabled. ESP-IDF on
 * Xtensa reports bytes, not 32-bit words. Store +1 to distinguish zero
 * bytes remaining from a task that has not reported yet. */
static atomic_uint s_stack_hwm[BOOT_STACK_COUNT];

void boot_diag_sample_stack(boot_stack_task_t task)
{
    static TickType_t last[BOOT_STACK_COUNT];
    if ((unsigned)task >= BOOT_STACK_COUNT) return;
    TickType_t now = xTaskGetTickCount();
    if (now - last[task] < pdMS_TO_TICKS(5000) &&
        atomic_load_explicit(&s_stack_hwm[task], memory_order_relaxed)) return;
    last[task] = now;
    atomic_store_explicit(&s_stack_hwm[task], uxTaskGetStackHighWaterMark(NULL) + 1,
                          memory_order_relaxed);
}

int boot_diag_stack_hwm_bytes(boot_stack_task_t task)
{
    if ((unsigned)task >= BOOT_STACK_COUNT) return -1;
    return (int)atomic_load_explicit(&s_stack_hwm[task], memory_order_relaxed) - 1;
}

static void panic_copy_text(volatile char *dst, size_t cap, const char *src)
{
    size_t i = 0;
    if (src) {
        while (i + 1 < cap && src[i]) {
            dst[i] = src[i];
            i++;
        }
    }
    while (i < cap) dst[i++] = '\0';
}

/* Capture a panic in volatile RAM only. ISR-safe: no locks, no heap,
 * no scheduler, no NVS, no g_state/mqtt/polling calls. Reads only
 * panic_info_t fields (reason, description, core, addr, frame,
 * exception). pc = pi->addr (safe: the original handler does the same
 * via panic_get_address); sp = frame->a1 (previous sp) if frame non-null. */
void boot_diag_panic_ram_capture(const void *info)
{
    const panic_info_t *pi = (const panic_info_t *)info;
    if (!pi) return;
    uint32_t magic = s_panic_ram.magic;
    s_panic_ram.magic = 0;
    if (magic != PANIC_RAM_MAGIC && magic != PANIC_RAM_SAVED) {
        s_panic_ram.generation = 0;
        s_panic_ram.base_count = UINT32_MAX;
    }
    s_panic_ram.generation++;
    panic_copy_text(s_panic_ram.reason, sizeof(s_panic_ram.reason), pi->reason);
    /* For abort()/assert()/stack overflow the original handler replaces the
     * generic "Exception was unhandled." with this text, but only after this
     * wrapper has run. Record it here or the cause is lost. */
    const char *desc = (g_panic_abort && g_panic_abort_details) ? g_panic_abort_details : pi->description;
    panic_copy_text(s_panic_ram.description, sizeof(s_panic_ram.description), desc);
    s_panic_ram.core = pi->core;
    s_panic_ram.pc = pi->addr ? (uint32_t)(uintptr_t)pi->addr : 0;
    s_panic_ram.sp = pi->frame ? ((XtExcFrame *)pi->frame)->a1 : 0;
    s_panic_ram.exception = (int)pi->exception;
    s_panic_ram.valid = true;
    s_panic_ram.magic = PANIC_RAM_MAGIC; /* publish last */
}

bool boot_diag_panic_ram_get(panic_ram_record_t *out)
{
    if (!out) return false;
    uint32_t magic = s_panic_ram.magic;
    if ((magic != PANIC_RAM_MAGIC && magic != PANIC_RAM_SAVED) ||
        !s_panic_ram.valid || !s_panic_ram.generation) return false;
    *out = s_panic_ram;
    out->reason[sizeof(out->reason) - 1] = '\0';
    out->description[sizeof(out->description) - 1] = '\0';
    return true;
}

static void panic_cache(const panic_blob_v1_t *blob)
{
    panic_record_t *rec = &s_last_panic_cached;
    rec->panic_count = blob->count;
    rec->generation = blob->generation;
    rec->pc = blob->pc;
    rec->sp = blob->sp;
    rec->core = blob->core;
    rec->exception = blob->exception;
    memcpy(rec->reason, blob->reason, sizeof(rec->reason));
    memcpy(rec->description, blob->description, sizeof(rec->description));
    rec->valid = true;
}

/* Boot only. Pin the durable baseline in RTC *before* writing flash.
 * A reset between set/commit and acknowledgement then targets exactly
 * the same count. If RTC was lost, the first capture starts at generation
 * one relative to the durable count, not the previous RTC generation.
 * Multiple captures before a successful write retain the latest details
 * and account for each capture. Never assume a read failure means zero. */
esp_err_t boot_diag_panic_ram_persist(void)
{
    memset(&s_last_panic_cached, 0, sizeof(s_last_panic_cached));
    panic_ram_record_t *ram = &s_ram_panic_cached;
    s_ram_panic_cached_valid = s_panic_ram.magic == PANIC_RAM_MAGIC && boot_diag_panic_ram_get(ram);
    s_panic_saved_this_boot = false;
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    panic_blob_v1_t blob = {0};
    size_t size = sizeof(blob);
    err = nvs_get_blob(h, PANIC_KEY, &blob, &size);
    if (err == ESP_OK) {
        if (size != sizeof(blob) || !blob.count || !blob.generation ||
            blob.generation > blob.count || blob.reason[sizeof(blob.reason) - 1] ||
            blob.description[sizeof(blob.description) - 1]) {
            err = ESP_ERR_INVALID_STATE;
            goto done;
        }
        panic_cache(&blob);
    } else if (err == ESP_ERR_NVS_NOT_FOUND) {
        err = ESP_OK;
    } else {
        goto done;
    }
    if (!s_ram_panic_cached_valid) goto done;
    if (ram->base_count == UINT32_MAX) {
        ram->base_count = s_last_panic_cached.panic_count;
        s_panic_ram.base_count = ram->base_count;
    }
    if (ram->generation > UINT32_MAX - ram->base_count) {
        err = ESP_ERR_INVALID_STATE;
        goto done;
    }
    uint32_t target = ram->base_count + ram->generation;
    if (target > s_last_panic_cached.panic_count) {
        blob.count = target;
        blob.generation = ram->generation;
        blob.pc = ram->pc;
        blob.sp = ram->sp;
        blob.core = ram->core;
        blob.exception = ram->exception;
        memcpy(blob.reason, ram->reason, sizeof(blob.reason));
        memcpy(blob.description, ram->description, sizeof(blob.description));
        err = nvs_set_blob(h, PANIC_KEY, &blob, sizeof(blob));
        if (err == ESP_OK) err = nvs_commit(h);
        if (err != ESP_OK) goto done;
        panic_cache(&blob);
        s_panic_saved_this_boot = true;
    } else {
        s_ram_panic_cached_valid = false; /* already durable; don't replay */
    }
    s_panic_ram.magic = PANIC_RAM_SAVED;
done:
    nvs_close(h);
    return err;
}

void boot_diag_get_last_panic(panic_record_t *out)
{
    if (out) *out = s_last_panic_cached;
}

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
    static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
    multi_heap_info_t heap;
    heap_caps_get_info(&heap, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    uint64_t now = app_now_ms();
    /* Heartbeat and polling can run on different cores. Only the RTC
     * stores are protected; never call the allocator under the mux. */
    portENTER_CRITICAL(&mux);
    s_breadcrumb.magic = 0;
    s_breadcrumb.uptime_ms = now;
    s_breadcrumb.free_heap = heap.total_free_bytes;
    s_breadcrumb.largest_free = heap.largest_free_block;
    if (action && action[0]) {
        panic_copy_text(s_breadcrumb.action, sizeof(s_breadcrumb.action), action);
    }
    s_breadcrumb.seq++;
    s_breadcrumb.magic = BOOT_BREADCRUMB_MAGIC;
    portEXIT_CRITICAL(&mux);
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
    esp_reset_reason_t reason = esp_reset_reason();
    s_reset_reason = (int)reason;
    if (reason == ESP_RST_POWERON) {
        s_panic_ram.magic = 0;
        s_breadcrumb.magic = 0;
    }
    breadcrumb_snapshot_prev();
    memset((void *)&s_breadcrumb, 0, sizeof(s_breadcrumb));
    boot_diag_breadcrumb_update("boot");
    s_ram_persist_err = boot_diag_panic_ram_persist();
    if (s_ram_persist_err != ESP_OK) {
        ESP_LOGW(TAG, "panic storage failed: %d", s_ram_persist_err);
    }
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
    if (s_ram_panic_cached_valid) {
        const panic_ram_record_t *ram = &s_ram_panic_cached;
        ESP_LOGE(TAG, "Last panic (RAM): reason=%s desc=%s core=%d pc=0x%08x sp=0x%08x exc=%d generation=%u",
                 ram->reason[0] ? ram->reason : "(none)", ram->description[0] ? ram->description : "(none)",
                 ram->core, (unsigned)ram->pc, (unsigned)ram->sp, ram->exception, (unsigned)ram->generation);
    }
    if (!s_ram_panic_cached_valid &&
        (reason == ESP_RST_PANIC || reason == ESP_RST_TASK_WDT || reason == ESP_RST_INT_WDT)) {
        ESP_LOGW(TAG, "Boot after %s with no new panic capture", boot_diag_reset_reason_str(reason));
    }
    const panic_record_t *last = &s_last_panic_cached;
    if (last->valid) {
        ESP_LOGI(TAG, "Panic history: count=%u pc=0x%08x reason=%s saved_this_boot=%d",
                 (unsigned)last->panic_count, (unsigned)last->pc,
                 last->reason[0] ? last->reason : "(none)", (int)s_panic_saved_this_boot);
    }
    if (s_prev_breadcrumb_valid) {
        ESP_LOGW(TAG, "Prev breadcrumb: seq=%u uptime=%llu heap=%u largest=%u action=%s",
                 s_prev_breadcrumb.seq, (unsigned long long)s_prev_breadcrumb.uptime_ms,
                 s_prev_breadcrumb.free_heap, s_prev_breadcrumb.largest_free,
                 s_prev_breadcrumb.action[0] ? s_prev_breadcrumb.action : "(none)");
    }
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

    if (s_ram_panic_cached_valid) {
        const panic_ram_record_t *ram = &s_ram_panic_cached;
        ESP_LOGE(TAG, "boot_diag: RAM panic gen=%u pc=0x%08x core=%d exc=%d",
                 (unsigned)ram->generation, (unsigned)ram->pc, ram->core, ram->exception);
        syslog_client_error("boot_diag: RAM panic gen=%u pc=0x%08x",
                            (unsigned)ram->generation, (unsigned)ram->pc);
        syslog_client_error("boot_diag: RAM panic reason=%.40s",
                            ram->reason[0] ? ram->reason : "(none)");
        syslog_client_error("boot_diag: RAM panic core=%d exc=%d sp=0x%08x",
                            ram->core, ram->exception, (unsigned)ram->sp);
    } else if (s_reset_reason == ESP_RST_PANIC || s_reset_reason == ESP_RST_TASK_WDT ||
               s_reset_reason == ESP_RST_INT_WDT) {
        ESP_LOGW(TAG, "boot_diag: %s reset, no new panic capture", reason_str);
        syslog_client_warn("boot_diag: %s reset, no new panic capture", reason_str);
    }
    if (s_last_panic_cached.valid) {
        syslog_client_info("boot_diag: panic history count=%u pc=0x%08x saved_this_boot=%d",
                           (unsigned)s_last_panic_cached.panic_count, (unsigned)s_last_panic_cached.pc,
                           (int)s_panic_saved_this_boot);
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
    memcpy(out->running_partition, s_running_partition, sizeof(out->running_partition));
    out->ota_state = s_ota_state;
    out->mark_valid_done = s_mark_valid_done;
    out->health_ok = s_health_ok;
    memcpy(out->health_reason, s_health_reason, sizeof(out->health_reason));
    out->last_boot_ms = s_boot_count ? app_now_ms() : 0;
    out->last_mark_valid_ms = s_last_mark_valid_ms;
    out->reset_reason = s_reset_reason;
    out->panic_storage_err = s_ram_persist_err;
    out->panic_saved_this_boot = s_panic_saved_this_boot;
}
