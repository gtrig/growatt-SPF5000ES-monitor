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
    uint64_t last_seen_ms;
} jk_bms_scan_entry_t;

typedef struct {
    bool online;
    char mac[18];
    char name[32];
    char hw_version[16];
    char sw_version[16];
    uint8_t cell_count;
    bool cell_count_clamped;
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
    bool settings_valid;
    float max_charge_current;
    float max_discharge_current;
    float max_balance_current;
    float cell_uvp;
    float cell_uvpr;
    float cell_ovp;
    float cell_ovpr;
    float balance_trigger;
    float balance_start;
    float soc100_voltage;
    float soc0_voltage;
    float request_charge_voltage;
    float request_float_voltage;
    float power_off_voltage;
    float nominal_capacity_ah;
    bool charge_enabled;
    bool discharge_enabled;
    bool balancer_enabled;
    bool heating_enabled;
    bool disable_temp_sensors;
    bool display_always_on;
    bool smart_sleep_enabled;
    bool disable_pcl_module;
    bool timed_stored_data;
    bool charging_float_mode;
    bool emergency_button_trigger;
    bool dry_contact_intermittent;
    bool discharge_ocp2_enabled;
    bool discharge_ocp3_enabled;
    bool gps_locked_charging;
    bool gps_locked_discharging;
    bool emergency_enabled;
    bool device_info_valid;
    uint8_t supported_commands[32];
    float smart_sleep_voltage;
    float charge_ocp_delay_s;
    float charge_ocp_recovery_s;
    float discharge_ocp_delay_s;
    float discharge_ocp_recovery_s;
    float scp_recovery_s;
    float scp_delay_us;
    float charge_otp;
    float charge_otpr;
    float discharge_otp;
    float discharge_otpr;
    float charge_utp;
    float charge_utpr;
    float discharge_utp;
    float discharge_utpr;
    float mosfet_otp;
    float mosfet_otpr;
    float precharge_time_s;
    float heating_start_temp;
    float heating_stop_temp;
    float smart_sleep_hours;
    float request_charge_time_h;
    float request_float_time_h;
    float emergency_duration_min;
    float rebulk_soc;
    uint16_t emergency_countdown_s;
    uint32_t total_runtime_s;
    int last_frame_type; // 1 settings, 2 cell, 3 device
    uint64_t last_update_ms;
    uint64_t last_cell_ms; // 0 until a verified 0x02 arrives on this connection
    /* Trend-only estimate computed on the inverter from a RAM ring
     * buffer of 0x02 samples (see jk_bms_trend_update() in
     * jk_bms_ble.c). time_to_full_h / time_to_empty_h may be a
     * provisional slope once >= 2 samples, a non-zero span,
     * |slope| >= 0.1 %/h, and fresh data exist; -1.0f = no estimate
     * for that direction. Non-finite or absurd hours (> 1000 h) are
     * rejected. MQTT publishes these hour fields while JK is
     * fresh (including provisional hours and -1 / -1 when there is
     * no estimate). trend_valid remains the strict confidence flag
     * (>= 10 samples, >= 300 s span, |slope| >= 0.1 %/h, fresh
     * < 15 s). */
    float time_to_full_h;
    float time_to_empty_h;
    float soc_slope_pct_per_h;
    uint16_t trend_sample_count;
    bool trend_valid;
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
esp_err_t jk_bms_ble_write_u32(uint8_t address, uint32_t value);
esp_err_t jk_bms_ble_write_register(uint8_t address, uint32_t value, uint8_t length);
void jk_bms_ble_parse_frame(const uint8_t *data, size_t len, uint64_t received_ms);
uint8_t jk_bms_crc8(const uint8_t *data, size_t len);
void jk_bms_ble_task(void *arg);
/* 1.3.0-rc3: defer BLE scan / handshake while OTA is in progress.
 * Frame parsing (s_ready queue) continues; connection state is preserved.
 * No cache freeze / esp_ota interaction — BLE host task is independent. */
void jk_bms_ble_pause_ota(void);
void jk_bms_ble_resume_ota(void);
bool jk_bms_ble_is_ota_paused(void);
/* NimBLE host task: must call nimble_port_run() (registered via
 * nimble_port_freertos_init). Separate from jk_bms_ble_task which
 * scans / re-requests frames. */
void jk_bms_host_task(void *arg);
