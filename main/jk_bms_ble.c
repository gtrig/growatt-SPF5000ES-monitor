#include "jk_bms_ble.h"
#include "state.h"
#include "settings.h"
#include "esp_log.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_hs_adv.h"
#include "host/ble_hs_id.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs_mbuf.h"
#include "nimble/ble.h"
#include "services/gap/ble_svc_gap.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

static const char *TAG = "jk_bms_ble";
static jk_bms_ble_t *s_ble = NULL;
static uint8_t s_scan_state = 0;
static volatile bool s_manual_scan = false;
static uint8_t s_counter = 0;
static jk_bms_scan_entry_t s_scan_devices[JK_BMS_MAX_SCAN_DEVICES];
static uint8_t s_scan_count = 0;

static ble_uuid16_t JK_SVC_UUID = BLE_UUID16_INIT(0xFFE0);
static ble_uuid16_t JK_CHR_UUID = BLE_UUID16_INIT(0xFFE1);
static ble_uuid16_t CCCD_UUID = BLE_UUID16_INIT(0x29CC);

static int jk_bms_gap_event(struct ble_gap_event *event, void *arg);
static int jk_bms_disc_svc_cb(uint16_t conn_handle, const struct ble_gatt_error *error, const struct ble_gatt_svc *svc, void *arg);
static int jk_bms_disc_chr_cb(uint16_t conn_handle, const struct ble_gatt_error *error, const struct ble_gatt_chr *chr, void *arg);
static int jk_bms_disc_dsc_cb(uint16_t conn_handle, const struct ble_gatt_error *error, uint16_t chr_val_handle, const struct ble_gatt_dsc *dsc, void *arg);

uint8_t jk_bms_crc8(const uint8_t *data, size_t len)
{
    uint8_t crc = 0;
    for (size_t i = 0; i < len; i++) crc += data[i];
    return crc;
}

static void jk_bms_log(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    char buf[256];
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    app_state_log("[JK-BMS] %s", buf);
}

static void jk_bms_store_bms(jk_bms_ble_t *ble, const jk_bms_state_t *src)
{
    app_state_take_lock();
    if (s_ble) {
        s_ble->bms = *src;
        s_ble->bms.online = true;
        s_ble->bms.last_update_ms = xTaskGetTickCount() * portTICK_PERIOD_MS;
    }
    app_state_give_lock();
}

void jk_bms_ble_init(jk_bms_ble_t *ble)
{
    ble->conn_handle = 0xFFFF;
    ble->char_handle = 0;
    ble->cccd_handle = 0;
    ble->counter = 0;
    ble->enabled = true;
    ble->connected = false;
    /* Preserve persisted MAC if already set (settings_load runs after init). */
    memset(&ble->bms, 0, sizeof(ble->bms));
    s_ble = ble;
}

