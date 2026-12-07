#ifndef FLIGHT_NETWORK_H
#define FLIGHT_NETWORK_H
#include "esp_err.h"
#include <stdbool.h>
#include <stddef.h>

esp_err_t flight_wifi_start(void);
esp_err_t flight_wifi_connect(const char *ssid, const char *password);
bool flight_wifi_online(void);
/* Returns HTTP status or zero on a transport, size or allocation error. */
int flight_https_text(const char *url, const char *payload, char **out, size_t *length);
bool flight_https_image(const char *url, const char *path, bool png);
#endif
