#pragma once

#include <stdbool.h>

void mqtt_mon_init(void);
void mqtt_mon_apply(void);
void mqtt_mon_poll(void);
bool mqtt_mon_connected(void);
const char *mqtt_mon_error(void);
bool mqtt_mon_send(int device_index, const char *leaf, const char *command);
bool mqtt_mon_send_jk(int device_index, const char *leaf, const char *command);
