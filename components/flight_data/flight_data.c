#include "flight_data.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"

#define MAX_RESPONSE_BYTES (256U * 1024U)

bool flight_icao_parse(const char *input, char output[5])
{
    char normalized[5] = {0};
    if (!input || !output || strlen(input) != 4) return false;
    for (size_t i = 0; i < 4; ++i) {
        char ch = input[i];
        if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
        if (ch < 'A' || ch > 'Z') return false;
        normalized[i] = ch;
    }
    memcpy(output, normalized, sizeof normalized);
    return true;
}

static const cJSON *field(const cJSON *object, const char *key)
{
    return cJSON_GetObjectItemCaseSensitive(object, key);
}

/* cJSON exposes decoded strings as NUL-terminated C strings. An escaped
   NUL would silently truncate an identifier, value or object key. Reject it
   before decoding, while allowing a literal escaped backslash followed by
   u0000. The JSON parser still validates string and escape syntax. */
static bool contains_json_nul(const char *json, size_t length)
{
    bool in_string = false;
    for (size_t i = 0; i < length; ++i) {
        if (json[i] == '"') in_string = !in_string;
        else if (in_string && json[i] == '\\' && i + 1 < length) {
            ++i;
            if (length - i >= 5 && memcmp(json + i, "u0000", 5) == 0)
                return true;
        }
    }
    return false;
}

