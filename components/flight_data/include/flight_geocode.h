#ifndef FLIGHT_GEOCODE_H
#define FLIGHT_GEOCODE_H
/* Home location entry: "lat, lon" or a street address / city / ZIP resolved with free,
 * no-key geocoders (OpenStreetMap Nominatim, then Open-Meteo). Portable and host-tested;
 * the HTTPS transport is injected so the device and the host tests share one resolver. */
#include <stdbool.h>
#include <stddef.h>

#define FLIGHT_GEOCODE_QUERY_MAX 96 /* bytes including NUL: 2..95 characters after trimming */
#define FLIGHT_GEOCODE_NAME_MAX 96
#define FLIGHT_GEOCODE_URL_MAX 400  /* longest base URL + 95 bytes percent-encoded */
/* Nominatim's usage policy requires an identifying User-Agent. */
#define FLIGHT_GEOCODE_USER_AGENT "AirspacePersonalFlightTracker/1.0 (https://github.com/KtotheG/Flight)"

typedef enum {
    FLIGHT_LOCATION_INVALID,     /* empty, too long, control or unsafe characters */
    FLIGHT_LOCATION_BAD_COORDS,  /* looks like coordinates but is out of range or malformed */
    FLIGHT_LOCATION_COORDS,      /* valid "lat, lon": no lookup needed */
    FLIGHT_LOCATION_QUERY        /* address, city/state or ZIP to geocode */
} flight_location_kind;

typedef struct {
    double latitude, longitude;
    char name[FLIGHT_GEOCODE_NAME_MAX]; /* provider label, may be empty */
} flight_geocode_place;

typedef enum {
    FLIGHT_GEOCODE_FOUND,
    FLIGHT_GEOCODE_NOT_FOUND,     /* the provider answered with no match */
    FLIGHT_GEOCODE_BAD_RESPONSE,  /* malformed JSON, missing fields or out-of-range values */
    FLIGHT_GEOCODE_UNAVAILABLE    /* transport error or non-200 status: retry later */
} flight_geocode_status;

/* Strict "lat, lon" / "lat lon" / "lat;lon" with finite, in-range values. */
bool flight_location_parse_coords(const char *text, double *lat, double *lon);

/* Classify user input. For COORDS, *lat and *lon are set. For QUERY, query (capacity
 * FLIGHT_GEOCODE_QUERY_MAX or more) receives the trimmed text with whitespace runs collapsed. */
flight_location_kind flight_location_classify(const char *text, double *lat, double *lon,
                                              char *query, size_t query_capacity);

/* RFC 3986 percent-encoding (unreserved bytes kept, space -> %20). Returns the encoded
 * length, or 0 when text is NULL/empty or out (with its NUL) would overflow; out is then "". */
size_t flight_geocode_url_encode(const char *text, char *out, size_t capacity);
bool flight_geocode_nominatim_url(const char *query, char *out, size_t capacity);
bool flight_geocode_open_meteo_url(const char *query, char *out, size_t capacity);

/* Parse provider JSON (body need not be NUL-terminated). */
flight_geocode_status flight_geocode_parse_nominatim(const char *body, size_t length, flight_geocode_place *out);
flight_geocode_status flight_geocode_parse_open_meteo(const char *body, size_t length, flight_geocode_place *out);

/* GET url with the given User-Agent. Returns the HTTP status (0 on transport failure);
 * on 200, *body is a malloc'd response the resolver frees. */
typedef int (*flight_geocode_fetch)(const char *url, const char *user_agent, char **body, size_t *length,
                                    void *context);

typedef enum { FLIGHT_GEOCODE_NOMINATIM, FLIGHT_GEOCODE_OPEN_METEO } flight_geocode_provider;

/* One request to one provider (so a caller can draw between attempts). query must classify
 * as FLIGHT_LOCATION_QUERY; anything else returns BAD_RESPONSE without a request. */
flight_geocode_status flight_geocode_ask(flight_geocode_provider provider, const char *query,
                                         flight_geocode_fetch fetch, void *context, flight_geocode_place *out);
/* Outcome after both providers missed: NOT_FOUND only when both answered cleanly with no
 * match, otherwise UNAVAILABLE (retry). */
flight_geocode_status flight_geocode_combine(flight_geocode_status nominatim, flight_geocode_status open_meteo);

/* Nominatim first, Open-Meteo when Nominatim fails or finds nothing. FOUND fills out.
 * NOT_FOUND only when both providers answered cleanly without a match; any transport,
 * status or parse failure without a match is UNAVAILABLE so the caller retries. */
flight_geocode_status flight_geocode_resolve(const char *query, flight_geocode_fetch fetch, void *context,
                                             flight_geocode_place *out);
const char *flight_geocode_status_name(flight_geocode_status status);
#endif
