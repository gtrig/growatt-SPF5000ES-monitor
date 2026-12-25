#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DISPLAY_MAX_DEVICES 4
#define DISPLAY_NAME_LEN 24
#define DISPLAY_PREFIX_LEN 32
#define DISPLAY_PIN_LEN 32

typedef struct {
    char name[DISPLAY_NAME_LEN];
    char growatt[DISPLAY_PREFIX_LEN];
    char jk[DISPLAY_PREFIX_LEN];
    char pin[DISPLAY_PIN_LEN];
    bool enabled;
} display_device_cfg_t;

typedef struct {
    char wifi_ssid[33];
    char wifi_pass[65];
    char mqtt_host[64];
    int mqtt_port;
    char mqtt_user[32];
    char mqtt_pass[64];
    bool mqtt_tls;
    display_device_cfg_t devices[DISPLAY_MAX_DEVICES];
} display_settings_t;

/* Loads settings from NVS (with defaults) into the global config. */
void settings_init(void);
/* Returns a pointer to the global settings. */
display_settings_t *settings_get(void);
/* Writes all settings to NVS and commits. */
void settings_save(void);
/* Counts enabled devices with a Growatt prefix. */
int settings_enabled_count(void);
/* Validates that enabled devices have names and unique Growatt/JK prefixes. */
bool settings_prefixes_unique(const display_settings_t *cfg, char *err, size_t err_len);
