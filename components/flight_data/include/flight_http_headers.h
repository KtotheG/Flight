#ifndef FLIGHT_HTTP_HEADERS_H
#define FLIGHT_HTTP_HEADERS_H

#include <stddef.h>

/* Delta-seconds Retry-After. adsb.lol's bucket remainder can be up to one UTC day. */
#define FLIGHT_HTTP_RETRY_AFTER_MAX_S 86400

/* Response-header capture. ESP-IDF 5.4.5 esp_http_client_get_header reads the
   request header list, so a server Retry-After is only visible from
   HTTP_EVENT_ON_HEADER. */
typedef struct {
    int retry_after_s; /* -1 when no acceptable Retry-After was seen */
} flight_http_headers;

void flight_http_headers_init(flight_http_headers *headers);
/* key and value need not be NUL-terminated. Names are compared case-insensitively.
   A non-integer or out-of-range value leaves the previous capture unchanged. */
void flight_http_headers_add(flight_http_headers *headers, const char *key, size_t key_len,
                             const char *value, size_t value_len);

#endif
