#ifndef FLIGHT_MAP_H
#define FLIGHT_MAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FLIGHT_MAP_WIDTH 1024
#define FLIGHT_MAP_HEIGHT 600

typedef struct {
    int32_t latitude_e6;
    int32_t longitude_e6;
    /* Radius in tenths of a nautical mile (25 means 2.5 NM). */
    unsigned radius_tenths_nm;
    double center_x;
    double center_y;
    double half_height;
} flight_map;

typedef enum { FLIGHT_AERIAL, FLIGHT_NIGHT_LIGHTS } flight_map_layer;

bool flight_map_init(flight_map *map, int32_t latitude_e6, int32_t longitude_e6,
                     unsigned radius_tenths_nm);
bool flight_map_project(const flight_map *map, double lat, double lon,
                        float *east, float *north);
/* Whole-NM spherical bound for all points in an initialized viewport. */
unsigned flight_map_traffic_radius_nm(const flight_map *map);
bool flight_map_url(const flight_map *map, flight_map_layer layer, char *out, size_t size);
bool flight_map_key(const flight_map *map, flight_map_layer layer, char *out, size_t size);

/* ---- Follow view (shared geo-to-screen projection) ----------------------------
 * All map coordinates handed to the UI (track east/north, trail points, weather
 * overlay positions) are HOME-relative: offsets from home in units of the selected
 * radius (1.0 = the outer ring radius = FLIGHT_MAP_HEIGHT / 2 = 300 px).
 * While following, the view centre moves away from home. view_east/view_north is
 * that centre, in the same home-relative units; (0, 0) is the normal home view.
 * Every layer must convert through these helpers so the whole map pans together. */

/* Home-relative (east, north) -> screen pixels on the 1024x600 map. */
void flight_view_project(float east, float north, float view_east, float view_north,
                         float *x, float *y);
/* Screen pixels -> home-relative (east, north). Inverse of flight_view_project. */
void flight_view_unproject(float x, float y, float view_east, float view_north,
                           float *east, float *north);
/* Pixel translation of a full-screen, home-centred layer image (photo, night
 * composite, city lights, radar/weather raster) for this view. Integer pixels. */
void flight_view_layer_shift(float view_east, float view_north, int *dx, int *dy);
/* Clamp a follow target so the view never leaves the traffic area fetched around
 * home (fetch_nm) and the imagery stays on screen (limit_radii, in radius units). */
void flight_view_clamp(float *east, float *north, float limit_radii,
                       unsigned radius_tenths_nm, unsigned fetch_nm);
#endif
