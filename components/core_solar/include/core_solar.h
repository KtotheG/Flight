/*
 * core_solar — solar elevation (NOAA general solar position algorithm, the
 * low-precision series used by the NOAA Global Monitoring Laboratory solar
 * calculator) and lighting classification for display dimming / night-light fade.
 *
 * Inputs are the SAVED home location and synchronized UTC time only; nothing
 * here reads GPS. Pure functions, no allocation, no global state.
 *
 * Accuracy: see host_tests/core/ and reviews/grok/ evidence note. Tolerances
 * were checked against an independent JPL DE421 ephemeris (Skyfield) and USNO
 * published rise/set/twilight times, not against the NOAA web page itself.
 */
#ifndef CORE_SOLAR_H
#define CORE_SOLAR_H

#include "core_location.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Supported time window for core_solar_position (series accuracy degrades outside). */
#define CORE_SOLAR_MIN_UTC (-2208988800LL) /* 1900-01-01T00:00:00Z */
#define CORE_SOLAR_MAX_UTC (4102444800LL)  /* 2100-01-01T00:00:00Z (exclusive) */
/* Earliest UTC accepted by core_solar_for_home: anything earlier means the RTC was
 * never synchronized (e.g. 1970 default). Bump when releasing firmware. */
#define CORE_SOLAR_MIN_SYNCED_UTC (1704067200LL) /* 2024-01-01T00:00:00Z */

/* Geometric (center of disc, no refraction) thresholds in degrees. */
#define CORE_SOLAR_DAY_ELEV_DEG (-0.833) /* sunrise/sunset: 34' refraction + 16' semidiameter */
#define CORE_SOLAR_CIVIL_ELEV_DEG (-6.0)
#define CORE_SOLAR_NAUTICAL_ELEV_DEG (-12.0)
#define CORE_SOLAR_ASTRO_ELEV_DEG (-18.0)

typedef enum {
    CORE_LIGHT_UNKNOWN = 0, /* invalid location/time: caller should keep a safe default */
    CORE_LIGHT_DAY,
    CORE_LIGHT_CIVIL_TWILIGHT,
    CORE_LIGHT_NAUTICAL_TWILIGHT,
    CORE_LIGHT_ASTRONOMICAL_TWILIGHT,
    CORE_LIGHT_NIGHT
} core_light_state_t;

typedef struct {
    double elevation_deg;          /* geometric elevation of sun center */
    double apparent_elevation_deg; /* with NOAA standard-atmosphere refraction */
    double declination_deg;
    double equation_of_time_min;
} core_solar_pos_t;

/* Continuous factors, 0..1. `day` = brightness of the daytime base layer
 * (never below 0.07 so the map stays legible); `lights` = opacity of the
 * night-city-lights layer. Same curves as baseline/v0.3 air_lighting(). */
typedef struct {
    double day;
    double lights;
} core_lighting_t;

/* lat/lon in degrees (east positive), UTC seconds since the Unix epoch.
 * False on NaN/inf/out-of-range location or time outside the supported window. */
bool core_solar_position(double lat_deg, double lon_deg, int64_t utc_s, core_solar_pos_t *out);

/* Classify a geometric elevation. NaN -> CORE_LIGHT_UNKNOWN. Lower bound inclusive. */
core_light_state_t core_solar_classify(double elevation_deg);
core_lighting_t core_solar_lighting(double elevation_deg);
const char *core_light_state_name(core_light_state_t s);

typedef struct {
    core_solar_pos_t pos;
    core_light_state_t state;
    core_lighting_t lighting;
} core_solar_result_t;

/* Convenience: lighting for the saved home at `utc_s`. Returns false (and
 * state UNKNOWN, day=1/lights=0) if there is no home, or utc_s is earlier than
 * CORE_SOLAR_MIN_SYNCED_UTC (clock not synchronized). */
bool core_solar_for_home(const core_loc_t *loc, int64_t utc_s, core_solar_result_t *out);

#ifdef __cplusplus
}
#endif
#endif
