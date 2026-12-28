/* Panic capture for the inverter (1.3.0-rc6).
 *
 * Linker wrap: main/CMakeLists.txt sets "-Wl,--wrap=esp_panic_handler".
 * __wrap_esp_panic_handler runs before the original handler, in panic
 * context (interrupts disabled, scheduler stopped, cache enabled).
 *
 * 1.3.0-rc6 rewrite: the previous rc2/rc3 handler called
 * xTaskGetCurrentTaskHandle(), pcTaskGetName(), esp_timer_get_time(),
 * esp_get_free_internal_heap_size(), heap_caps_get_largest_free_block(),
 * polling_is_paused()/polling_is_enabled(), ota_finalize_ready(),
 * g_state access, mqtt_panic_connected(), boot_diag_get_last_panic()
 * (NVS read + locks) and boot_diag_save_panic_record() (NVS open/set/
 * commit, locks, retry). All of those can block for >15 s in panic
 * context and themselves trigger the interrupt watchdog during panic
 * handling (the rc3 loop: 2x "Interrupt wdt timeout on CPU0" in ~90 s,
 * first frame __wrap_esp_panic_handler at panic_capture.c:53).
 *
 * Now: read only panic_info_t fields, print via panic_print_str /
 * panic_print_dec / panic_print_hex only, store in a volatile static
 * RAM structure (boot_diag_panic_ram_capture()). No locks, no heap,
 * no scheduler, no NVS, no g_state/mqtt/polling calls. NVS persistence
 * is deferred to boot_diag_init() on the next boot.
 */
#include "esp_private/panic_internal.h"
#include "boot_diag.h"
#include <string.h>

extern void __real_esp_panic_handler(void *info);

static volatile bool s_panic_capture_in_progress = false;

void __wrap_esp_panic_handler(void *info)
{
    if (s_panic_capture_in_progress) {
        __real_esp_panic_handler(info);
        return;
    }
    s_panic_capture_in_progress = true;
    panic_info_t *pi = (panic_info_t *)info;
    if (!pi) {
        __real_esp_panic_handler(info);
        return;
    }
    boot_diag_panic_ram_capture(info);
    panic_print_str("\r\n=== ESPGrowatt panic capture (RAM only, rc8) ===\r\n");
    panic_print_str("reason: "); panic_print_str(pi->reason ? pi->reason : "(none)");
    panic_print_str(" desc: "); panic_print_str(pi->description ? pi->description : "(none)");
    panic_print_str("\r\ncore="); panic_print_dec(pi->core);
    panic_print_str(" addr=0x"); panic_print_hex((int)(uintptr_t)pi->addr);
    panic_print_str(" exception="); panic_print_dec((int)pi->exception);
    panic_print_str("\r\n");
    __real_esp_panic_handler(info);
}
