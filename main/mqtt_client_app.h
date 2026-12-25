#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <mqtt_client.h>

typedef struct {
    esp_mqtt_client_handle_t handle;
    bool enabled;
    bool connected;
    char host[64];
    char user[32];
    char password[64];
    char topic_base[64];       /* Growatt topic prefix, e.g. "growatt" */
    char jk_topic_base[64];    /* JK-BMS topic prefix, e.g. "jk-bms" */
    int port;
    bool use_tls;
} mqtt_client_t;

void mqtt_client_init(mqtt_client_t *client);
esp_err_t mqtt_client_start(mqtt_client_t *client);
esp_err_t mqtt_client_stop(mqtt_client_t *client);
void mqtt_client_publish_status(mqtt_client_t *client);
void mqtt_client_publish_jk_bms(mqtt_client_t *client);
void mqtt_client_publish_holding(mqtt_client_t *client);
void mqtt_client_handle_command(const char *topic, const char *payload);
void mqtt_client_service(void);
