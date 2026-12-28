/* Boot diagnostics and deferred OTA health marking (display, 1.3.0-rc9).
 * Time-based health check: mark valid 15 s after startup (LVGL + net_task
 * + Wi-Fi). A panic before 15 s rolls back. The health task never returns
 * (vTaskDelete(NULL) after marking, as in rc9 inverter) — returning
 * aborted the task in rc8. Fallback: if health task cannot be created,
 * mark immediately with warning. Panic capture via
 * __wrap_esp_panic_handler() in panic_capture.c.
 */
#include "boot_diag.h"
#include "settings.h"
#include "syslog_client.h"
#include "esp_private/panic_internal.h"
#include "esp_attr.h"
#include "xtensa_context.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "boot_diag";
static const char *NS = "lcdmon";

#define HEALTH_DELAY_MS 15000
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

/* Volatile RAM panic record (1.3.0-rc6). RTC_NOINIT_ATTR places it in
 * .rtc_noinit — survives reboot (normal .bss is cleared on reset). */
#define PANIC_RAM_MAGIC 0xA5A5A5A5u
static volatile panic_ram_record_t s_panic_ram RTC_NOINIT_ATTR;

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
    if (s_panic_ram.magic != PANIC_RAM_MAGIC || s_panic_ram.generation == 0) return false;
    *out = *(panic_ram_record_t *)&s_panic_ram;
    return true;
}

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

