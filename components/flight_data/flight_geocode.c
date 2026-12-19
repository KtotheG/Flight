#include "flight_geocode.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"

static bool coords_in_range(double lat, double lon)
{
    return isfinite(lat) && isfinite(lon) && fabs(lat) <= 90.0 && fabs(lon) <= 180.0;
}

/* Two numbers separated by whitespace, one ',' or one ';', nothing else. */
static bool parse_pair(const char *text, double *lat, double *lon)
{
    char *end;
    while (isspace((unsigned char)*text)) ++text;
    *lat = strtod(text, &end);
    if (end == text) return false;
    text = end;
    while (isspace((unsigned char)*text)) ++text;
    if (*text == ',' || *text == ';') ++text;
    while (isspace((unsigned char)*text)) ++text;
    *lon = strtod(text, &end);
    if (end == text) return false;
    while (isspace((unsigned char)*end)) ++end;
    return !*end;
}

static bool only_chars(const char *text, const char *allowed)
{
    for (; *text; ++text)
        if (!strchr(allowed, *text)) return false;
    return true;
}

bool flight_location_parse_coords(const char *text, double *lat, double *lon)
{
    double a, b;
    /* Decimal digits only: no hex, inf or nan spellings. */
    if (!text || !lat || !lon || !only_chars(text, "0123456789+-.eE,; \t\r\n")) return false;
    if (!parse_pair(text, &a, &b) || !coords_in_range(a, b)) return false;
    *lat = a;
    *lon = b;
    return true;
}

/* Length of the valid UTF-8 sequence at s (lead byte >= 0x80), or 0. */
static size_t utf8_sequence(const unsigned char *s)
{
    size_t n;
    unsigned min;
    unsigned code;
    if (s[0] >= 0xc2 && s[0] <= 0xdf) { n = 2; code = s[0] & 0x1fu; min = 0x80; }
    else if (s[0] >= 0xe0 && s[0] <= 0xef) { n = 3; code = s[0] & 0x0fu; min = 0x800; }
    else if (s[0] >= 0xf0 && s[0] <= 0xf4) { n = 4; code = s[0] & 0x07u; min = 0x10000; }
    else return 0;
    for (size_t i = 1; i < n; ++i) {
        if ((s[i] & 0xc0) != 0x80) return 0;
        code = code << 6 | (s[i] & 0x3fu);
    }
    if (code < min || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)) return 0;
    return n;
}

/* Trim, collapse whitespace runs to one space and reject control, markup or invalid UTF-8 bytes. */
static bool clean_query(const char *text, char *out, size_t capacity)
{
    size_t used = 0;
    bool space = false, letter = false;
    if (capacity < FLIGHT_GEOCODE_QUERY_MAX) return false;
    out[0] = 0;
    while (isspace((unsigned char)*text)) ++text;
    for (const unsigned char *p = (const unsigned char *)text; *p;) {
        size_t n = 1;
        if (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
            space = true;
            ++p;
            continue;
        }
        if (*p < 0x20 || *p == 0x7f || strchr("<>\"\\{}|^`", *p)) return false;
        if (*p >= 0x80) {
            n = utf8_sequence(p);
            if (!n) return false;
            letter = true;
        } else if (isalnum(*p)) {
            letter = true;
        }
        if (used + (space && used ? 1 : 0) + n >= FLIGHT_GEOCODE_QUERY_MAX) return false;
        if (space && used) out[used++] = ' ';
        space = false;
        memcpy(out + used, p, n);
        used += n;
        p += n;
    }
    out[used] = 0;
    if (used < 2 || !letter) {
        out[0] = 0;
        return false;
    }
    return true;
}

