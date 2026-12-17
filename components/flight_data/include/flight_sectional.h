#ifndef FLIGHT_SECTIONAL_H
#define FLIGHT_SECTIONAL_H

#include "flight_map.h"
#include <stdbool.h>
#include <stddef.h>

/* FC-25 FAA VFR Sectional (2026-12-17).
 * Source: FAA ArcGIS tiled service VFR_Sectional, EPSG:3857, 256 px tiles,
 * zoom 8-12 only (7 and 13 return HTTP 404), no API key. Tiles are usually
 * baseline JPEG; tiles that touch transparent chart edges are RGBA PNG. */

#define FLIGHT_SECTIONAL_MIN_ZOOM 8
#define FLIGHT_SECTIONAL_MAX_ZOOM 12
#define FLIGHT_SECTIONAL_TILE_CAP 32
#define FLIGHT_SECTIONAL_CANVAS_BYTES (4U * FLIGHT_MAP_WIDTH * FLIGHT_MAP_HEIGHT)
#define FLIGHT_SECTIONAL_URL_SIZE 160

typedef struct {
    unsigned x, y;   /* XYZ address, north-origin */
    double left, top; /* Unclipped tile origin in home-screen pixels */
} flight_sectional_tile;

typedef struct {
    unsigned zoom, count;
    double side; /* Tile side in home-screen pixels */
    flight_sectional_tile tiles[FLIGHT_SECTIONAL_TILE_CAP];
} flight_sectional_layout;

/* Clamp any requested zoom into the served range [8, 12]. */
unsigned flight_sectional_clamp_zoom(int zoom);

/* Plan the home-centred 1024x600 viewport: the highest served zoom whose tiles
 * are not upscaled (tile side >= 256 px) and fit the budget; zoom 8 if none. */
bool flight_sectional_plan(const flight_map *map, flight_sectional_layout *out);

/* ArcGIS tile URL (note the /tile/{z}/{y}/{x} order). Zoom is clamped to 8-12. */
bool flight_sectional_url(unsigned zoom, unsigned x, unsigned y, char *out, size_t size);

/* Paint one decoded 256x256 RGBA tile into a 1024x600 BGRA canvas with the same
 * nearest-neighbour, half-open seam rules as the radar raster. */
bool flight_sectional_paint(uint8_t *canvas, const flight_sectional_layout *plan,
                            unsigned i, const uint8_t *rgba);

#endif
