#include "flight_radar_pixels.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static uint8_t forward[FLIGHT_RADAR_CANVAS_BYTES];
static uint8_t reverse[FLIGHT_RADAR_CANVAS_BYTES];
static uint8_t rgba[FLIGHT_RADAR_RGBA_BYTES];

static void paint(uint8_t *canvas, const flight_radar_plan *plan, unsigned i)
{
    for (unsigned y = 0; y < 256; ++y) {
        for (unsigned x = 0; x < 256; ++x) {
            uint8_t *p = rgba + 4 * (y * 256 + x);
            p[0] = (uint8_t)x;
            p[1] = (uint8_t)y;
            p[2] = (uint8_t)(i + 1);
            p[3] = (uint8_t)(x ^ y);
        }
    }
    assert(flight_radar_paint(canvas, plan, i, rgba));
}

static void check(const flight_radar_plan *plan)
{
    /* Distinct sentinel bytes expose gaps. Tile IDs expose double-paints. */
    memset(forward, 0, sizeof forward);
    memset(reverse, 255, sizeof reverse);
    for (unsigned i = 0; i < plan->count; ++i) {
        paint(forward, plan, i);
        paint(reverse, plan, plan->count - 1 - i);
    }
    assert(memcmp(forward, reverse, sizeof forward) == 0);
    for (int y = 0; y < FLIGHT_MAP_HEIGHT; ++y) {
        for (int x = 0; x < FLIGHT_MAP_WIDTH; ++x) {
            const uint8_t *p = forward + 4 * (y * FLIGHT_MAP_WIDTH + x);
            assert(p[0] && p[0] <= plan->count);
            const flight_radar_tile *t = &plan->tiles[p[0] - 1];
            double sx = (x + 0.5 - t->left) * 256.0 / plan->side;
            double sy = (y + 0.5 - t->top) * 256.0 / plan->side;
            assert(fabs(sx - (p[2] + 0.5)) <= 0.50000001);
            assert(fabs(sy - (p[1] + 0.5)) <= 0.50000001);
            assert(p[3] == (p[1] ^ p[2]));
        }
    }
}

int main(void)
{
    flight_radar_plan plan = {0};
    assert(!flight_radar_paint(NULL, &plan, 0, rgba));
    assert(!flight_radar_paint(forward, NULL, 0, rgba));
    assert(!flight_radar_paint(forward, &plan, 0, NULL));
    assert(!flight_radar_paint(forward, &plan, 0, rgba));

    /* Exactly one source pixel per destination pixel, clipped final row. */
    plan.side = 256;
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 4; ++col)
            plan.tiles[plan.count++] = (flight_radar_tile){.left = col * 256, .top = row * 256};
    check(&plan);
    assert(forward[0] == 1 && forward[1] == 0 && forward[2] == 0 && forward[3] == 0);
    assert(forward[4 * 255 + 3] == 255);
    assert(forward[4 * 256] == 2 && forward[4 * 256 + 2] == 0);

    /* The second column starts one ULP beyond the center of pixel 250. */
    plan.side = 300.5;
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 4; ++col) {
            flight_radar_tile *tile = &plan.tiles[row * 4 + col];
            tile->left = col == 1 ? nextafter(250.5, INFINITY) : col * plan.side - 50;
            tile->top = row * plan.side - 10;
        }
    }
    check(&plan);
    assert(forward[4 * 250] == 1 && forward[4 * 251] == 2);
    assert(forward[4 * 290 * FLIGHT_MAP_WIDTH] == 5);

    const int sites[][2] = {{33448400, -112074000}, {40641300, -73778100},
                            {65000000, 179999999}, {-70000000, -180000000}};
    const unsigned radii[] = {10, 25, 50, 100, 250, 300, 400, 500, 1000};
    for (unsigned i = 0; i < sizeof sites / sizeof *sites; ++i) {
        for (unsigned j = 0; j < sizeof radii / sizeof *radii; ++j) {
            flight_map map;
            assert(flight_map_init(&map, sites[i][0], sites[i][1], radii[j]));
            assert(flight_radar_plan_tiles(&map, 1, j ? 15 : 7, 16, &plan));
            if (!i && !j) assert(plan.side > 32767);
            check(&plan);
        }
    }
    assert(!flight_radar_paint(forward, &plan, plan.count, rgba));
    plan.tiles[0].left = NAN;
    assert(!flight_radar_paint(forward, &plan, 0, rgba));
    plan.tiles[0].left = 0;
    plan.side = INFINITY;
    assert(!flight_radar_paint(forward, &plan, 0, rgba));
    plan.side = 256;
    plan.count = FLIGHT_RADAR_TILE_CAP + 1;
    assert(!flight_radar_paint(forward, &plan, 0, rgba));
    puts("Radar pixels passed: 38 canvases, nearest BGRA, alpha, clipped edges and seam ownership");
    return 0;
}
