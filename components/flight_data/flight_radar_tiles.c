#include "flight_radar_tiles.h"
#include <math.h>

#define WORLD 40075016.685578488

bool flight_radar_plan_tiles(const flight_map *map, unsigned min_zoom,
                             unsigned max_zoom, unsigned budget, flight_radar_plan *out)
{
    if (!out) return false;
    *out = (flight_radar_plan){0};
    if (!map || !budget || budget > FLIGHT_RADAR_TILE_CAP ||
        min_zoom > max_zoom || max_zoom > 20 ||
        !isfinite(map->center_x) || fabs(map->center_x) > WORLD / 2 ||
        !isfinite(map->center_y) || !isfinite(map->half_height) ||
        map->half_height < 1 || fabs(map->center_y) + map->half_height > WORLD / 2)
        return false;

    double meters = 2 * map->half_height / FLIGHT_MAP_HEIGHT;
    double west = WORLD / 2 + map->center_x - meters * FLIGHT_MAP_WIDTH / 2;
    double north = WORLD / 2 - map->center_y - map->half_height;
    for (int z = (int)max_zoom; z >= (int)min_zoom; --z) {
        int n = 1 << z;
        double span = WORLD / n;
        double side = span / meters;
        if (side < 256) continue;
        /* Half-open viewport. Retain unwrapped columns for placement,
         * wrapping only the provider address at the antimeridian. */
        int x0 = (int)floor(west / span);
        int x1 = (int)ceil((west + meters * FLIGHT_MAP_WIDTH) / span);
        int y0 = (int)floor(north / span);
        int y1 = (int)ceil((north + meters * FLIGHT_MAP_HEIGHT) / span);
        if (x1 - x0 > n || y0 < 0 || y1 > n || x1 <= x0 || y1 <= y0 ||
            (unsigned)((x1 - x0) * (y1 - y0)) > budget) continue;
        out->zoom = (unsigned)z;
        out->side = side;
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                out->tiles[out->count++] = (flight_radar_tile){
                    .x = (unsigned)((x % n + n) % n), .y = (unsigned)y,
                    .left = (x * span - west) / meters,
                    .top = (y * span - north) / meters
                };
            }
        }
        out->required = (UINT64_C(1) << out->count) - 1;
        return true;
    }
    return false;
}
