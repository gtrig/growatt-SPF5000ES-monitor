/* Panic capture for the display (1.3.0-rc6, parity).
 * Same __wrap_esp_panic_handler pattern as the inverter, NVS "lcdmon".
 * RAM-only capture; NVS persistence deferred to boot_diag_init().
 * No ESP_LOG / locks / scheduler / heap in panic context — panic_print_str only.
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
    panic_print_str("\r\n=== ESPGrowattDisplay panic capture (RAM only, rc8) ===\r\n");
    panic_print_str("reason: "); panic_print_str(pi->reason ? pi->reason : "(none)");
    panic_print_str(" desc: "); panic_print_str(pi->description ? pi->description : "(none)");
    panic_print_str("\r\ncore="); panic_print_dec(pi->core);
    panic_print_str(" addr=0x"); panic_print_hex((int)(uintptr_t)pi->addr);
    panic_print_str(" exception="); panic_print_dec((int)pi->exception);
    panic_print_str("\r\n");
    __real_esp_panic_handler(info);
}