static void jk_bms_parse_cell_info(jk_bms_ble_t *ble, const uint8_t *f, size_t len)
{
    if (len < 300) return;
    jk_bms_state_t bms = ble->bms;
    // cell voltages 6-69, 2 bytes each, 0.001 V
    for (int i = 0; i < 32 && 6 + i*2 + 1 < len; i++) {
        bms.cell_voltages[i] = ((uint16_t)f[6+i*2] | ((uint16_t)f[6+i*2+1] << 8)) * 0.001f;
    }
    if (len > 73) {
        bms.avg_cell_voltage = ((uint16_t)f[74] | ((uint16_t)f[75] << 8)) * 0.001f;
        bms.delta_cell_voltage = ((uint16_t)f[76] | ((uint16_t)f[77] << 8)) * 0.001f;
        bms.max_cell_num = f[78];
        bms.min_cell_num = f[79];
    }
    if (len > 144) {
        for (int i = 0; i < 32 && 80 + i*2 + 1 < len; i++) {
            bms.cell_resistances[i] = ((uint16_t)f[80+i*2] | ((uint16_t)f[80+i*2+1] << 8)) * 0.001f;
        }
    }
    if (len > 145) bms.mos_temp = ((int16_t)(f[144] | ((uint16_t)f[145] << 8))) * 0.1f;
    if (len > 153) {
        bms.battery_voltage = (uint32_t)(f[150] | ((uint32_t)f[151] << 8) | ((uint32_t)f[152] << 16) | ((uint32_t)f[153] << 24)) * 0.001f;
    }
    if (len > 161) {
        bms.battery_current = (int32_t)(f[158] | ((uint32_t)f[159] << 8) | ((uint32_t)f[160] << 16) | ((uint32_t)f[161] << 24)) * 0.001f;
    }
    if (len > 169) {
        bms.errors_bitmask = (int32_t)(f[166] | ((uint32_t)f[167] << 8) | ((uint32_t)f[168] << 16) | ((uint32_t)f[169] << 24));
    }
    if (len > 172) bms.balancing_action = f[172];
    if (len > 173) bms.soc = f[173];
    if (len > 181) {
        bms.remaining_capacity_mAh = (uint32_t)(f[174] | ((uint32_t)f[175] << 8) | ((uint32_t)f[176] << 16) | ((uint32_t)f[177] << 24));
        bms.nominal_capacity_mAh = (uint32_t)(f[178] | ((uint32_t)f[179] << 8) | ((uint32_t)f[180] << 16) | ((uint32_t)f[181] << 24));
    }
    if (len > 189) bms.soh = f[190];
    if (len > 198) {
        bms.charge_mosfet = f[198] != 0;
        bms.discharge_mosfet = f[199] != 0;
    }
    bms.last_frame_type = 2;
    jk_bms_store_bms(ble, &bms);
    jk_bms_log("Cell info: SOC=%u%% V=%.2fV I=%.2fA avg=%.3fV delta=%.3fV errors=0x%08x", bms.soc, bms.battery_voltage, bms.battery_current, bms.avg_cell_voltage, bms.delta_cell_voltage, (uint32_t)bms.errors_bitmask);
}

static void jk_bms_parse_settings(jk_bms_ble_t *ble, const uint8_t *f, size_t len)
{
    if (len < 300) return;
    jk_bms_state_t bms = ble->bms;
    bms.max_charge_current = (uint32_t)(f[50] | ((uint32_t)f[51] << 8) | ((uint32_t)f[52] << 16) | ((uint32_t)f[53] << 24)) * 0.001f;
    bms.max_discharge_current = (uint32_t)(f[62] | ((uint32_t)f[63] << 8) | ((uint32_t)f[64] << 16) | ((uint32_t)f[65] << 24)) * 0.001f;
    bms.cell_uvp = (uint32_t)(f[10] | ((uint32_t)f[11] << 8) | ((uint32_t)f[12] << 16) | ((uint32_t)f[13] << 24)) * 0.001f;
    bms.cell_ovp = (uint32_t)(f[18] | ((uint32_t)f[19] << 8) | ((uint32_t)f[20] << 16) | ((uint32_t)f[21] << 24)) * 0.001f;
    if (len > 114) bms.cell_count = f[114];
    if (len > 130) bms.nominal_capacity_ah = (uint32_t)(f[130] | ((uint32_t)f[131] << 8) | ((uint32_t)f[132] << 16) | ((uint32_t)f[133] << 24)) * 0.001f;
    bms.last_frame_type = 1;
    jk_bms_store_bms(ble, &bms);
    jk_bms_log("Settings: cells=%u, maxChg=%.2fA maxDis=%.2fA UVP=%.3fV OVP=%.3fV nom=%.1fAh", bms.cell_count, bms.max_charge_current, bms.max_discharge_current, bms.cell_uvp, bms.cell_ovp, bms.nominal_capacity_ah);
}

