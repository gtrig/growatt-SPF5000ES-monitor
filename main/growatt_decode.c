#include "growatt_decode.h"
#include <string.h>
#include <stdio.h>

void growatt_state_init(growatt_state_t *state)
{
    memset(state, 0, sizeof(*state));
    state->input_valid = false;
    state->holding_valid = false;
    state->holding_ext_valid = false;
    state->modbus_online = false;
    state->last_error[0] = '\0';
    state->last_request_hex[0] = '\0';
    state->last_response_hex[0] = '\0';
}

const char *growatt_system_status_text(uint16_t status)
{
    switch (status) {
        case 0: return "Standby";
        case 1: return "PV & Grid Supporting Loads";
        case 2: return "Battery Discharging";
        case 3: return "Fault";
        case 4: return "Flash";
        case 5: return "PV Charging";
        case 6: return "Grid Charging";
        case 7: return "PV & Grid Charging";
        case 8: return "PV & Grid Charging + Bypass";
        case 9: return "PV Charging + Bypass";
        case 10: return "Grid Charging + Bypass";
        case 11: return "Bypass";
        case 12: return "PV Charging + Discharge";
        default: return "Unknown";
    }
}

float growatt_input_value_u16_scaled(const growatt_state_t *state, uint16_t index, float scale)
{
    if (index < 128 && state->input_valid) {
        return (float)state->input[index] * scale;
    }
    return 0.0f;
}

uint32_t growatt_input_u32(const growatt_state_t *state, uint16_t hi_index)
{
    if (hi_index < 127 && state->input_valid) {
        return ((uint32_t)state->input[hi_index] << 16) | state->input[hi_index + 1];
    }
    return 0;
}

const char *growatt_battery_type_text(uint16_t type)
{
    switch (type) {
        case 0: return "AGM";
        case 1: return "Flooded";
        case 2: return "User-Defined";
        case 3: return "Lithium";
        case 4: return "User-Defined 2";
        default: return "Unknown";
    }
}

const char *growatt_output_config_text(uint16_t value)
{
    switch (value) {
        case 0: return "Solar battery utility (SBU)";
        case 1: return "Solar first";
        case 2: return "Utility first";
        case 3: return "Solar utility battery (SUB)";
        default: return "Unknown";
    }
}

const char *growatt_charge_config_text(uint16_t value)
{
    switch (value) {
        case 0: return "Solar first";
        case 1: return "Solar and utility";
        case 2: return "Only solar";
        default: return "Unknown";
    }
}
