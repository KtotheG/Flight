#include "flight_radar_pixels.h"
#include <math.h>

/* The tile owns pixel centers in [start,end). Clip before converting to
 * integers, including for low zoom tiles far larger than the display. */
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

bool flight_radar_paint(uint8_t *canvas, const flight_radar_plan *plan,
                        unsigned i, const uint8_t *rgba)
{
    if (!canvas || !plan || !rgba || plan->count > FLIGHT_RADAR_TILE_CAP ||
        i >= plan->count || !isfinite(plan->side) || plan->side < 256)
        return false;
    const flight_radar_tile *tile = &plan->tiles[i];
    double left = tile->left, top = tile->top;
    double right = left + plan->side, bottom = top + plan->side;
    if (!isfinite(left) || !isfinite(top) || !isfinite(right) || !isfinite(bottom) ||
        right <= 0 || bottom <= 0 || left >= FLIGHT_MAP_WIDTH || top >= FLIGHT_MAP_HEIGHT)
        return false;

    /* Use the same floating-point edge on both sides of a shared seam.
     * Independent sums can straddle a pixel center by a single ULP. */
    for (unsigned j = 0; j < plan->count; ++j) {
        const flight_radar_tile *other = &plan->tiles[j];
        if (other->top == top && fabs(other->left - right) < 0.0001) right = other->left;
        if (other->left == left && fabs(other->top - bottom) < 0.0001) bottom = other->top;
    }
    int x0 = clipped_edge(left, FLIGHT_MAP_WIDTH);
    int x1 = clipped_edge(right, FLIGHT_MAP_WIDTH);
    int y0 = clipped_edge(top, FLIGHT_MAP_HEIGHT);
    int y1 = clipped_edge(bottom, FLIGHT_MAP_HEIGHT);
    /* A visible geometric sliver may contain no destination pixel centers. */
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
