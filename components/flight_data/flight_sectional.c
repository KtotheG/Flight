#include "flight_sectional.h"

#include <math.h>
#include <stdio.h>

#define WORLD 40075016.685578488

unsigned flight_sectional_clamp_zoom(int zoom)
{
    if (zoom < FLIGHT_SECTIONAL_MIN_ZOOM) return FLIGHT_SECTIONAL_MIN_ZOOM;
    if (zoom > FLIGHT_SECTIONAL_MAX_ZOOM) return FLIGHT_SECTIONAL_MAX_ZOOM;
    return (unsigned)zoom;
}

static bool try_zoom(int z, double meters, double west, double north,
                     flight_sectional_layout *out)
{
    int n = 1 << z;
    double span = WORLD / n;
    double side = span / meters;
    /* Half-open viewport. Keep unwrapped columns for placement and wrap only
     * the provider address at the antimeridian. */
    int x0 = (int)floor(west / span);
    int x1 = (int)ceil((west + meters * FLIGHT_MAP_WIDTH) / span);
    int y0 = (int)floor(north / span);
    int y1 = (int)ceil((north + meters * FLIGHT_MAP_HEIGHT) / span);
    if (x1 - x0 > n || y0 < 0 || y1 > n || x1 <= x0 || y1 <= y0 ||
        (unsigned)((x1 - x0) * (y1 - y0)) > FLIGHT_SECTIONAL_TILE_CAP)
        return false;
    *out = (flight_sectional_layout){.zoom = (unsigned)z, .side = side};
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            out->tiles[out->count++] = (flight_sectional_tile){
                .x = (unsigned)((x % n + n) % n), .y = (unsigned)y,
                .left = (x * span - west) / meters,
                .top = (y * span - north) / meters
            };
        }
    }
    return true;
}

bool flight_sectional_plan(const flight_map *map, flight_sectional_layout *out)
{
    if (!out) return false;
    *out = (flight_sectional_layout){0};
    if (!map || !isfinite(map->center_x) || fabs(map->center_x) > WORLD / 2 ||
        !isfinite(map->center_y) || !isfinite(map->half_height) ||
        map->half_height < 1 || fabs(map->center_y) + map->half_height > WORLD / 2)
        return false;
    double meters = 2 * map->half_height / FLIGHT_MAP_HEIGHT;
    double west = WORLD / 2 + map->center_x - meters * FLIGHT_MAP_WIDTH / 2;
    double north = WORLD / 2 - map->center_y - map->half_height;
    for (int z = FLIGHT_SECTIONAL_MAX_ZOOM; z >= FLIGHT_SECTIONAL_MIN_ZOOM; --z) {
        double side = (WORLD / (1 << z)) / meters;
        if (side < 256 && z != FLIGHT_SECTIONAL_MIN_ZOOM) continue;
        if (try_zoom(z, meters, west, north, out)) return true;
    }
    *out = (flight_sectional_layout){0};
    return false;
}

bool flight_sectional_url(unsigned zoom, unsigned x, unsigned y, char *out, size_t size)
{
    if (!out || !size) return false;
    zoom = flight_sectional_clamp_zoom(zoom > 31 ? 31 : (int)zoom);
    unsigned n = 1u << zoom;
    if (y >= n) return false;
    x %= n;
    int len = snprintf(out, size,
                       "https://tiles.arcgis.com/tiles/ssFJjBXIUyZDrSYZ/arcgis/rest/services/"
                       "VFR_Sectional/MapServer/tile/%u/%u/%u", zoom, y, x);
    return len > 0 && (size_t)len < size;
}

/* The tile owns pixel centres in [start,end). Clip before converting to integers. */
static int clipped_edge(double edge, int limit)
{
    if (edge <= 0.5) return 0;
    if (edge >= limit + 0.5) return limit;
    return (int)ceil(edge - 0.5);
}

static unsigned nearest(int pixel, double origin, double scale)
{
    double coordinate = (pixel + 0.5 - origin) * scale;
    if (coordinate <= 0) return 0;
    if (coordinate >= 256) return 255;
    return (unsigned)coordinate;
}

bool flight_sectional_paint(uint8_t *canvas, const flight_sectional_layout *plan,
                            unsigned i, const uint8_t *rgba)
{
    if (!canvas || !plan || !rgba || !plan->count || plan->count > FLIGHT_SECTIONAL_TILE_CAP ||
        i >= plan->count || !isfinite(plan->side) || plan->side <= 0)
        return false;
    const flight_sectional_tile *tile = &plan->tiles[i];
    double left = tile->left, top = tile->top;
    double right = left + plan->side, bottom = top + plan->side;
    if (!isfinite(left) || !isfinite(top) || !isfinite(right) || !isfinite(bottom) ||
        right <= 0 || bottom <= 0 || left >= FLIGHT_MAP_WIDTH || top >= FLIGHT_MAP_HEIGHT)
        return false;
    /* Share one floating-point edge between neighbouring tiles. */
    for (unsigned j = 0; j < plan->count; ++j) {
        const flight_sectional_tile *other = &plan->tiles[j];
        if (other->top == top && fabs(other->left - right) < 0.0001) right = other->left;
        if (other->left == left && fabs(other->top - bottom) < 0.0001) bottom = other->top;
    }
    int x0 = clipped_edge(left, FLIGHT_MAP_WIDTH);
    int x1 = clipped_edge(right, FLIGHT_MAP_WIDTH);
    int y0 = clipped_edge(top, FLIGHT_MAP_HEIGHT);
    int y1 = clipped_edge(bottom, FLIGHT_MAP_HEIGHT);
    if (x0 >= x1 || y0 >= y1) return true;

    double scale = 256.0 / plan->side;
    uint8_t columns[FLIGHT_MAP_WIDTH];
    for (int x = x0; x < x1; ++x)
        columns[x] = (uint8_t)nearest(x, left, scale);
    for (int y = y0; y < y1; ++y) {
        const uint8_t *row = rgba + 1024U * nearest(y, top, scale);
        uint8_t *dest = canvas + 4 * (y * FLIGHT_MAP_WIDTH + x0);
        for (int x = x0; x < x1; ++x, dest += 4) {
            const uint8_t *source = row + 4 * columns[x];
            dest[0] = source[2];
            dest[1] = source[1];
            dest[2] = source[0];
            dest[3] = source[3];
        }
    }
    return true;
}
