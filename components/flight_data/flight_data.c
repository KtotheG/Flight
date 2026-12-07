#include "flight_data.h"

#include <math.h>
#include <string.h>

#include "cJSON.h"

#define MAX_RESPONSE_BYTES (256U * 1024U)

bool flight_icao_parse(const char *input, char output[5])
{
    char normalized[5] = {0};
    if (!input || !output) return false;
    for (size_t i = 0; i < 4; ++i) {
        char ch = input[i];
        if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
        if (ch < 'A' || ch > 'Z') return false;
        normalized[i] = ch;
    }
    if (input[4] != '\0') return false;
    memcpy(output, normalized, sizeof normalized);
    return true;
}

static const cJSON *field(const cJSON *object, const char *key)
{
    return cJSON_GetObjectItemCaseSensitive(object, key);
}

static cJSON *parse_document(const char *json, size_t length)
{
    const char *end = NULL;
    if (!json || !length || length > MAX_RESPONSE_BYTES || memchr(json, 0, length))
        return NULL;
    cJSON *document = cJSON_ParseWithLengthOpts(json, length, &end, false);
    if (document) {
        while (end < json + length &&
               (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n'))
            ++end;
        if (end != json + length) {
            cJSON_Delete(document);
            document = NULL;
        }
    }
    return document;
}

static int64_t report_time(const cJSON *item)
{
    if (!cJSON_IsNumber(item) || item->valuedouble < 1 ||
        item->valuedouble > 253402300799.0 || floor(item->valuedouble) != item->valuedouble)
        return 0;
    return (int64_t)item->valuedouble;
}

/* AviationWeather TAF issueTime uses UTC ISO 8601 with milliseconds. */
static int64_t taf_issue_time(const cJSON *item)
{
    const char *iso = cJSON_GetStringValue(item);
    if (!iso || strlen(iso) != 24 || iso[4] != '-' || iso[7] != '-' ||
        iso[10] != 'T' || iso[13] != ':' || iso[16] != ':' || iso[19] != '.' ||
        iso[23] != 'Z')
        return 0;
    const int positions[] = {0, 5, 8, 11, 14, 17, 20};
    const int widths[] = {4, 2, 2, 2, 2, 2, 3};
    int values[7] = {0};
    for (size_t i = 0; i < sizeof positions / sizeof *positions; ++i) {
        for (int j = 0; j < widths[i]; ++j) {
            char digit = iso[positions[i] + j];
            if (digit < '0' || digit > '9') return 0;
            values[i] = values[i] * 10 + digit - '0';
        }
    }
    int year = values[0], month = values[1], day = values[2];
    if (year < 1970 || month < 1 || month > 12 || values[3] > 23 ||
        values[4] > 59 || values[5] > 59) return 0;
    static const int days_in_month[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    if (day < 1 || day > days_in_month[month - 1] + (month == 2 && leap)) return 0;
    int prior = year - 1;
    int days = (year - 1970) * 365 + prior / 4 - prior / 100 + prior / 400 - 477;
    for (int m = 1; m < month; ++m) days += days_in_month[m - 1];
    days += day - 1 + (month > 2 && leap);
    return ((int64_t)days * 24 + values[3]) * 3600 + values[4] * 60 + values[5];
}

flight_parse_result flight_weather_parse(flight_weather *out, flight_report_type type,
                                        const char *icao, const char *json, size_t length,
                                        int64_t fetched_at)
{
    char station[5];
    if (!out || (type != FLIGHT_METAR && type != FLIGHT_TAF) ||
        !flight_icao_parse(icao, station) || fetched_at <= 0)
        return FLIGHT_PARSE_INVALID;

    cJSON *document = parse_document(json, length);
    if (!cJSON_IsArray(document)) {
        cJSON_Delete(document);
        return FLIGHT_PARSE_INVALID;
    }

    const char *raw_key = type == FLIGHT_METAR ? "rawOb" : "rawTAF";
    flight_weather next = {.type = type, .fetched_at = fetched_at};
    memcpy(next.icao, station, sizeof station);
    const cJSON *item;
    cJSON_ArrayForEach(item, document) {
        const char *id = cJSON_GetStringValue(field(item, "icaoId"));
        const char *raw = cJSON_GetStringValue(field(item, raw_key));
        const int64_t time = type == FLIGHT_METAR ? report_time(field(item, "obsTime"))
                                                : taf_issue_time(field(item, "issueTime"));
        if (!id || strcmp(id, station) || !raw || !*raw || strlen(raw) >= sizeof next.text ||
            (time > fetched_at && time - fetched_at > 300))
            continue;
        if (!next.text[0] || time > next.reported_at) {
            next.reported_at = time;
            next.valid_until = report_time(field(item, "validTimeTo"));
            memcpy(next.text, raw, strlen(raw) + 1);
        }
    }
    const bool empty = cJSON_GetArraySize(document) == 0;
    cJSON_Delete(document);
    if (!empty && !next.text[0]) return FLIGHT_PARSE_INVALID;
    *out = next;
    return empty ? FLIGHT_PARSE_EMPTY : FLIGHT_PARSE_OK;
}

static bool bounded_number(const cJSON *item, double minimum, double maximum)
{
    return cJSON_IsNumber(item) && isfinite(item->valuedouble) &&
           item->valuedouble >= minimum && item->valuedouble <= maximum;
}

static bool aircraft_parse(flight_aircraft *out, const cJSON *item)
{
    const char *hex = cJSON_GetStringValue(field(item, "hex"));
    const cJSON *lat = field(item, "lat");
    const cJSON *lon = field(item, "lon");
    const cJSON *seen = field(item, "seen_pos");
    if (!hex || strlen(hex) != 6 || strspn(hex, "0123456789abcdefABCDEF") != 6 ||
        !bounded_number(lat, -90, 90) || !bounded_number(lon, -180, 180) ||
        !bounded_number(seen, 0, 120))
        return false;

    *out = (flight_aircraft){
        .latitude = lat->valuedouble, .longitude = lon->valuedouble,
        .position_age_s = seen->valuedouble
    };
    memcpy(out->hex, hex, sizeof out->hex);
    const char *call = cJSON_GetStringValue(field(item, "flight"));
    if (call && strlen(call) < sizeof out->callsign) {
        size_t n = strlen(call);
        while (n && call[n - 1] == ' ') --n;
        if (strspn(call, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ") >= n)
            memcpy(out->callsign, call, n);
    }
    const cJSON *alt = field(item, "alt_baro");
    if (bounded_number(alt, -2000, 100000) && floor(alt->valuedouble) == alt->valuedouble) {
        out->altitude_known = true;
        out->altitude_ft = (int)alt->valuedouble;
    }
    const char *alt_text = cJSON_GetStringValue(alt);
    out->on_ground = alt_text && strcmp(alt_text, "ground") == 0;
    return true;
}

flight_parse_result flight_traffic_parse(flight_traffic *out, const char *json, size_t length,
                                        int64_t fetched_at)
{
    if (!out || fetched_at <= 0) return FLIGHT_PARSE_INVALID;
    cJSON *document = parse_document(json, length);
    const cJSON *items = field(document, "ac");
    if (!cJSON_IsArray(items)) {
        cJSON_Delete(document);
        return FLIGHT_PARSE_INVALID;
    }
    /* GET succeeded and the provider returned an aircraft array. Only entries
       with a usable position belong in the displayed map snapshot. */
    *out = (flight_traffic){.fetched_at = fetched_at};
    const cJSON *item;
    cJSON_ArrayForEach(item, items) {
        flight_aircraft aircraft;
        if (!aircraft_parse(&aircraft, item)) continue;
        if (out->count == FLIGHT_AIRCRAFT_LIMIT) {
            out->truncated = true;
            break;
        }
        out->aircraft[out->count++] = aircraft;
    }
    cJSON_Delete(document);
    return out->count ? FLIGHT_PARSE_OK : FLIGHT_PARSE_EMPTY;
}

flight_availability flight_weather_status(const flight_weather *report, const char *icao,
                                          flight_report_type type, int64_t now)
{
    char station[5];
    if (!report || report->type != type || !report->text[0] || !flight_icao_parse(icao, station) ||
        memcmp(report->icao, station, sizeof station) ||
        (type != FLIGHT_METAR && type != FLIGHT_TAF))
        return FLIGHT_UNAVAILABLE;
    return report->refresh_failed || report->fetched_at > now ||
           report->reported_at <= 0 || report->reported_at > now ||
           (type == FLIGHT_METAR && now - report->reported_at > 90 * 60) ||
           (type == FLIGHT_TAF && report->valid_until <= now)
           ? FLIGHT_STALE : FLIGHT_CURRENT;
}

flight_availability flight_traffic_status(const flight_traffic *traffic, int64_t now)
{
    if (!traffic || traffic->fetched_at <= 0) return FLIGHT_UNAVAILABLE;
    return traffic->refresh_failed || now < traffic->fetched_at ||
           now - traffic->fetched_at > 120 ? FLIGHT_STALE : FLIGHT_CURRENT;
}

bool flight_weather_nearest(const char *json, size_t length, double latitude, double longitude,
                            int64_t now, char icao[5])
{
    static const double rad = 0.017453292519943295;
    if (!icao || !isfinite(latitude) || !isfinite(longitude) ||
        fabs(latitude) > 90 || fabs(longitude) > 180 || now < 5400)
        return false;
    cJSON *document = parse_document(json, length);
    if (!cJSON_IsArray(document)) {
        cJSON_Delete(document);
        return false;
    }
    char closest[5] = {0};
    double best = 2;
    const cJSON *item;
    cJSON_ArrayForEach(item, document) {
        char candidate[5];
        const cJSON *lat = field(item, "lat"), *lon = field(item, "lon");
        int64_t observed = report_time(field(item, "obsTime"));
        const char *raw = cJSON_GetStringValue(field(item, "rawOb"));
        if (!flight_icao_parse(cJSON_GetStringValue(field(item, "icaoId")), candidate) ||
            !bounded_number(lat, -90, 90) || !bounded_number(lon, -180, 180) ||
            !raw || !*raw || observed < now - 5400 || observed > now)
            continue;
        double dy = sin((lat->valuedouble - latitude) * rad / 2);
        double dx = sin((lon->valuedouble - longitude) * rad / 2);
        double distance = dy * dy + cos(latitude * rad) * cos(lat->valuedouble * rad) * dx * dx;
        if (distance < best) {
            best = distance;
            memcpy(closest, candidate, sizeof closest);
        }
    }
    cJSON_Delete(document);
    if (!closest[0]) return false;
    memcpy(icao, closest, sizeof closest);
    return true;
}
