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

/* ---- Follow-mode layer anchors (2026-12-17) --------------------------------
 * Fetched rasters (rain radar, FAA sectional) and sampled overlays (Open-Meteo,
 * METAR) only cover the viewport they were fetched for. While following, each
 * layer is re-fetched around an ANCHOR: a home-relative offset (radius units)
 * that tracks the view centre. A layer fetched for an anchor uses the same
 * Mercator scale as home (same half_height), so it is a pure translation of
 * the home projection and lines up exactly with markers and the basemap.
 * The previous composite stays on screen at its own anchor until the new one
 * is ready, so recentering never flashes or blanks. */
/* Viewport translated from home by (east, north) radius units, same scale as
 * home. The exact anchor actually represented (after the micro-degree rounding
 * of the centre) is written to the anchor outputs. (0, 0) copies home. */
bool flight_map_offset(const flight_map *home, float east, float north, flight_map *out,
                       float *anchor_east, float *anchor_north);
/* Home-relative anchor of a viewport made by flight_map_offset(). False when the
 * two maps do not share the home scale (different home or range). */
bool flight_map_anchor_of(const flight_map *home, const flight_map *layer,
                          float *anchor_east, float *anchor_north);
/* Advance a layer anchor for the current view centre. Not following: snap to
 * home (0, 0). Following: keep the anchor until the view drifts more than
 * threshold radius units from it on either axis, then move it to the view
 * centre quantized to whole screen pixels (stable fetch keys). With exact set
 * (the caller's rate limit, e.g. 20 s since the last change) any whole-pixel
 * difference recentres too, so a settled view ends with no uncovered strip.
 * Returns true when the anchor changed. Non-finite input resets to home. */
/* Recentre thresholds (radius units): fetched rasters cover exactly one screen,
 * so recentre after 60 px; the Open-Meteo/METAR samples carry a one-screen margin
 * (flight_wx_grid_points), so they recentre only after a full radius (300 px). */
#define FLIGHT_LAYER_RECENTER_RADII 0.2f
#define FLIGHT_WX_RECENTER_RADII 1.0f
bool flight_layer_anchor_update(bool following, float view_east, float view_north,
                                float threshold, bool exact, float *anchor_east,
                                float *anchor_north);
/* Seconds between "exact" recentres (see above). */
#define FLIGHT_LAYER_EXACT_S 20
/* Integer pixel translation of a composite fetched at (anchor_east, anchor_north)
 * for the view centre: flight_view_layer_shift(view) minus that of the anchor, so
 * the layer keeps a fixed whole-pixel offset from the home-centred basemap. */
void flight_view_anchored_shift(float view_east, float view_north, float anchor_east,
                                float anchor_north, int *dx, int *dy);
/* Screen pixels of the 1024x600 view NOT covered by a 1024x600 composite fetched at
 * that anchor (0 when the composite fills the screen). */
unsigned flight_view_anchor_gap(float view_east, float view_north, float anchor_east,
                                float anchor_north);
#endif