static void jk_bms_parse_device_info(jk_bms_ble_t *ble, const uint8_t *f, size_t len)
{
    if (len < 300) return;
    jk_bms_state_t bms = ble->bms;
    char name[32] = {0};
    char hw[16] = {0};
    char sw[16] = {0};
    memcpy(name, f + 46, 13); name[13] = '\0';
    memcpy(hw, f + 22, 8); hw[8] = '\0';
    memcpy(sw, f + 30, 8); sw[8] = '\0';
    strncpy(bms.name, name, sizeof(bms.name) - 1);
    strncpy(bms.hw_version, hw, sizeof(bms.hw_version) - 1);
    strncpy(bms.sw_version, sw, sizeof(bms.sw_version) - 1);
    bms.last_frame_type = 3;
    jk_bms_store_bms(ble, &bms);
    jk_bms_log("Device info: name=%s hw=%s sw=%s", bms.name, bms.hw_version, bms.sw_version);
}

void jk_bms_ble_parse_frame(const uint8_t *data, size_t len)
{
    if (!s_ble || len < 5) return;
    if (data[0] != 0x55 || data[1] != 0xAA || data[2] != 0xEB || data[3] != 0x90) return;
    uint8_t type = data[4];
    if (type == 0x01) jk_bms_parse_settings(s_ble, data, len);
    else if (type == 0x02) jk_bms_parse_cell_info(s_ble, data, len);
    else if (type == 0x03) jk_bms_parse_device_info(s_ble, data, len);
}

static void jk_bms_addr_to_mac(const ble_addr_t *addr, char *out, size_t size)
{
    if (!addr || !out || size < 18) return;
    snprintf(out, size, "%02X:%02X:%02X:%02X:%02X:%02X",
             addr->val[0], addr->val[1], addr->val[2],
             addr->val[3], addr->val[4], addr->val[5]);
}

static void jk_bms_record_scan_device(const struct ble_hs_adv_fields *fields, const ble_addr_t *addr, int8_t rssi)
{
    char mac[18] = {0};
    jk_bms_addr_to_mac(addr, mac, sizeof(mac));
    if (!mac[0]) return;

    app_state_take_lock();
    for (uint8_t i = 0; i < s_scan_count; i++) {
        if (strcmp(s_scan_devices[i].mac, mac) == 0) {
            s_scan_devices[i].rssi = rssi;
            s_scan_devices[i].last_seen_ms = xTaskGetTickCount() * portTICK_PERIOD_MS;
            if (fields && fields->num_uuids16 > 0) s_scan_devices[i].has_ffe0 = true;
            if (fields && fields->name_len > 0) {
                strncpy(s_scan_devices[i].name, (const char *)fields->name, sizeof(s_scan_devices[i].name) - 1);
            }
            app_state_give_lock();
            ESP_LOGI(TAG, "Scan updated %s rssi=%d ffe0=%d", mac, rssi, s_scan_devices[i].has_ffe0);
            return;
        }
    }
    if (s_scan_count < JK_BMS_MAX_SCAN_DEVICES) {
        jk_bms_scan_entry_t *e = &s_scan_devices[s_scan_count++];
        memset(e, 0, sizeof(*e));
        e->addr = *addr;
        strncpy(e->mac, mac, sizeof(e->mac) - 1);
        if (fields && fields->name_len > 0) {
            strncpy(e->name, (const char *)fields->name, sizeof(e->name) - 1);
        }
        e->rssi = rssi;
        e->last_seen_ms = xTaskGetTickCount() * portTICK_PERIOD_MS;
        e->has_ffe0 = fields && fields->num_uuids16 > 0;
        ESP_LOGI(TAG, "Scan found %s rssi=%d ffe0=%d name=%s", mac, rssi, e->has_ffe0, e->name);
    } else {
        ESP_LOGW(TAG, "Scan list full (%d devices), ignoring %s", JK_BMS_MAX_SCAN_DEVICES, mac);
    }
    app_state_give_lock();
}