flight_location_kind flight_location_classify(const char *text, double *lat, double *lon,
                                              char *query, size_t query_capacity)
{
    double a, b;
    if (!text || !lat || !lon || !query || query_capacity < FLIGHT_GEOCODE_QUERY_MAX)
        return FLIGHT_LOCATION_INVALID;
    query[0] = 0;
    if (flight_location_parse_coords(text, lat, lon)) return FLIGHT_LOCATION_COORDS;
    const char *start = text;
    while (isspace((unsigned char)*start)) ++start;
    if (!*start) return FLIGHT_LOCATION_INVALID;
    if (only_chars(start, "0123456789+-.,; \t\r\n")) {
        /* A ZIP or postal code is one token of digits, optionally ZIP+4 (85701-1234). */
        size_t digits = strspn(start, "0123456789");
        const char *rest = start + digits;
        if (digits >= 3 && *rest == '-' && strspn(rest + 1, "0123456789") >= 1) rest += 1 + strspn(rest + 1, "0123456789");
        while (isspace((unsigned char)*rest)) ++rest;
        if (digits < 3 || *rest) return FLIGHT_LOCATION_BAD_COORDS;
    } else if (parse_pair(start, &a, &b)) {
        /* "nan, 1", "inf 2", "0x10, 5": numeric-looking but not usable coordinates. */
        return FLIGHT_LOCATION_BAD_COORDS;
    }
    if (clean_query(start, query, query_capacity)) return FLIGHT_LOCATION_QUERY;
    query[0] = 0; /* never leave a partial address behind */
    return FLIGHT_LOCATION_INVALID;
}

size_t flight_geocode_url_encode(const char *text, char *out, size_t capacity)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t used = 0;
    if (!out || !capacity) return 0;
    out[0] = 0;
    if (!text || !*text) return 0;
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p) {
        bool plain = isalnum(*p) && *p < 0x80;
        plain = plain || *p == '-' || *p == '.' || *p == '_' || *p == '~';
        size_t n = plain ? 1 : 3;
        if (used + n >= capacity) {
            out[0] = 0;
            return 0;
        }
        if (plain) {
            out[used++] = (char)*p;
        } else {
            out[used++] = '%';
            out[used++] = hex[*p >> 4];
            out[used++] = hex[*p & 15];
        }
    }
    out[used] = 0;
    return used;
}

static bool build_url(const char *prefix, const char *query, const char *suffix, char *out, size_t capacity)
{
    char encoded[FLIGHT_GEOCODE_QUERY_MAX * 3];
    if (!out || !capacity) return false;
    out[0] = 0;
    if (!query || strlen(query) >= FLIGHT_GEOCODE_QUERY_MAX ||
        !flight_geocode_url_encode(query, encoded, sizeof encoded))
        return false;
    int n = snprintf(out, capacity, "%s%s%s", prefix, encoded, suffix);
    if (n < 0 || (size_t)n >= capacity) {
        out[0] = 0;
        return false;
    }
    return true;
}

bool flight_geocode_nominatim_url(const char *query, char *out, size_t capacity)
{
    return build_url("https://nominatim.openstreetmap.org/search?format=jsonv2&limit=1&q=", query, "", out,
                     capacity);
}

bool flight_geocode_open_meteo_url(const char *query, char *out, size_t capacity)
{
    return build_url("https://geocoding-api.open-meteo.com/v1/search?name=", query, "&count=1&format=json", out,
                     capacity);
}

static cJSON *parse_document(const char *body, size_t length)
{
    const char *end = NULL;
    if (!body || !length) return NULL;
    cJSON *document = cJSON_ParseWithLengthOpts(body, length, &end, false);
    if (!document) return NULL;
    while (end && (size_t)(end - body) < length && isspace((unsigned char)*end)) ++end;
    if (!end || (size_t)(end - body) != length) {
        cJSON_Delete(document);
        return NULL;
    }
    return document;
}

/* A JSON number, or a string holding exactly one decimal number (Nominatim quotes lat/lon). */
static bool json_coordinate(const cJSON *item, double *value)
{
    if (cJSON_IsNumber(item)) {
        *value = item->valuedouble;
        return isfinite(*value);
    }
    if (!cJSON_IsString(item) || !item->valuestring || !item->valuestring[0] ||
        !only_chars(item->valuestring, "0123456789+-.eE"))
        return false;
    char *end;
    *value = strtod(item->valuestring, &end);
    return end != item->valuestring && !*end && isfinite(*value);
}

