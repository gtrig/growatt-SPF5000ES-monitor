#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "nimble/ble.h"

#define JK_BMS_MAX_CELLS 32
#define JK_BMS_MAX_TEMP_SENSORS 5
#define JK_BMS_MAX_SCAN_DEVICES 16

typedef struct {
    ble_addr_t addr;
    char mac[18];
    char name[32];
    int8_t rssi;
    bool has_ffe0;
    uint32_t last_seen_ms;
} jk_bms_scan_entry_t;

typedef struct {
    bool online;
    char mac[18];
    char name[32];
    char hw_version[16];
    char sw_version[16];
    uint8_t cell_count;
    float cell_voltages[JK_BMS_MAX_CELLS];
    float avg_cell_voltage;
    float delta_cell_voltage;
    uint8_t max_cell_num;
    uint8_t min_cell_num;
    float cell_resistances[JK_BMS_MAX_CELLS];
    float mos_temp;
    float temp_sensors[JK_BMS_MAX_TEMP_SENSORS];
    float battery_voltage;
    float battery_current;
    float battery_power;
    int32_t errors_bitmask;
    int16_t balance_current_mA;
    uint8_t balancing_action; // 0 off, 1 charging, 2 discharging
    uint8_t soc;
    uint32_t remaining_capacity_mAh;
    uint32_t nominal_capacity_mAh;
    uint32_t cycle_count;
    float soh;
    bool charge_mosfet;
    bool discharge_mosfet;
    float max_charge_current;
    float max_discharge_current;
    float cell_uvp;
    float cell_ovp;
    float nominal_capacity_ah;
    uint32_t total_runtime_s;
    int last_frame_type; // 1 settings, 2 cell, 3 device
    uint32_t last_update_ms;
} jk_bms_state_t;

typedef struct {
    bool enabled;
    bool connected;
    uint16_t conn_handle;
    uint16_t char_handle;
    uint16_t cccd_handle;
    uint8_t counter;
    char mac[18];
    jk_bms_state_t bms;
} jk_bms_ble_t;

void jk_bms_ble_init(jk_bms_ble_t *ble);
void jk_bms_ble_start_scan(void);
void jk_bms_ble_stop_scan(void);
bool jk_bms_ble_is_scanning(void);
uint8_t jk_bms_ble_get_scan_count(void);
esp_err_t jk_bms_ble_get_scan_devices(jk_bms_scan_entry_t *out, uint8_t max, uint8_t *count_out);
esp_err_t jk_bms_ble_connect_scan_index(int index);
void jk_bms_ble_clear_scan(void);
bool jk_bms_ble_is_connected(void);
void jk_bms_ble_connect_by_mac(const char *mac);
void jk_bms_ble_disconnect(void);
esp_err_t jk_bms_ble_send_cmd(uint8_t cmd);
esp_err_t jk_bms_ble_request_settings(void);
esp_err_t jk_bms_ble_request_device_info(void);
void jk_bms_ble_parse_frame(const uint8_t *data, size_t len);
uint8_t jk_bms_crc8(const uint8_t *data, size_t len);
void jk_bms_ble_task(void *arg);
/* NimBLE host task: must call nimble_port_run() (registered via
 * nimble_port_freertos_init). Separate from jk_bms_ble_task which
 * scans / re-requests frames. */
void jk_bms_host_task(void *arg);