static void jk_bms_scan(void)
{
    uint8_t own_addr_type;
    struct ble_gap_disc_params params = {0};
    params.filter_duplicates = s_manual_scan ? 0 : 1;
    params.passive = 1;
    /* NimBLE treats 0/0 as 30 ms / 30 ms (100% duty), which starves SoftAP
     * association and beacons. Keep BLE scan well below Wi-Fi airtime. */
    params.itvl = BLE_GAP_SCAN_ITVL_MS(100);
    params.window = BLE_GAP_SCAN_WIN_MS(30);
    params.filter_policy = 0;
    params.limited = 0;
    if (ble_hs_id_infer_auto(0, &own_addr_type) != 0) {
        ESP_LOGW(TAG, "Failed to infer own address type");
        return;
    }
    ble_gap_disc(own_addr_type, BLE_HS_FOREVER, &params, jk_bms_gap_event, NULL);
}

static int jk_bms_gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
        case BLE_GAP_EVENT_DISC: {
            struct ble_hs_adv_fields fields = {0};
            bool has_ffe0 = false;
            if (event->disc.length_data > 0 &&
                ble_hs_adv_parse_fields(&fields, event->disc.data, event->disc.length_data) == 0) {
                for (int i = 0; i < fields.num_uuids16; i++) {
                    if (ble_uuid_u16(&fields.uuids16[i].u) == 0xFFE0) has_ffe0 = true;
                }
            }
            if (s_manual_scan) {
                /* Discovery mode: record every advertisement, never auto-connect. */
                jk_bms_record_scan_device(&fields, &event->disc.addr, event->disc.rssi);
                break;
            }
            if (has_ffe0) {
                uint8_t own_addr_type;
                ble_hs_id_infer_auto(0, &own_addr_type);
                ble_gap_disc_cancel();
                ble_gap_connect(own_addr_type, &event->disc.addr, 30000, NULL, jk_bms_gap_event, NULL);
            }
            break;
        }
        case BLE_GAP_EVENT_DISC_COMPLETE:
            if (s_ble && !s_ble->connected && !s_manual_scan) {
                /* scan expired / cancelled; re-scan if enabled */
                if (s_ble->enabled) jk_bms_scan();
            }
            break;
        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status != 0) break;
            ESP_LOGI(TAG, "Connected conn_handle=%d", event->connect.conn_handle);
            if (s_ble) {
                s_ble->conn_handle = event->connect.conn_handle;
                s_ble->connected = true;
                ble_gattc_disc_svc_by_uuid(event->connect.conn_handle, (ble_uuid_t *)&JK_SVC_UUID, jk_bms_disc_svc_cb, NULL);
            }
            break;
        case BLE_GAP_EVENT_DISCONNECT:
            ESP_LOGI(TAG, "Disconnected conn_handle=%d reason=%d", event->disconnect.conn.conn_handle, event->disconnect.reason);
            if (s_ble) {
                s_ble->conn_handle = 0xFFFF;
                s_ble->connected = false;
                s_ble->bms.online = false;
            }
            break;
        case BLE_GAP_EVENT_NOTIFY_RX: {
            uint8_t buf[320] = {0};
            uint16_t len = 0;
            ble_hs_mbuf_to_flat(event->notify_rx.om, buf, sizeof(buf), &len);
            if (len < 5) break;
            if (buf[0] == 0x55 && buf[1] == 0xAA && buf[2] == 0xEB && buf[3] == 0x90) {
                /* Complete 300-byte frame in one notification (MTU 512) */
                if (len >= 300 && jk_bms_crc8(buf, len - 1) == buf[len - 1]) {
                    jk_bms_ble_parse_frame(buf, len);
                } else if (len >= 300) {
                    ESP_LOGW(TAG, "Frame CRC mismatch len=%d", len);
                }
            }
            break;
        }
        case BLE_GAP_EVENT_MTU:
            break;
        default:
            break;
    }
    return 0;
}

