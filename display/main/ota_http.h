#pragma once

/* HTTP OTA server for the display: GET /version and POST /ota.
 * The display has no global device PIN (only per-device MQTT command PINs),
 * so these endpoints are unauthenticated on the LAN; POST /ota is the only
 * state-changing endpoint and requires Content-Length. */

void ota_http_start(void);
void ota_http_stop(void);