/* Append text to a bounded label, never splitting a UTF-8 sequence, with control bytes as spaces. */
static void name_append(char *name, const char *text)
{
    size_t used = strlen(name);
    if (!text || !*text) return;
    if (used) {
        if (used + 2 >= FLIGHT_GEOCODE_NAME_MAX) return;
        name[used++] = ',';
        name[used++] = ' ';
    }
    for (const unsigned char *p = (const unsigned char *)text; *p;) {
        size_t n = *p >= 0x80 ? utf8_sequence(p) : 1;
        if (!n) break;
        if (used + n >= FLIGHT_GEOCODE_NAME_MAX) break;
        if (n == 1) name[used++] = (*p < 0x20 || *p == 0x7f) ? ' ' : (char)*p;
        else memcpy(name + used, p, n), used += n;
        p += n;
    }
    name[used] = 0;
}

static flight_geocode_status finish(const cJSON *lat_item, const cJSON *lon_item,
                                    flight_geocode_place *out)
{
    double lat, lon;
    bool ok = json_coordinate(lat_item, &lat) && json_coordinate(lon_item, &lon) && coords_in_range(lat, lon);
    if (ok) {
        out->latitude = lat;
        out->longitude = lon;
    }
    return ok ? FLIGHT_GEOCODE_FOUND : FLIGHT_GEOCODE_BAD_RESPONSE;
}

flight_geocode_status flight_geocode_parse_nominatim(const char *body, size_t length, flight_geocode_place *out)
{
    if (!out) return FLIGHT_GEOCODE_BAD_RESPONSE;
    memset(out, 0, sizeof *out);
    cJSON *document = parse_document(body, length);
    if (!cJSON_IsArray(document)) {
        cJSON_Delete(document);
        return FLIGHT_GEOCODE_BAD_RESPONSE;
    }
    flight_geocode_status status = FLIGHT_GEOCODE_NOT_FOUND;
    const cJSON *first = cJSON_GetArrayItem(document, 0);
    if (first) {
        status = cJSON_IsObject(first)
                     ? finish(cJSON_GetObjectItemCaseSensitive(first, "lat"),
                              cJSON_GetObjectItemCaseSensitive(first, "lon"), out)
                     : FLIGHT_GEOCODE_BAD_RESPONSE;
        const cJSON *label = cJSON_GetObjectItemCaseSensitive(first, "display_name");
        if (status == FLIGHT_GEOCODE_FOUND && cJSON_IsString(label)) name_append(out->name, label->valuestring);
    }
    cJSON_Delete(document);
    if (status != FLIGHT_GEOCODE_FOUND) memset(out, 0, sizeof *out);
    return status;
}

flight_geocode_status flight_geocode_parse_open_meteo(const char *body, size_t length, flight_geocode_place *out)
{
    if (!out) return FLIGHT_GEOCODE_BAD_RESPONSE;
    memset(out, 0, sizeof *out);
    cJSON *document = parse_document(body, length);
    if (!cJSON_IsObject(document) || cJSON_GetObjectItemCaseSensitive(document, "error")) {
        cJSON_Delete(document);
        return FLIGHT_GEOCODE_BAD_RESPONSE;
    }
    /* Open-Meteo omits "results" entirely when nothing matches. */
    const cJSON *results = cJSON_GetObjectItemCaseSensitive(document, "results");
    flight_geocode_status status = FLIGHT_GEOCODE_NOT_FOUND;
    if (results && !cJSON_IsArray(results)) {
        status = FLIGHT_GEOCODE_BAD_RESPONSE;
    } else if (cJSON_GetArraySize(results) > 0) {
        const cJSON *first = cJSON_GetArrayItem(results, 0);
        status = cJSON_IsObject(first)
                     ? finish(cJSON_GetObjectItemCaseSensitive(first, "latitude"),
                              cJSON_GetObjectItemCaseSensitive(first, "longitude"), out)
                     : FLIGHT_GEOCODE_BAD_RESPONSE;
        if (status == FLIGHT_GEOCODE_FOUND) {
            static const char *const parts[] = {"name", "admin1", "country_code"};
            for (size_t i = 0; i < sizeof parts / sizeof *parts; ++i) {
                const cJSON *part = cJSON_GetObjectItemCaseSensitive(first, parts[i]);
                if (cJSON_IsString(part)) name_append(out->name, part->valuestring);
            }
        }
    }
    cJSON_Delete(document);
    if (status != FLIGHT_GEOCODE_FOUND) memset(out, 0, sizeof *out);
    return status;
}

