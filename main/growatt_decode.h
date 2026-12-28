#pragma once
#include <stdint.h>
#include <stdbool.h>

#define GROWATT_HOLDING_COUNT 113 /* 0-112: settings through battery equalization */

typedef struct {
    uint16_t input[128]; /* 0-97 polled in 45-word chunks; 98-127 reserved */
    uint16_t holding[GROWATT_HOLDING_COUNT];
    bool input_valid;
    bool holding_valid;
    bool holding_ext_valid; /* holding 45-112 */
    uint32_t poll_count;
    uint32_t failure_count;
    uint32_t poll_successes;
    uint32_t poll_failures;
    uint64_t last_poll_ms;
    uint64_t last_poll_duration_ms;
    uint64_t last_input_ms;
    uint64_t last_holding_ms;
    bool modbus_online;
    char last_error[128];
    char last_request_hex[64];
    char last_response_hex[384];
} growatt_state_t;

void growatt_state_init(growatt_state_t *state);

const char *growatt_system_status_text(uint16_t status);
float growatt_input_value_u16_scaled(const growatt_state_t *state, uint16_t index, float scale);
uint32_t growatt_input_u32(const growatt_state_t *state, uint16_t hi_index);
const char *growatt_battery_type_text(uint16_t type);
const char *growatt_output_config_text(uint16_t value);
const char *growatt_charge_config_text(uint16_t value);
