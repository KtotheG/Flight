#ifndef FLIGHT_WXLAYER_H
#define FLIGHT_WXLAYER_H

#include "flight_map.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* FC-23 extra weather layers: portable model, request builders and parsers.
 * Every sample is stored HOME-relative (east/north in units of the selected
 * radius), exactly like aircraft tracks, so the UI draws it through
 * flight_view_project() and it pans with the map in follow mode.
 * Sources (free, no key): Open-Meteo forecast API (wind, cloud cover,
 * precipitation, temperature) and aviationweather.gov METAR (flight category). */

#define FLIGHT_WX_GRID_COLS 13
#define FLIGHT_WX_GRID_ROWS 8
#define FLIGHT_WX_GRID_POINTS (FLIGHT_WX_GRID_COLS * FLIGHT_WX_GRID_ROWS)
#define FLIGHT_WX_AIRPORTS 32

typedef struct {
    float east, north;
    float temp_f;
    float wind_kt;
    float wind_from_deg; /* meteorological: direction the wind blows FROM, clockwise from north */
    float cloud_pct;
    float precip_mm;
    bool temp_valid, wind_valid, cloud_valid, precip_valid;
} flight_wx_cell;

typedef enum {
    FLIGHT_WX_CAT_UNKNOWN = 0, FLIGHT_WX_CAT_VFR, FLIGHT_WX_CAT_MVFR,
    FLIGHT_WX_CAT_IFR, FLIGHT_WX_CAT_LIFR
} flight_wx_category;

typedef struct {
    char id[5];
    float east, north;
    flight_wx_category category;
    int64_t observed; /* Unix seconds of the observation, 0 if unknown */
} flight_wx_airport;

typedef struct {
    flight_wx_cell cells[FLIGHT_WX_GRID_POINTS];
    size_t cell_count;
    int64_t fetched; /* Unix seconds when the grid was accepted */
} flight_wx_grid;

typedef struct {
    flight_wx_airport airports[FLIGHT_WX_AIRPORTS];
    size_t count;
    int64_t fetched;
} flight_wx_stations;

/* Sample grid: FLIGHT_WX_GRID_COLS x FLIGHT_WX_GRID_ROWS points spanning the
 * home viewport plus one screen of margin on every side, so the layer still
 * covers the screen while the follow camera is panned. Writes count points. */
bool flight_wx_grid_points(const flight_map *map, double *lat, double *lon, size_t capacity,
                           size_t *count);
/* https://api.open-meteo.com/v1/forecast?... for those points. */
bool flight_wx_grid_url(const flight_map *map, char *out, size_t size);
/* Parse the Open-Meteo multi-location response (a JSON array, one object per
 * requested point, in request order). All-or-nothing. */
bool flight_wx_parse_grid(const flight_map *map, const char *body, size_t length, int64_t now,
                          flight_wx_grid *out);

/* aviationweather.gov METAR bbox around home (viewport plus margin). */
bool flight_wx_metar_url(const flight_map *map, char *out, size_t size);
/* Parse the METAR JSON array; stations without coordinates are skipped,
 * unknown/absent fltCat becomes FLIGHT_WX_CAT_UNKNOWN. Bounded to FLIGHT_WX_AIRPORTS. */
bool flight_wx_parse_metar(const flight_map *map, const char *body, size_t length, int64_t now,
                           flight_wx_stations *out);

/* Inverse of flight_map_project: home-relative offsets -> degrees. */
bool flight_map_unproject(const flight_map *map, double east, double north, double *lat, double *lon);
#endif