static flight_geocode_status ask(bool (*make_url)(const char *, char *, size_t),
                                 flight_geocode_status (*parse)(const char *, size_t, flight_geocode_place *),
                                 const char *query, flight_geocode_fetch fetch, void *context,
                                 flight_geocode_place *out)
{
    char url[FLIGHT_GEOCODE_URL_MAX];
    char *body = NULL;
    size_t length = 0;
    if (!make_url(query, url, sizeof url)) return FLIGHT_GEOCODE_BAD_RESPONSE;
    int status = fetch(url, FLIGHT_GEOCODE_USER_AGENT, &body, &length, context);
    flight_geocode_status result = FLIGHT_GEOCODE_UNAVAILABLE;
    if (status == 200 && body) result = parse(body, length, out);
    free(body);
    return result;
}

flight_geocode_status flight_geocode_ask(flight_geocode_provider provider, const char *query,
                                         flight_geocode_fetch fetch, void *context, flight_geocode_place *out)
{
    char clean[FLIGHT_GEOCODE_QUERY_MAX];
    double lat, lon;
    if (!out) return FLIGHT_GEOCODE_BAD_RESPONSE;
    memset(out, 0, sizeof *out);
    if (!fetch || flight_location_classify(query, &lat, &lon, clean, sizeof clean) != FLIGHT_LOCATION_QUERY)
        return FLIGHT_GEOCODE_BAD_RESPONSE;
    flight_geocode_status status =
        provider == FLIGHT_GEOCODE_NOMINATIM
            ? ask(flight_geocode_nominatim_url, flight_geocode_parse_nominatim, clean, fetch, context, out)
        : provider == FLIGHT_GEOCODE_OPEN_METEO
            ? ask(flight_geocode_open_meteo_url, flight_geocode_parse_open_meteo, clean, fetch, context, out)
            : FLIGHT_GEOCODE_BAD_RESPONSE;
    if (status != FLIGHT_GEOCODE_FOUND) memset(out, 0, sizeof *out);
    return status;
}

flight_geocode_status flight_geocode_combine(flight_geocode_status nominatim, flight_geocode_status open_meteo)
{
    if (nominatim == FLIGHT_GEOCODE_FOUND || open_meteo == FLIGHT_GEOCODE_FOUND) return FLIGHT_GEOCODE_FOUND;
    return nominatim == FLIGHT_GEOCODE_NOT_FOUND && open_meteo == FLIGHT_GEOCODE_NOT_FOUND ? FLIGHT_GEOCODE_NOT_FOUND
                                                                                         : FLIGHT_GEOCODE_UNAVAILABLE;
}

flight_geocode_status flight_geocode_resolve(const char *query, flight_geocode_fetch fetch, void *context,
                                             flight_geocode_place *out)
{
    char clean[FLIGHT_GEOCODE_QUERY_MAX];
    double lat, lon;
    if (!out) return FLIGHT_GEOCODE_BAD_RESPONSE;
    memset(out, 0, sizeof *out);
    if (!fetch || flight_location_classify(query, &lat, &lon, clean, sizeof clean) != FLIGHT_LOCATION_QUERY)
        return FLIGHT_GEOCODE_BAD_RESPONSE;
    flight_geocode_status first = flight_geocode_ask(FLIGHT_GEOCODE_NOMINATIM, clean, fetch, context, out);
    if (first == FLIGHT_GEOCODE_FOUND) return first;
    flight_geocode_status second = flight_geocode_ask(FLIGHT_GEOCODE_OPEN_METEO, clean, fetch, context, out);
    return second == FLIGHT_GEOCODE_FOUND ? second : flight_geocode_combine(first, second);
}

const char *flight_geocode_status_name(flight_geocode_status status)
{
    switch (status) {
    case FLIGHT_GEOCODE_FOUND: return "found";
    case FLIGHT_GEOCODE_NOT_FOUND: return "not found";
    case FLIGHT_GEOCODE_BAD_RESPONSE: return "bad response";
    case FLIGHT_GEOCODE_UNAVAILABLE: return "lookup unavailable";
    default: return "unknown";
    }
}