static int jk_bms_disc_svc_cb(uint16_t conn_handle, const struct ble_gatt_error *error, const struct ble_gatt_svc *svc, void *arg)
{
    (void)arg;
    if (svc == NULL || error->status != 0) {
        ESP_LOGE(TAG, "Service discovery failed status=%d", error ? error->status : -1);
        return 0;
    }
    ESP_LOGI(TAG, "Service discovered start=%u end=%u", svc->start_handle, svc->end_handle);
    ble_gattc_disc_all_chrs(conn_handle, svc->start_handle, svc->end_handle, jk_bms_disc_chr_cb, NULL);
    return 0;
}

static int jk_bms_disc_chr_cb(uint16_t conn_handle, const struct ble_gatt_error *error, const struct ble_gatt_chr *chr, void *arg)
{
    (void)arg;
    (void)error;
    if (chr == NULL) return 0;
    if (ble_uuid_u16(&chr->uuid.u) == 0xFFE1) {
        ESP_LOGI(TAG, "Found 0xFFE1 char handle=%u", chr->val_handle);
        if (s_ble) {
            s_ble->char_handle = chr->val_handle;
            /* CCCD is handle+1 for the notify char; discover descriptors
             * starting at the characteristic value handle. */
            ble_gattc_disc_all_dscs(conn_handle, chr->val_handle, chr->val_handle + 2, jk_bms_disc_dsc_cb, NULL);
        }
    }
    return 0;
}

static int jk_bms_disc_dsc_cb(uint16_t conn_handle, const struct ble_gatt_error *error, uint16_t chr_val_handle, const struct ble_gatt_dsc *dsc, void *arg)
{
    (void)error;
    (void)chr_val_handle;
    (void)arg;
    if (dsc == NULL) return 0;
    if (ble_uuid_u16(&dsc->uuid.u) == 0x29CC) {
        ESP_LOGI(TAG, "Found CCCD handle=%u, enabling notify", dsc->handle);
        if (s_ble) s_ble->cccd_handle = dsc->handle;
        uint8_t value[2] = {1, 0};
        ble_gattc_write_flat(conn_handle, dsc->handle, value, sizeof(value), NULL, NULL);
        /* After subscribe, request settings + device info */
        vTaskDelay(200 / portTICK_PERIOD_MS);
        jk_bms_ble_request_settings();
        vTaskDelay(500 / portTICK_PERIOD_MS);
        jk_bms_ble_request_device_info();
    }
    return 0;
}

esp_err_t jk_bms_ble_send_cmd(uint8_t cmd)
{
    if (!s_ble || !s_ble->connected || s_ble->char_handle == 0) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t frame[20] = {0xAA, 0x55, 0x90, 0xEB, cmd, 0x00, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, s_counter++, 0x00, 0x00, 0x00};
    frame[19] = jk_bms_crc8(frame, 19);
    esp_err_t err = ble_gattc_write_no_rsp_flat(s_ble->conn_handle, s_ble->char_handle, frame, sizeof(frame));
    if (err != 0) {
        ESP_LOGE(TAG, "Write cmd 0x%02x failed: %d", cmd, err);
        return err;
    }
    ESP_LOGI(TAG, "Sent cmd 0x%02x counter=%u", cmd, s_counter - 1);
    return ESP_OK;
}

esp_err_t jk_bms_ble_request_settings(void)
{
    return jk_bms_ble_send_cmd(0x96);
}

esp_err_t jk_bms_ble_request_device_info(void)
{
    return jk_bms_ble_send_cmd(0x97);
}

bool jk_bms_ble_is_connected(void)
{
    return s_ble && s_ble->connected;
}

