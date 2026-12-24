#pragma once
#include "growatt_decode.h"
#include "growatt_modbus.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define MAX_LOG_LINES 32

typedef struct {
    growatt_state_t growatt;
    modbus_client_t modbus;
    SemaphoreHandle_t mutex;
    char log_lines[MAX_LOG_LINES][128];
    int log_head;
    int log_count;
} app_state_t;

extern app_state_t *g_state;

/* Polling control: set false to halt UART/Modbus activity (e.g. during OTA).
 * The polling task checks this every 100 ms and poll_once() refuses to run. */
extern volatile bool s_polling_enabled;
extern volatile bool s_poll_requested;

void polling_start(void);
void polling_stop(void);
void polling_request_once(void);
bool polling_is_enabled(void);

void app_state_init(void);
void app_state_log(const char *fmt, ...);
void app_state_take_lock(void);
void app_state_give_lock(void);
