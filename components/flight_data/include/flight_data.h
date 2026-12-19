#ifndef FLIGHT_DATA_H
#define FLIGHT_DATA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FLIGHT_REPORT_CAPACITY 2048
#define FLIGHT_AIRCRAFT_LIMIT 64
/* Parser still accepts a position this old. seen_pos of 121 is rejected. */
#define FLIGHT_SEEN_POS_MAX_S 120.0
/* Feed and map drop a position once its provider-derived age exceeds this.
   readsb stops publishing lat/lon once they are older than about 60 s. */
#define FLIGHT_POSITION_STALE_S 60.0
/* A record may feed a future alert only while its position is this fresh. */
#define FLIGHT_ALERT_FRESH_S 30.0

/*
 * Aircraft contract, 2026-12-10 (grok/aircraft-pipeline).
 *
 * Fields below the original eight are appended. Existing designated and
 * positional initializers of the original members still compile; new members
 * zero-initialize. Zero means: squawk unknown, emergency unknown, db_flags
 * absent (-1 is the parsed "absent" sentinel — a zeroed struct also has
 * db_flags 0, so callers that build records by hand must set db_flags to -1
 * when the provider omitted it), military false, positioned false,
 * position_time_ms 0, distance_nm 0. The parser sets distance_nm to -1 when
 * it did not measure from home.
 *
 * position_age_s is readsb seen_pos (seconds before the provider's now), not
 * the age of the HTTP response. position_time_ms is provider now minus
 * seen_pos, in Unix milliseconds. Flight age at a later device clock reading
 * is that seen_pos plus time since the snapshot was received. Do not subtract
 * the device clock from position_time_ms: that folds in clock skew.
 *
 * ownOp is intentionally not a field. On adsb.fi it is the registered owner,
 * not the operating airline. Do not label it "operator".
 *
 * db_flags follows readsb: military = db_flags & 1, interesting & 2,
 * PIA & 4, LADD & 8. military is true only when db_flags was present and
 * bit 0 is set. Absent db_flags stays -1 and military stays false.
 *
 * squawk is four octal digits or "". emergency "none" is FLIGHT_EMERGENCY_NONE,
 * not unknown and not a boolean. Compare the enum; do not treat it as truthy.
 *
 * flight_aircraft_alert_eligible is the only gate a future alert may use.
 * It is true only for a positioned record whose provider-derived position age
 * is within FLIGHT_ALERT_FRESH_S. A squawk alone, including 7500/7600/7700,
 * is not enough.
 */
typedef enum {
    FLIGHT_EMERGENCY_UNKNOWN = 0,
    FLIGHT_EMERGENCY_NONE,
    FLIGHT_EMERGENCY_GENERAL,
    FLIGHT_EMERGENCY_LIFEGUARD,
    FLIGHT_EMERGENCY_MINFUEL,
    FLIGHT_EMERGENCY_NORDO,
    FLIGHT_EMERGENCY_UNLAWFUL,
    FLIGHT_EMERGENCY_DOWNED,
    FLIGHT_EMERGENCY_RESERVED
} flight_emergency;

typedef enum {
    FLIGHT_METAR, FLIGHT_TAF, FLIGHT_ATIS, FLIGHT_ASOS, FLIGHT_AWOS,
    FLIGHT_REPORT_TYPES
} flight_report_type;

typedef enum {
    FLIGHT_UNAVAILABLE, FLIGHT_CURRENT, FLIGHT_STALE
} flight_availability;

typedef struct {
    flight_report_type type;
    char icao[5];
    char text[FLIGHT_REPORT_CAPACITY];
    int64_t fetched_at;
    int64_t reported_at;
    int64_t valid_until;
    bool refresh_failed;
} flight_weather;

typedef struct {
    char hex[7];
    char callsign[9];
    double latitude;
    double longitude;
    int altitude_ft;
    bool altitude_known;
    bool on_ground;
    double position_age_s;
    char squawk[5];
    flight_emergency emergency;
    int db_flags;
    bool military;
    bool positioned;
    int64_t position_time_ms;
    int16_t ground_speed_kt, track_deg; /* -1 when unavailable */
    double distance_nm;
    /* True-north bearings in [0, 360). Zero is north when marked known. */
    float true_heading_deg;
    float ground_track_deg;
    bool true_heading_known;
    bool ground_track_known;
    /* Appended 2026-12-14: ADS-B emitter category "A0".."D7" from readsb
       "category", or "" when absent or malformed. */
    char category[3];
} flight_aircraft;

