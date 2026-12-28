#pragma once

/* HTTP OTA server for the display: GET /version and POST /ota.
 * The display has no global device PIN (only per-device MQTT command PINs),
 * so these endpoints are unauthenticated on the LAN; POST /ota is the only
 * state-changing endpoint and requires Content-Length. */

void ota_http_start(void);
void ota_http_stop(void);
/* 1.3.1-rc5: start the HTTP server only if no listener is running
 * (e.g. a previous httpd_start exhausted its 3 retries at boot).
 * No-op when the server is already running or an OTA upload is
 * in flight. Called from wifi_app GOT_IP so a lost listener is
 * recovered as soon as Wi-Fi is up, instead of waiting for reboot. */
void ota_http_start_if_needed(void);