void jk_bms_ble_connect_by_mac(const char *mac)
{
    if (!mac || !strlen(mac)) return;
    ble_addr_t addr = {0};
    addr.type = BLE_ADDR_PUBLIC;
    /* Parse "AA:BB:CC:DD:EE:FF" into 6 bytes (sscanf %x needs a
     * non-uint8_t pointer; use uint16_t temporaries). */
    uint16_t tmp[6] = {0};
    if (sscanf(mac, "%hx:%hx:%hx:%hx:%hx:%hx", &tmp[0], &tmp[1], &tmp[2], &tmp[3], &tmp[4], &tmp[5]) != 6) {
        ESP_LOGW(TAG, "Invalid MAC format: %s", mac);
        return;
    }
    for (int i = 0; i < 6; i++) addr.val[i] = tmp[i] & 0xFF;
    if (s_ble) {
        strncpy(s_ble->mac, mac, sizeof(s_ble->mac) - 1);
        /* Persist the configured MAC so it survives reboot / power loss */
        if (g_state) {
            strncpy(g_state->jk_bms.mac, mac, sizeof(g_state->jk_bms.mac) - 1);
            settings_save_jk_bms();
        }
    }
    ble_gap_disc_cancel();
    ble_gap_connect(BLE_OWN_ADDR_PUBLIC, &addr, 30000, NULL, jk_bms_gap_event, NULL);
}

void jk_bms_ble_start_scan(void)
{
    if (s_manual_scan) return;
    s_manual_scan = true;
    s_scan_state = 1;
    jk_bms_scan();
}

void jk_bms_ble_stop_scan(void)
{
    ble_gap_disc_cancel();
    s_manual_scan = false;
    s_scan_state = 0;
}

bool jk_bms_ble_is_scanning(void)
{
    return s_manual_scan;
}

uint8_t jk_bms_ble_get_scan_count(void)
{
    return s_scan_count;
}

esp_err_t jk_bms_ble_get_scan_devices(jk_bms_scan_entry_t *out, uint8_t max, uint8_t *count_out)
{
    if (!out || !count_out || max == 0) return ESP_ERR_INVALID_ARG;
    app_state_take_lock();
    uint8_t n = s_scan_count < max ? s_scan_count : max;
    for (uint8_t i = 0; i < n; i++) out[i] = s_scan_devices[i];
    *count_out = s_scan_count;
    app_state_give_lock();
    return ESP_OK;
}

esp_err_t jk_bms_ble_connect_scan_index(int index)
{
    if (index < 0 || index >= s_scan_count) return ESP_ERR_INVALID_ARG;
    app_state_take_lock();
    jk_bms_scan_entry_t entry = s_scan_devices[index];
    app_state_give_lock();
    if (!entry.mac[0]) return ESP_ERR_INVALID_ARG;
    s_manual_scan = false;
    s_scan_state = 0;
    ble_gap_disc_cancel();
    jk_bms_ble_connect_by_mac(entry.mac);
    return ESP_OK;
}

void jk_bms_ble_clear_scan(void)
{
    app_state_take_lock();
    s_scan_count = 0;
    memset(s_scan_devices, 0, sizeof(s_scan_devices));
    app_state_give_lock();
}

void jk_bms_ble_disconnect(void)
{
    s_manual_scan = false;
    s_scan_state = 0;
    if (s_ble && s_ble->conn_handle != 0xFFFF) {
        ble_gap_terminate(s_ble->conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
}

void jk_bms_host_task(void *arg)
{
    (void)arg;
    nimble_port_run();
}

void jk_bms_ble_task(void *arg)
{
    (void)arg;
    while (true) {
        // Re-request settings/device info every 5s if connected but no fresh frame
        if (s_ble && s_ble->connected) {
            uint32_t now = xTaskGetTickCount() * portTICK_PERIOD_MS;
            if (now - s_ble->bms.last_update_ms > 5000) {
                jk_bms_ble_request_settings();
                vTaskDelay(1000 / portTICK_PERIOD_MS);
                jk_bms_ble_request_device_info();
            }
        } else if (!s_manual_scan) {
            /* Auto-scan only when a BMS MAC is configured. Scanning with no
             * target keeps the shared 2.4 GHz radio off the SoftAP. */
            if (s_ble && s_ble->enabled && s_ble->mac[0] && !s_ble->connected) {
                jk_bms_scan();
                vTaskDelay(5000 / portTICK_PERIOD_MS);
            }
        }
        vTaskDelay(1000 / portTICK_PERIOD_MS);
    }
}