typedef struct {
    flight_aircraft aircraft[FLIGHT_AIRCRAFT_LIMIT];
    size_t count;
    int64_t fetched_at;
    bool truncated;
    bool refresh_failed;
    int64_t provider_now_ms;
    int64_t provider_skew_ms;
    bool provider_time_known;
    char provider[16];
    /* RAM only. Clock origin is shared with the feed scheduler. */
    int64_t received_mono_ms;
    int64_t elapsed_ms;
    bool has_mono_clock;
} flight_traffic;

typedef struct {
    int64_t fetched_at;
    double home_lat;
    double home_lon;
    const char *follow_id; /* Optional canonical six-character ICAO ID. */
} flight_traffic_query;

typedef enum {
    FLIGHT_PARSE_INVALID, FLIGHT_PARSE_EMPTY, FLIGHT_PARSE_OK
} flight_parse_result;

/* Each cache is owned by one worker. Publish copies to the UI thread. */
bool flight_icao_parse(const char *input, char output[5]);
bool flight_weather_nearest(const char *json, size_t length, double latitude, double longitude,
                            int64_t now, char icao[5]);
flight_parse_result flight_weather_parse(flight_weather *out, flight_report_type type,
                                        const char *icao, const char *json, size_t length,
                                        int64_t fetched_at);
/* Requires an initialized cache. Older same-station reports mark it stale. */
flight_parse_result flight_weather_refresh(flight_weather *out, flight_report_type type,
                                        const char *icao, const char *json, size_t length,
                                        int64_t fetched_at);
flight_parse_result flight_atis_parse(flight_weather *out, const char *icao, const char *json,
                                      size_t length, int64_t fetched_at);
/* Use catalog provenance to select the actual station type before reading MADIS HF. */
flight_report_type flight_surface_catalog(const char *icao, const char *json, size_t length);
flight_parse_result flight_surface_parse(flight_weather *out, flight_report_type type,
                                         const char *icao, const char *csv, size_t length,
                                         int64_t fetched_at);
flight_parse_result flight_traffic_parse(flight_traffic *out, const char *json, size_t length,
                                        int64_t fetched_at);
/* Nearest-first under FLIGHT_AIRCRAFT_LIMIT, measured from the query center.
   A fresh, supplied follow_id may replace the furthest retained row. Drops
   positions with seen_pos above FLIGHT_POSITION_STALE_S. */
flight_parse_result flight_traffic_parse_near(flight_traffic *out, const char *json, size_t length,
                                             const flight_traffic_query *query);
/* Sample at publication and before rendering. Parser-only snapshots without
   a monotonic receipt continue using their UTC receipt. */
void flight_traffic_sample_clock(flight_traffic *traffic, int64_t mono_ms);

/* Provider-derived age: seen_pos plus elapsed time since receipt. */
double flight_aircraft_position_age_s(const flight_traffic *traffic, const flight_aircraft *aircraft,
                                     int64_t device_now_s);
bool flight_aircraft_detail(char *out, size_t capacity, const flight_traffic *traffic,
                            const flight_aircraft *a, int64_t now, bool stale, bool previous_range);
/* Display-only distance; unavailable Home (nonfinite or out of bounds) shows Unknown. */
bool flight_aircraft_detail_from_home(char *out, size_t capacity, const flight_traffic *traffic,
                                      const flight_aircraft *a, int64_t now, bool stale,
                                      bool previous_range, double home_lat, double home_lon);
/* True only when the record is positioned and its position age is fresh. */
bool flight_aircraft_alert_eligible(const flight_traffic *traffic, const flight_aircraft *aircraft,
                                   int64_t device_now_s);
/* Compare only snapshots of the same location and range. The caller supplies
   that pair. An older known timestamp for the same provider is rejected until
   a later snapshot reaches the last accepted provider time, including when the
   older timestamps are increasing. Unknown clocks and a different provider
   are accepted. An exact replay keeps the first receipt time. */
bool flight_traffic_accept_snapshot(flight_traffic *next, const flight_traffic *previous);

/* Remove records whose provider-derived position age exceeds max_age_s.
   Pass FLIGHT_POSITION_STALE_S in production. */
void flight_traffic_expire(flight_traffic *traffic, int64_t device_now_s, double max_age_s);
flight_availability flight_weather_status(const flight_weather *report, const char *icao,
                                          flight_report_type type, int64_t now);
flight_availability flight_traffic_status(const flight_traffic *traffic, int64_t now);

#endif
