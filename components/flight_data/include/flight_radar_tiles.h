#ifndef FLIGHT_RADAR_TILES_H
#define FLIGHT_RADAR_TILES_H

#include "flight_map.h"

#define FLIGHT_RADAR_TILE_CAP 16

typedef struct {
    unsigned x, y;          /* XYZ address, north-origin, 256 px EPSG:3857 */
    double left, top;       /* Unclipped tile origin in display pixels */
} flight_radar_tile;

typedef struct {
    unsigned zoom, count;
    double side;            /* Tile side in display pixels */
    uint64_t required;      /* Bit i corresponds to tiles[i] */
    flight_radar_tile tiles[FLIGHT_RADAR_TILE_CAP];
} flight_radar_plan;

/* Highest permitted zoom without oversampling or exceeding the request
 * budget. Failure clears the plan. Caller must separately check source
 * coverage, attribution, zoom terms, rate limits and observation time. */
bool flight_radar_plan_tiles(const flight_map *map, unsigned min_zoom,
                             unsigned max_zoom, unsigned budget, flight_radar_plan *out);
#endif
