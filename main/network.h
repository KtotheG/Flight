#ifndef FLIGHT_NETWORK_H
#define FLIGHT_NETWORK_H
#include "esp_err.h"
#include <stdbool.h>
#include <stddef.h>

esp_err_t flight_wifi_start(void);
esp_err_t flight_wifi_connect(const char *ssid, const char *password);
bool flight_wifi_online(void);
/* Appended 2026-12-14: dotted IPv4 of the station while online. */
bool flight_wifi_ip(char *out, size_t capacity);
/* Appended 2026-12-14: true when station credentials are stored (first-boot check). */
bool flight_wifi_saved(void);
typedef struct {
    int status;
    int retry_after_s; /* -1 when the response has no delta-seconds Retry-After */
    bool timed_out;
} flight_http_result;

/* Returns HTTP status or zero on a transport, size or allocation error.
   timeout_ms <= 0 uses the historical 7 s per-operation timeout. info may be NULL. */
int flight_https_exchange(const char *url, const char *payload, int timeout_ms,
                          char **out, size_t *length, flight_http_result *info);
/* flight_https_exchange with an explicit User-Agent (NULL keeps the default), for providers
   whose usage policy asks clients to identify themselves (Nominatim). */
int flight_https_exchange_as(const char *url, const char *payload, const char *user_agent, int timeout_ms,
                        char **out, size_t *length, flight_http_result *info);
/* Returns HTTP status or zero on a transport, size or allocation error. */
int flight_https_text(const char *url, const char *payload, char **out, size_t *length);
bool flight_https_image(const char *url, const char *path, bool png);
#endif
