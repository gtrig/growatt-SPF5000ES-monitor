#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"

void tcp_debug_start(void);
void tcp_debug_send_log(const char *fmt, ...);