static cJSON *parse_document(const char *json, size_t length)
{
    const char *end = NULL;
    if (!json || !length || length > MAX_RESPONSE_BYTES || memchr(json, 0, length) ||
        contains_json_nul(json, length))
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

static int64_t utc_time(const char *iso)
{
    if (!iso) return 0;
    size_t size = strlen(iso);
    if ((size != 20 && size != 24) || iso[size - 1] != 'Z' || iso[4] != '-' || iso[7] != '-' ||
        iso[10] != 'T' || iso[13] != ':' || iso[16] != ':' ||
        (size == 24 && iso[19] != '.'))
        return 0;
    const int positions[] = {0, 5, 8, 11, 14, 17, 20};
    const int widths[] = {4, 2, 2, 2, 2, 2, 3};
    int values[7] = {0};
    for (size_t i = 0; i < (size == 24 ? 7U : 6U); ++i) {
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

static flight_parse_result parse_weather(flight_weather *out, flight_report_type type,
                                         const char *icao, const char *json, size_t length,
                                         int64_t fetched_at, bool refresh)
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
                                                : utc_time(cJSON_GetStringValue(field(item, "issueTime")));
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
    /* A delayed response must not replace newer weather. Accept equal
       timestamps for corrections and allow recovery after a clock rollback. */
    if (refresh && !empty && out->type == type && !memcmp(out->icao, station, sizeof station) &&
        out->reported_at <= fetched_at && next.reported_at < out->reported_at) {
        out->refresh_failed = true;
        return FLIGHT_PARSE_INVALID;
    }
    *out = next;
    return empty ? FLIGHT_PARSE_EMPTY : FLIGHT_PARSE_OK;
}

flight_parse_result flight_weather_parse(flight_weather *out, flight_report_type type,
                                        const char *icao, const char *json, size_t length,
                                        int64_t fetched_at)
{
    return parse_weather(out, type, icao, json, length, fetched_at, false);
}

flight_parse_result flight_weather_refresh(flight_weather *out, flight_report_type type,
                                        const char *icao, const char *json, size_t length,
                                        int64_t fetched_at)
{
    return parse_weather(out, type, icao, json, length, fetched_at, true);
}

static bool bounded_number(const cJSON *item, double minimum, double maximum)
{
    return cJSON_IsNumber(item) && isfinite(item->valuedouble) &&
           item->valuedouble >= minimum && item->valuedouble <= maximum;
}

static int64_t provider_now_ms(const cJSON *item)
{
    if (!cJSON_IsNumber(item) || !isfinite(item->valuedouble)) return 0;
    double value = item->valuedouble;
    /* Live adsb.fi and adsb.lol send Unix milliseconds. readsb's file format
       documents seconds. Both are accepted; values outside either window are not. */
    if (value >= 1e12 && value < 1e14) return (int64_t)llround(value);
    if (value >= 1e9 && value < 1e11) return (int64_t)llround(value * 1000.0);
    return 0;
}

static flight_emergency parse_emergency(const char *text)
{
    static const char *const names[] = {
        "none", "general", "lifeguard", "minfuel", "nordo", "unlawful", "downed", "reserved"
    };
    static const flight_emergency values[] = {
        FLIGHT_EMERGENCY_NONE, FLIGHT_EMERGENCY_GENERAL, FLIGHT_EMERGENCY_LIFEGUARD,
        FLIGHT_EMERGENCY_MINFUEL, FLIGHT_EMERGENCY_NORDO, FLIGHT_EMERGENCY_UNLAWFUL,
        FLIGHT_EMERGENCY_DOWNED, FLIGHT_EMERGENCY_RESERVED
    };
    char normalized[16];
    size_t length;
    if (!text || !*text) return FLIGHT_EMERGENCY_UNKNOWN;
    length = strlen(text);
    if (length >= sizeof normalized) return FLIGHT_EMERGENCY_UNKNOWN;
    for (size_t i = 0; i < length; ++i) {
        char ch = text[i];
        if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
        normalized[i] = ch;
    }
    normalized[length] = 0;
    for (size_t i = 0; i < sizeof names / sizeof names[0]; ++i)
        if (strcmp(normalized, names[i]) == 0) return values[i];
    return FLIGHT_EMERGENCY_UNKNOWN;
}

static bool octal_squawk(const char *text)
{
    if (!text || strlen(text) != 4) return false;
    for (int i = 0; i < 4; ++i)
        if (text[i] < '0' || text[i] > '7') return false;
    return true;
}

static bool parse_bearing(const cJSON *item, float *degrees)
{
    if (!bounded_number(item, 0, 360)) return false;
    float value = (float)item->valuedouble;
    /* 360 and the final representable fraction rounded up are due north. */
    *degrees = value == 360.0f ? 0.0f : value;
    return true;
}

/* Canonical ICAO addresses fit in 24 bits. UINT32_MAX marks a bad key. */
static uint32_t aircraft_key(const cJSON *item)
{
    const char *hex = cJSON_GetStringValue(field(item, "hex"));
    if (!hex || strlen(hex) != 6) return UINT32_MAX;
    uint32_t key = 0;
    for (size_t i = 0; i < 6; ++i) {
        char ch = hex[i];
        if (ch >= 'A' && ch <= 'F') ch += 'a' - 'A';
        if (ch >= '0' && ch <= '9') key = (key << 4) | (uint32_t)(ch - '0');
        else if (ch >= 'a' && ch <= 'f') key = (key << 4) | (uint32_t)(ch - 'a' + 10);
        else return UINT32_MAX;
    }
    return key;
}

static bool aircraft_position_valid(const cJSON *item, double max_seen)
{
    return bounded_number(field(item, "lat"), -90, 90) &&
           bounded_number(field(item, "lon"), -180, 180) &&
           bounded_number(field(item, "seen_pos"), 0, max_seen);
}

static void aircraft_parse(flight_aircraft *out, const cJSON *item, uint32_t key, int64_t now_ms)
{
    const cJSON *lat = field(item, "lat");
    const cJSON *lon = field(item, "lon");
    const cJSON *seen = field(item, "seen_pos");
    *out = (flight_aircraft){
        .latitude = lat->valuedouble, .longitude = lon->valuedouble,
        .position_age_s = seen->valuedouble, .db_flags = -1, .distance_nm = -1,
        .positioned = true
    };
    static const char hex_digits[] = "0123456789abcdef";
    for (size_t i = 6; i > 0; --i) {
        out->hex[i - 1] = hex_digits[key & 15];
        key >>= 4;
    }
    const cJSON *gs = field(item, "gs"), *track = field(item, "track");
    out->ground_speed_kt = bounded_number(gs, 0, 2500) ? (int16_t)lround(gs->valuedouble) : -1;
    out->true_heading_known = parse_bearing(field(item, "true_heading"), &out->true_heading_deg);
    out->ground_track_known = parse_bearing(track, &out->ground_track_deg);
    out->track_deg = out->ground_track_known ? (int16_t)(lround(track->valuedouble) % 360) : -1;
    if (now_ms > 0) {
        int64_t age_ms = (int64_t)llround(seen->valuedouble * 1000.0);
        out->position_time_ms = age_ms < now_ms ? now_ms - age_ms : 0;
    }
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
    const char *squawk = cJSON_GetStringValue(field(item, "squawk"));
    if (octal_squawk(squawk)) memcpy(out->squawk, squawk, 4);
    out->emergency = parse_emergency(cJSON_GetStringValue(field(item, "emergency")));
    const char *category = cJSON_GetStringValue(field(item, "category"));
    if (category && category[0] >= 'A' && category[0] <= 'D' &&
        category[1] >= '0' && category[1] <= '7' && !category[2])
        memcpy(out->category, category, 2);
    const cJSON *flags = field(item, "dbFlags");
    if (bounded_number(flags, 0, 255) && floor(flags->valuedouble) == flags->valuedouble) {
        out->db_flags = (int)flags->valuedouble;
        out->military = (out->db_flags & 1) != 0;
    }
}

static void stamp_provider_time(flight_traffic *out, const cJSON *document, int64_t fetched_at)
{
    int64_t now_ms = provider_now_ms(field(document, "now"));
    out->provider_now_ms = now_ms;
    out->provider_time_known = now_ms > 0;
    if (now_ms > 0 && fetched_at > 0)
        out->provider_skew_ms = now_ms - fetched_at * 1000;
}

static bool usable_home(double latitude, double longitude)
{
    return isfinite(latitude) && isfinite(longitude) &&
           fabs(latitude) <= 90.0 && fabs(longitude) <= 180.0;
}

static double distance_nm(double lat1, double lon1, double lat2, double lon2)
{
    const double rad = 0.017453292519943295;
    double dlat = (lat2 - lat1) * rad;
    double dlon = (lon2 - lon1) * rad;
    double chord = sin(dlat / 2) * sin(dlat / 2) +
                   cos(lat1 * rad) * cos(lat2 * rad) * sin(dlon / 2) * sin(dlon / 2);
    if (chord < 0) chord = 0;
    if (chord > 1) chord = 1;
    return (6371008.8 / 1852.0) * 2 * atan2(sqrt(chord), sqrt(1 - chord));
}

static int aircraft_nearer(const flight_aircraft *a, const flight_aircraft *b)
{
    if (a->distance_nm < b->distance_nm) return -1;
    if (a->distance_nm > b->distance_nm) return 1;
    if (a->position_age_s < b->position_age_s) return -1;
    if (a->position_age_s > b->position_age_s) return 1;
    return strcmp(a->hex, b->hex);
}

static void keep_aircraft(flight_traffic *out, const flight_aircraft *candidate,
                          uint32_t *provider_order, uint32_t order)
{
    size_t index = 0;
    if (out->count == FLIGHT_AIRCRAFT_LIMIT) {
        const size_t last = FLIGHT_AIRCRAFT_LIMIT - 1;
        out->truncated = true;
        if (provider_order ? provider_order[last] <= order :
                             aircraft_nearer(candidate, &out->aircraft[last]) >= 0)
            return;
        --out->count;
    }
    while (index < out->count &&
           (provider_order ? provider_order[index] < order :
                             aircraft_nearer(&out->aircraft[index], candidate) < 0))
        ++index;
    memmove(&out->aircraft[index + 1], &out->aircraft[index],
            (out->count - index) * sizeof *out->aircraft);
    out->aircraft[index] = *candidate;
    if (provider_order) {
        memmove(&provider_order[index + 1], &provider_order[index],
                (out->count - index) * sizeof *provider_order);
        provider_order[index] = order;
    }
    out->count++;
}

/* For equal age, order by coordinates then by the position's metadata so
   duplicate provider rows cannot make an inspector depend on input order. */
static bool prefer_observation(const flight_aircraft *a, const flight_aircraft *b)
{
#define LOWER_FIRST(member) do { if (a->member != b->member) return a->member < b->member; } while (0)
    LOWER_FIRST(position_age_s);
    LOWER_FIRST(latitude);
    LOWER_FIRST(longitude);
    int call = strcmp(a->callsign, b->callsign);
    if (call) return call < 0;
    int squawk = strcmp(a->squawk, b->squawk);
    if (squawk) return squawk < 0;
    int category = strcmp(a->category, b->category);
    if (category) return category < 0;
    LOWER_FIRST(altitude_known);
    LOWER_FIRST(altitude_ft);
    LOWER_FIRST(on_ground);
    LOWER_FIRST(emergency);
    LOWER_FIRST(db_flags);
    LOWER_FIRST(ground_speed_kt);
    LOWER_FIRST(track_deg);
    LOWER_FIRST(true_heading_known);
    LOWER_FIRST(true_heading_deg);
    LOWER_FIRST(ground_track_known);
    LOWER_FIRST(ground_track_deg);
#undef LOWER_FIRST
    return false;
}

typedef struct {
    const cJSON *item;
    uint32_t key;
    uint32_t order;
} aircraft_row;

static int compare_aircraft_rows(const void *left, const void *right)
{
    const aircraft_row *a = left, *b = right;
    if (a->key != b->key) return a->key < b->key ? -1 : 1;
    return (a->order > b->order) - (a->order < b->order);
}

static flight_parse_result parse_traffic(flight_traffic *out, const char *json, size_t length,
                                         int64_t fetched_at, const flight_traffic_query *near)
{
    cJSON *document = parse_document(json, length);
    const cJSON *items = field(document, "ac");
    if (!cJSON_IsArray(items)) {
        cJSON_Delete(document);
        return FLIGHT_PARSE_INVALID;
    }

    /* Index the entire bounded response before applying the 64-position
       output cap. A later duplicate can replace a nearer but older row. */
    size_t capacity = 0;
    const double max_seen = near ? FLIGHT_POSITION_STALE_S : FLIGHT_SEEN_POS_MAX_S;
    const cJSON *item;
    cJSON_ArrayForEach(item, items) {
        if (aircraft_position_valid(item, max_seen) && aircraft_key(item) != UINT32_MAX)
            ++capacity;
    }
    aircraft_row local_rows[FLIGHT_AIRCRAFT_LIMIT];
    aircraft_row *rows = capacity <= FLIGHT_AIRCRAFT_LIMIT ? local_rows :
                         malloc(capacity * sizeof *rows);
    if (!rows) {
        cJSON_Delete(document);
        return FLIGHT_PARSE_INVALID;
    }
    size_t count = 0;
    cJSON_ArrayForEach(item, items) {
        if (!aircraft_position_valid(item, max_seen)) continue;
        uint32_t key = aircraft_key(item);
        if (key != UINT32_MAX) {
            rows[count] = (aircraft_row){item, key, (uint32_t)count};
            ++count;
        }
    }
    qsort(rows, count, sizeof *rows, compare_aircraft_rows);

    *out = (flight_traffic){.fetched_at = fetched_at};
    stamp_provider_time(out, document, fetched_at);
    uint32_t provider_order[FLIGHT_AIRCRAFT_LIMIT];
    flight_aircraft follow = {0};
    for (size_t i = 0; i < count;) {
        const uint32_t key = rows[i].key, first_order = rows[i].order;
        flight_aircraft winner;
        aircraft_parse(&winner, rows[i++].item, key, out->provider_now_ms);
        while (i < count && rows[i].key == key) {
            flight_aircraft candidate;
            aircraft_parse(&candidate, rows[i++].item, key, out->provider_now_ms);
            if (prefer_observation(&candidate, &winner)) winner = candidate;
        }
        if (near)
            winner.distance_nm = distance_nm(near->home_lat, near->home_lon,
                                              winner.latitude, winner.longitude);
        if (near && near->follow_id && winner.position_age_s <= FLIGHT_ALERT_FRESH_S &&
            !strcmp(winner.hex, near->follow_id))
            follow = winner;
        keep_aircraft(out, &winner, near ? NULL : provider_order, first_order);
    }
    /* The canonical Follow row may sit beyond the nearest 64. Use one
       existing slot only when it would otherwise be locally discarded. */
    if (follow.hex[0] && out->truncated) {
        bool selected = false;
        for (size_t i = 0; i < out->count; ++i)
            if (!strcmp(out->aircraft[i].hex, follow.hex)) selected = true;
        if (!selected) out->aircraft[out->count - 1] = follow;
    }
    if (rows != local_rows) free(rows);
    cJSON_Delete(document);
    return out->count ? FLIGHT_PARSE_OK : FLIGHT_PARSE_EMPTY;
}

flight_parse_result flight_traffic_parse(flight_traffic *out, const char *json, size_t length,
                                        int64_t fetched_at)
{
    if (!out || fetched_at <= 0) return FLIGHT_PARSE_INVALID;
    return parse_traffic(out, json, length, fetched_at, NULL);
}

flight_parse_result flight_traffic_parse_near(flight_traffic *out, const char *json, size_t length,
                                             const flight_traffic_query *query)
{
    if (!out || !query || query->fetched_at <= 0 ||
        !usable_home(query->home_lat, query->home_lon))
        return FLIGHT_PARSE_INVALID;
    return parse_traffic(out, json, length, query->fetched_at, query);
}

void flight_traffic_sample_clock(flight_traffic *traffic, int64_t mono_ms)
{
    if (!traffic || !traffic->has_mono_clock || traffic->received_mono_ms < 0 ||
        mono_ms < traffic->received_mono_ms) return;
    int64_t elapsed = mono_ms - traffic->received_mono_ms;
    if (elapsed > traffic->elapsed_ms) traffic->elapsed_ms = elapsed;
}

double flight_aircraft_position_age_s(const flight_traffic *traffic, const flight_aircraft *aircraft,
                                     int64_t device_now_s)
{
    double elapsed = 0;
    if (!traffic || !aircraft || !aircraft->positioned ||
        !isfinite(aircraft->latitude) || !isfinite(aircraft->longitude))
        return INFINITY;
    if (traffic->fetched_at <= 0) return INFINITY;
    if (device_now_s > traffic->fetched_at)
        elapsed = (double)(device_now_s - traffic->fetched_at);
    /* UTC and uptime measure the same interval. Never add them together. */
    if (traffic->has_mono_clock)
        elapsed = fmax(elapsed, traffic->elapsed_ms / 1000.0);
    /* position_time_ms is rounded for the timestamp. Keep the original
       seen_pos precision for alert and expiry comparisons. */
    if (!isfinite(aircraft->position_age_s) || aircraft->position_age_s < 0)
        return INFINITY;
    return aircraft->position_age_s + elapsed;
}

static const char *emergency_label(flight_emergency emergency)
{
    switch (emergency) {
    case FLIGHT_EMERGENCY_GENERAL: return "general";
    case FLIGHT_EMERGENCY_LIFEGUARD: return "lifeguard";
    case FLIGHT_EMERGENCY_MINFUEL: return "minfuel";
    case FLIGHT_EMERGENCY_NORDO: return "nordo";
    case FLIGHT_EMERGENCY_UNLAWFUL: return "unlawful";
    case FLIGHT_EMERGENCY_DOWNED: return "downed";
    case FLIGHT_EMERGENCY_RESERVED: return "reserved";
    default: return NULL;
    }
}

bool flight_aircraft_detail(char *out, size_t capacity, const flight_traffic *traffic,
                            const flight_aircraft *a, int64_t now, bool stale, bool previous_range)
{
    if (!out || !capacity) return false;
    out[0] = 0;
    double age = flight_aircraft_position_age_s(traffic, a, now);
    if (!isfinite(age) || age < 0 || age > FLIGHT_POSITION_STALE_S) return false;
    char altitude[24] = "Unknown", distance[24] = "Unknown";
    char speed[16] = "Unknown", track[16] = "Unknown";
    if (a->on_ground) strcpy(altitude, "On ground");
    else if (a->altitude_known) snprintf(altitude, sizeof altitude, "%d ft", a->altitude_ft);
    if (a->ground_speed_kt >= 0) snprintf(speed, sizeof speed, "%d kt", a->ground_speed_kt);
    if (a->track_deg >= 0) snprintf(track, sizeof track, "%03d deg", a->track_deg);
    if (isfinite(a->distance_nm) && a->distance_nm >= 0)
        snprintf(distance, sizeof distance, "%.1f NM", a->distance_nm);
    const char *emergency = emergency_label(a->emergency);
    int n = snprintf(out, capacity,
                     "%s%s%s\n%s  |  ICAO %s\nPosition age %.1f s\nDistance %s\n"
                     "Altitude %s\nGround speed %s\nTrack %s\n%.4f, %.4f\nSquawk %s%s%s%s",
                     stale || previous_range ? "STALE  " : "",
                     traffic->provider[0] ? traffic->provider : "Aircraft feed",
                     previous_range ? " (previous range)" : "",
                     a->callsign[0] ? a->callsign : "No callsign", a->hex, age, distance,
                     altitude, speed, track, a->latitude, a->longitude,
                     a->squawk[0] ? a->squawk : "Unknown", emergency ? "\nEmergency: " : "",
                     emergency ? emergency : "", a->military ? "\nMilitary" : "");
    if (n >= 0 && (size_t)n < capacity) return true;
    out[0] = 0;
    return false;
}

bool flight_aircraft_detail_from_home(char *out, size_t capacity, const flight_traffic *traffic,
                                      const flight_aircraft *a, int64_t now, bool stale,
                                      bool previous_range, double home_lat, double home_lon)
{
    if (!a) return flight_aircraft_detail(out, capacity, traffic, a, now, stale, previous_range);

    /* The snapshot keeps its query-relative distance for ranking/filtering. */
    flight_aircraft detail = *a;
    detail.distance_nm = usable_home(home_lat, home_lon) && usable_home(a->latitude, a->longitude)
        ? distance_nm(home_lat, home_lon, a->latitude, a->longitude) : -1;
    return flight_aircraft_detail(out, capacity, traffic, &detail, now, stale, previous_range);
}

bool flight_aircraft_alert_eligible(const flight_traffic *traffic, const flight_aircraft *aircraft,
                                   int64_t device_now_s)
{
    double age;
    if (!aircraft || !aircraft->positioned || !aircraft->hex[0] ||
        fabs(aircraft->latitude) > 90 || fabs(aircraft->longitude) > 180)
        return false;
    age = flight_aircraft_position_age_s(traffic, aircraft, device_now_s);
    return isfinite(age) && age >= 0 && age <= FLIGHT_ALERT_FRESH_S;
}

bool flight_traffic_accept_snapshot(flight_traffic *next, const flight_traffic *previous)
{
    if (!next) return false;
    if (!previous || !next->provider_time_known || !previous->provider_time_known ||
        next->provider_now_ms <= 0 || previous->provider_now_ms <= 0 ||
        !next->provider[0] || strcmp(next->provider, previous->provider) != 0)
        return true;
    if (next->provider_now_ms < previous->provider_now_ms) return false;
    if (next->provider_now_ms == previous->provider_now_ms && previous->fetched_at > 0) {
        /* Retain the anchor even after all positions have expired. */
        if (previous->fetched_at > next->fetched_at) return false;
        next->fetched_at = previous->fetched_at;
        next->provider_skew_ms = previous->provider_skew_ms;
        next->received_mono_ms = previous->received_mono_ms;
        next->elapsed_ms = previous->elapsed_ms;
        next->has_mono_clock = previous->has_mono_clock;
    }
    return true;
}

void flight_traffic_expire(flight_traffic *traffic, int64_t device_now_s, double max_age_s)
{
    size_t kept = 0;
    if (!traffic) return;
    if (!(max_age_s > 0)) max_age_s = FLIGHT_POSITION_STALE_S;
    for (size_t i = 0; i < traffic->count; ++i) {
        double age = flight_aircraft_position_age_s(traffic, &traffic->aircraft[i], device_now_s);
        if (!isfinite(age) || age > max_age_s) continue;
        if (kept != i) traffic->aircraft[kept] = traffic->aircraft[i];
        ++kept;
    }
    traffic->count = kept;
}

flight_parse_result flight_atis_parse(flight_weather *out, const char *icao, const char *json,
                                      size_t length, int64_t fetched_at)
{
    flight_weather next = {.type = FLIGHT_ATIS, .fetched_at = fetched_at};
    if (!out || !flight_icao_parse(icao, next.icao) || fetched_at <= 0)
        return FLIGHT_PARSE_INVALID;
    cJSON *document = parse_document(json, length);
    const cJSON *result = field(document, "result");
    const cJSON *report = field(result, "structuredContent");
    if (cJSON_IsFalse(field(result, "isError")) && cJSON_IsObject(report) && !report->child) {
        cJSON_Delete(document);
        *out = next;
        return FLIGHT_PARSE_EMPTY;
    }
    const char *id = cJSON_GetStringValue(field(report, "airport_id"));
    const char *text = cJSON_GetStringValue(field(report, "text"));
    const char *kind = cJSON_GetStringValue(field(report, "display_type"));
    if (!cJSON_IsFalse(field(result, "isError")) || !id || strcmp(id, next.icao) ||
        !kind || (strcmp(kind, "atis") && strcmp(kind, "arrival") && strcmp(kind, "departure")) ||
        !text || !*text || strlen(text) >= sizeof next.text) {
        cJSON_Delete(document);
        return FLIGHT_PARSE_INVALID;
    }
    next.reported_at = utc_time(cJSON_GetStringValue(field(report, "observed_at")));
    memcpy(next.text, text, strlen(text) + 1);
    cJSON_Delete(document);
    if (next.reported_at > fetched_at && next.reported_at - fetched_at > 300)
        return FLIGHT_PARSE_INVALID;
    *out = next;
    return FLIGHT_PARSE_OK;
}

flight_report_type flight_surface_catalog(const char *icao, const char *json, size_t length)
{
    char station[5];
    if (!flight_icao_parse(icao, station)) return FLIGHT_REPORT_TYPES;
    cJSON *document = parse_document(json, length);
    const cJSON *result = field(document, "result");
    const cJSON *records = field(field(result, "structuredContent"), "stations");
    flight_report_type type = FLIGHT_REPORT_TYPES;
    if (cJSON_IsFalse(field(result, "isError")) && cJSON_IsArray(records)) {
        const cJSON *record;
        cJSON_ArrayForEach(record, records) {
            const char *id = cJSON_GetStringValue(field(record, "icao"));
            const char *kind = cJSON_GetStringValue(field(record, "station_type"));
            if (!id || strcmp(id, station) || !kind) continue;
            flight_report_type candidate = FLIGHT_REPORT_TYPES;
            if (strcmp(kind, "ASOS") == 0) candidate = FLIGHT_ASOS;
            else if (strcmp(kind, "AWOS") == 0 || strncmp(kind, "AWOS-", 5) == 0)
                candidate = FLIGHT_AWOS;
            if (type != FLIGHT_REPORT_TYPES && candidate != type) {
                type = FLIGHT_REPORT_TYPES;
                break;
            }
            type = candidate;
        }
    }
    cJSON_Delete(document);
    return type;
}

flight_parse_result flight_surface_parse(flight_weather *out, flight_report_type type,
                                         const char *icao, const char *csv, size_t length,
                                         int64_t fetched_at)
{
    flight_weather next = {.type = type, .fetched_at = fetched_at};
    const char header[] = "station,valid,metar";
    if (!out || (type != FLIGHT_ASOS && type != FLIGHT_AWOS) ||
        !flight_icao_parse(icao, next.icao) || next.icao[0] != 'K' ||
        !csv || length > MAX_RESPONSE_BYTES || fetched_at <= 0 || memchr(csv, 0, length) ||
        length <= sizeof header || memcmp(csv, header, sizeof header - 1))
        return FLIGHT_PARSE_INVALID;
    const char *end = csv + length;
    const char *line = csv + sizeof header - 1;
    if (*line == '\r') ++line;
    if (*line++ != '\n') return FLIGHT_PARSE_INVALID;
    bool saw_rows = false;
    while (line < end) {
        const char *last = memchr(line, '\n', end - line);
        if (!last) last = end;
        const char *stop = last;
        if (stop > line && stop[-1] == '\r') --stop;
        if (stop > line) saw_rows = true;
        /* Require IEM station, UTC minute, raw matching ICAO and MADISHF marker. */
        if (stop - line >= 21 + 5 + 8 &&
            memcmp(line, next.icao + 1, 3) == 0 && line[3] == ',' && line[20] == ',' &&
            line[14] == ' ' && memcmp(line + 21, next.icao, 4) == 0 && line[25] == ' ' &&
            memcmp(stop - 8, " MADISHF", 8) == 0 &&
            (size_t)(stop - line - 21) < sizeof next.text) {
            char stamp[21];
            memcpy(stamp, line + 4, 16);
            stamp[10] = 'T';
            memcpy(stamp + 16, ":00Z", 5);
            int64_t issued = utc_time(stamp);
            if (issued > next.reported_at && issued <= fetched_at) {
                next.reported_at = issued;
                size_t bytes = stop - line - 21;
                memcpy(next.text, line + 21, bytes);
                next.text[bytes] = 0;
            }
        }
        line = last == end ? end : last + 1;
    }
    if (saw_rows && !next.text[0]) return FLIGHT_PARSE_INVALID;
    *out = next;
    return next.text[0] ? FLIGHT_PARSE_OK : FLIGHT_PARSE_EMPTY;
}

flight_availability flight_weather_status(const flight_weather *report, const char *icao,
                                          flight_report_type type, int64_t now)
{
    char station[5];
    if (!report || report->type != type || !report->text[0] || !flight_icao_parse(icao, station) ||
        memcmp(report->icao, station, sizeof station) ||
        type >= FLIGHT_REPORT_TYPES)
        return FLIGHT_UNAVAILABLE;
    return report->refresh_failed || report->fetched_at > now ||
           report->reported_at <= 0 || report->reported_at > now ||
           (type == FLIGHT_METAR && now - report->reported_at > 90 * 60) ||
           (type == FLIGHT_ATIS && now - report->reported_at > 45 * 60) ||
           ((type == FLIGHT_ASOS || type == FLIGHT_AWOS) && now - report->reported_at > 20 * 60) ||
           (type == FLIGHT_TAF && report->valid_until <= now)
           ? FLIGHT_STALE : FLIGHT_CURRENT;
}

flight_availability flight_traffic_status(const flight_traffic *traffic, int64_t now)
{
    if (!traffic || traffic->fetched_at <= 0) return FLIGHT_UNAVAILABLE;
    return traffic->refresh_failed || now < traffic->fetched_at ||
           (traffic->has_mono_clock && traffic->elapsed_ms > 120000) ||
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