/* 1.3.0-rc6: panic NVS write moved out of panic context into boot_diag_panic_ram_persist() above. */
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
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    esp_err_t state_err = ESP_FAIL;
    if (running) state_err = esp_ota_get_state_partition(running, &state);
    s_ota_state = (state_err == ESP_OK) ? (int)state : -1;
    s_boot_count = boot_diag_load_boot_count() + 1;
    s_rollback_count = boot_diag_load_rollback_count();
    char last_running[16] = {0};
    bool last_mark_valid = false;
    boot_diag_load_last_running(last_running, sizeof(last_running), &last_mark_valid);
    if (last_running[0] && running && strcmp(last_running, running->label) != 0 && !last_mark_valid) {
        s_rollback_count++;
        ESP_LOGW(TAG, "Rollback detected: last_running=%s last_mark_valid=%d current=%s boot_count=%u rollback_count=%u",
                 last_running, (int)last_mark_valid, running->label, s_boot_count, s_rollback_count);
        syslog_client_warn("Rollback detected: last_running=%s last_mark_valid=%d current=%s boot_count=%u rollback_count=%u",
                            last_running, (int)last_mark_valid, running->label, s_boot_count, s_rollback_count);
        boot_diag_persist_rollback_count(s_rollback_count);
    }
    if (running) strncpy(s_running_partition, running->label, sizeof(s_running_partition)-1);
    boot_diag_persist_boot_count(s_boot_count);
    boot_diag_persist_last_running(s_running_partition[0] ? s_running_partition : "unknown", false);
    esp_reset_reason_t reason = esp_reset_reason();
    if (s_ota_state == ESP_OTA_IMG_PENDING_VERIFY) {
        ESP_LOGW(TAG, "PENDING_VERIFY image on boot (ota_state=%d): health check required before mark valid", s_ota_state);
        syslog_client_warn("PENDING_VERIFY image on boot (ota_state=%d): health check required before mark valid", s_ota_state);
    }
    ESP_LOGI(TAG, "Boot: running=%s next=%s ota_state=%s(%d) boot_count=%u rollback_count=%u reset_reason=%d last_mark_valid=%d",
             running ? running->label : "unknown", next ? next->label : "none",
             ota_state_name(s_ota_state), s_ota_state, s_boot_count, s_rollback_count, (int)reason, (int)last_mark_valid);
    syslog_client_info("Boot: running=%s next=%s ota_state=%s(%d) boot_count=%u rollback_count=%u reset_reason=%d last_mark_valid=%d",
                       running ? running->label : "unknown", next ? next->label : "none",
                       ota_state_name(s_ota_state), s_ota_state, s_boot_count, s_rollback_count, (int)reason, (int)last_mark_valid);
    /* 1.3.0-rc6: defer RAM panic persistence to normal boot context. */
    panic_ram_record_t ram_panic;
    if (boot_diag_panic_ram_get(&ram_panic)) {
        esp_err_t persist_err = boot_diag_panic_ram_persist();
        if (persist_err != ESP_OK) {
            ESP_LOGW(TAG, "panic_ram_persist failed: %d", (int)persist_err);
            syslog_client_warn("panic_ram_persist failed: %d", (int)persist_err);
        }
        ESP_LOGE(TAG, "Last panic (RAM): reason=%s desc=%s core=%d pc=0x%08x sp=0x%08x exc=%d generation=%u",
                 ram_panic.reason[0] ? ram_panic.reason : "(none)",
                 ram_panic.description[0] ? ram_panic.description : "(none)",
                 ram_panic.core, ram_panic.pc, ram_panic.sp, ram_panic.exception, ram_panic.generation);
        syslog_client_error("Last panic (RAM): reason=%s desc=%s core=%d pc=0x%08x sp=0x%08x exc=%d generation=%u",
                            ram_panic.reason[0] ? ram_panic.reason : "(none)",
                            ram_panic.description[0] ? ram_panic.description : "(none)",
                            ram_panic.core, ram_panic.pc, ram_panic.sp, ram_panic.exception, ram_panic.generation);
    }
    panic_record_t last_panic;
    panic_load_record(&last_panic);
    if (last_panic.valid) {
        ESP_LOGE(TAG, "Last panic: reason=%s desc=%s task=%s core=%d pc=0x%08x sp=0x%08x exc=%d uptime=%llu heap=%u largest=%u ota=%d wifi=%d mqtt=%d polling_paused=%d poll_enabled=%d count=%u",
                 last_panic.reason[0] ? last_panic.reason : "(none)",
                 last_panic.description[0] ? last_panic.description : "(none)",
                 last_panic.task[0] ? last_panic.task : "(none)", last_panic.core,
                 last_panic.pc, last_panic.sp, last_panic.exception,
                 (unsigned long long)last_panic.uptime_ms, last_panic.free_heap, last_panic.largest_free,
                 (int)last_panic.ota_active, (int)last_panic.wifi_active, (int)last_panic.mqtt_active,
                 (int)last_panic.polling_paused, (int)last_panic.polling_enabled, last_panic.panic_count);
        syslog_client_error("Last panic: reason=%s desc=%s task=%s core=%d pc=0x%08x sp=0x%08x exc=%d uptime=%llu heap=%u largest=%u ota=%d wifi=%d mqtt=%d polling_paused=%d poll_enabled=%d count=%u",
                            last_panic.reason[0] ? last_panic.reason : "(none)",
                            last_panic.description[0] ? last_panic.description : "(none)",
                            last_panic.task[0] ? last_panic.task : "(none)", last_panic.core,
                            last_panic.pc, last_panic.sp, last_panic.exception,
                            (unsigned long long)last_panic.uptime_ms, last_panic.free_heap, last_panic.largest_free,
                            (int)last_panic.ota_active, (int)last_panic.wifi_active, (int)last_panic.mqtt_active,
                            (int)last_panic.polling_paused, (int)last_panic.polling_enabled, last_panic.panic_count);
    } else if (reason == ESP_RST_PANIC || reason == ESP_RST_TASK_WDT) {
        ESP_LOGW(TAG, "Boot after panic/watchdog reset (reason=%d) with no persisted panic record", (int)reason);
        syslog_client_warn("Boot after panic/watchdog reset (reason=%d) with no persisted panic record", (int)reason);
    } else if (reason == ESP_RST_SW) {
        ESP_LOGI(TAG, "Clean restart (esp_restart, reason=%d)", (int)reason);
        syslog_client_info("Clean restart (esp_restart, reason=%d)", (int)reason);
    }
}

