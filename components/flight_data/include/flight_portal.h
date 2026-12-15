#ifndef FLIGHT_PORTAL_H
#define FLIGHT_PORTAL_H
/* First-boot phone setup (feature 5): portable, host-testable parts of the
 * SoftAP captive portal. No ESP-IDF dependencies. The ESP glue is main/portal.c. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FLIGHT_PORTAL_BODY_MAX 512

typedef struct {
    char ssid[33];     /* 1..32 bytes */
    char password[64]; /* empty (open network) or 8..63 */
    double latitude, longitude;
} flight_portal_form;

typedef enum {
    FLIGHT_PORTAL_OK, FLIGHT_PORTAL_BAD_FORM, FLIGHT_PORTAL_BAD_SSID,
    FLIGHT_PORTAL_BAD_PASSWORD, FLIGHT_PORTAL_BAD_LOCATION
} flight_portal_result;

/* Parse an application/x-www-form-urlencoded body with fields s (SSID),
 * p (password) and loc ("lat, lon" as copied from a map app). */
flight_portal_result flight_portal_parse(const char *body, size_t length, flight_portal_form *out);
const char *flight_portal_result_text(flight_portal_result result);

/* Setup page. message may be NULL; it and ap_name are HTML-escaped.
 * Returns bytes written (excluding NUL) or 0 if capacity is too small. */
size_t flight_portal_page(char *out, size_t capacity, const char *ap_name, const char *message, bool error);
size_t flight_portal_done_page(char *out, size_t capacity);

/* Captive DNS: answer every A query with ip (network order bytes). AAAA and other
 * types get an empty NOERROR answer. Returns reply length, or 0 to drop. */
size_t flight_portal_dns_reply(const uint8_t *query, size_t length, uint8_t *out, size_t capacity,
                               const uint8_t ip[4]);
#endif
