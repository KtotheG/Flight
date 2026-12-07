#ifndef FLIGHT_DATA_H
#define FLIGHT_DATA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FLIGHT_REPORT_CAPACITY 2048
#define FLIGHT_AIRCRAFT_LIMIT 64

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
} flight_aircraft;

typedef struct {
    flight_aircraft aircraft[FLIGHT_AIRCRAFT_LIMIT];
    size_t count;
    int64_t fetched_at;
    bool truncated;
    bool refresh_failed;
} flight_traffic;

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
flight_parse_result flight_atis_parse(flight_weather *out, const char *icao, const char *json,
                                      size_t length, int64_t fetched_at);
/* Use catalog provenance to select the actual station type before reading MADIS HF. */
flight_report_type flight_surface_catalog(const char *icao, const char *json, size_t length);
flight_parse_result flight_surface_parse(flight_weather *out, flight_report_type type,
                                         const char *icao, const char *csv, size_t length,
                                         int64_t fetched_at);
flight_parse_result flight_traffic_parse(flight_traffic *out, const char *json, size_t length,
                                        int64_t fetched_at);
flight_availability flight_weather_status(const flight_weather *report, const char *icao,
                                          flight_report_type type, int64_t now);
flight_availability flight_traffic_status(const flight_traffic *traffic, int64_t now);

#endif