void boot_diag_mark_valid(bool health_ok, const char *reason)
{
    if (s_mark_valid_done) return;
    s_mark_valid_done = true;
    s_health_ok = health_ok;
    if (reason) strncpy(s_health_reason, reason, sizeof(s_health_reason)-1);
    s_last_mark_valid_ms = (uint64_t)(esp_timer_get_time() / 1000);
    /* 1.3.0-rc6: health_ok=false must NOT mark the image valid. */
    if (health_ok) {
        esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
        ESP_LOGI(TAG, "Deferred mark valid: health_ok=%d reason=%s err=%d", (int)health_ok, reason ? reason : "(none)", (int)err);
        syslog_client_info("Deferred mark valid: health_ok=%d reason=%s err=%d", (int)health_ok, reason ? reason : "(none)", (int)err);
        if (err == ESP_OK) {
            boot_diag_persist_last_running(s_running_partition, true);
            boot_diag_persist_health(health_ok, s_health_reason, s_last_mark_valid_ms);
        }
    } else {
        ESP_LOGW(TAG, "Health check failed: marking invalid and rolling back: reason=%s", reason ? reason : "(none)");
        syslog_client_warn("Health check failed: marking invalid and rolling back: reason=%s", reason ? reason : "(none)");
        esp_err_t err = esp_ota_mark_app_invalid_rollback_and_reboot();
        ESP_LOGW(TAG, "Health check failed: invalid_rollback_and_reboot err=%d", (int)err);
        syslog_client_warn("Health check failed: invalid_rollback_and_reboot err=%d", (int)err);
        if (err != ESP_OK) {
            /* 1.3.0-rc9: rollback may fail (ESP_ERR_OTA_ROLLBACK_INVALID_STATE
             * / "Rollback is not possible"). Do NOT reboot/abort — persist
             * health and leave the device running. Only a successful
             * rollback reboots. */
            ESP_LOGW(TAG, "Health check failed: rollback failed (err=%d), leaving device running (no reboot)",
                     (int)err);
            syslog_client_warn("Health check failed: rollback failed (err=%d), leaving device running (no reboot)",
                               (int)err);
            boot_diag_persist_health(health_ok, s_health_reason, s_last_mark_valid_ms);
        }
    }
}

static void health_check_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(HEALTH_DELAY_MS));
    boot_diag_mark_valid(true, "time-based health check (15 s after startup)");
    /* 1.3.0-rc9: never return — delete self exactly once after marking.
     * boot_diag_mark_valid() is idempotent (s_mark_valid_done guard). */
    vTaskDelete(NULL);
}

void boot_diag_start_health_check(void)
{
    BaseType_t ret = xTaskCreate(health_check_task, "health_check", HEALTH_CHECK_STACK, NULL, HEALTH_CHECK_PRIORITY, NULL);
    if (ret != pdPASS) {
        ESP_LOGE(TAG, "Health check task creation failed: %d — falling back to immediate mark", (int)ret);
        syslog_client_error("Health check task creation failed: %d — falling back to immediate mark", (int)ret);
        boot_diag_mark_valid(false, "fallback: health task creation failed");
    } else {
        ESP_LOGI(TAG, "Health check task created (priority %d stack %d, delay %d ms)", HEALTH_CHECK_PRIORITY, HEALTH_CHECK_STACK, HEALTH_DELAY_MS);
        syslog_client_info("Health check task created (priority %d stack %d, delay %d ms)", HEALTH_CHECK_PRIORITY, HEALTH_CHECK_STACK, HEALTH_DELAY_MS);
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
    out->last_boot_ms = s_boot_count ? (uint64_t)(esp_timer_get_time() / 1000) : 0;
    out->last_mark_valid_ms = s_last_mark_valid_ms;
}
