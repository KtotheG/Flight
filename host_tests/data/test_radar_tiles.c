#include "flight_radar_tiles.h"
#include "flight_radar.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static void check(const flight_map *map, unsigned budget)
{
    flight_radar_plan plan;
    assert(flight_radar_plan_tiles(map, 1, 18, budget, &plan));
    assert(plan.zoom >= 1 && plan.zoom <= 18 && plan.count && plan.count <= budget);
    assert(plan.side >= 256);
    flight_radar radar = {0};
    assert(!flight_radar_commit(&radar, 12000, 12000, plan.required, plan.required >> 1));
    assert(flight_radar_commit(&radar, 12000, 12000, plan.required, plan.required));
    const double n = (double)(1U << plan.zoom);
    const double pi = acos(-1.0);
    for (unsigned i = 0; i < plan.count; ++i) {
        flight_radar_tile t = plan.tiles[i];
        assert(t.x < n && t.y < n);
        assert(t.left < FLIGHT_MAP_WIDTH && t.left + plan.side > 0);
        assert(t.top < FLIGHT_MAP_HEIGHT && t.top + plan.side > 0);
        for (unsigned j = 0; j < i; ++j)
            assert(t.x != plan.tiles[j].x || t.y != plan.tiles[j].y);

        /* Independently invert the XYZ tile at the visible region center,
         * then project with the production aircraft positioning code. */
        double x = (fmax(t.left, 0) + fmin(t.left + plan.side, FLIGHT_MAP_WIDTH)) / 2;
        double y = (fmax(t.top, 0) + fmin(t.top + plan.side, FLIGHT_MAP_HEIGHT)) / 2;
        double lon = 360 * (t.x + (x - t.left) / plan.side) / n - 180;
        double lat = atan(sinh(pi * (1 - 2 * (t.y + (y - t.top) / plan.side) / n))) * 180 / pi;
        float east, north;
        assert(flight_map_project(map, lat, lon, &east, &north));
        assert(fabs(FLIGHT_MAP_WIDTH / 2 + east * FLIGHT_MAP_HEIGHT / 2 - x) < 0.001);
        assert(fabs(FLIGHT_MAP_HEIGHT / 2 - north * FLIGHT_MAP_HEIGHT / 2 - y) < 0.001);
    }
    for (int py = 0; py < FLIGHT_MAP_HEIGHT; py += 13) {
        for (int px = 0; px < FLIGHT_MAP_WIDTH; px += 17) {
            int covering = 0;
            for (unsigned i = 0; i < plan.count; ++i) {
                flight_radar_tile t = plan.tiles[i];
                if (px + .5 >= t.left && px + .5 < t.left + plan.side &&
                    py + .5 >= t.top && py + .5 < t.top + plan.side) ++covering;
            }
            assert(covering == 1);
        }
    }
}

int main(void)
{
    const int sites[][2] = {{0, 0}, {33448400, -112074000}, {40641300, -73778100},
                            {-33868800, 151209300}, {70000000, 179999999}, {-70000000, -180000000}};
    const unsigned ranges[] = {10, 25, 50, 100, 250, 300, 400, 500, 1000};
    flight_map map;
    flight_radar_plan plan;
    for (unsigned i = 0; i < sizeof sites / sizeof *sites; ++i)
        for (unsigned j = 0; j < sizeof ranges / sizeof *ranges; ++j) {
            assert(flight_map_init(&map, sites[i][0], sites[i][1], ranges[j]));
            check(&map, 16);
            check(&map, 4);
        }
    assert(flight_map_init(&map, 0, 0, 25));
    assert(flight_radar_plan_tiles(&map, 1, 7, 4, &plan));
    assert(plan.zoom == 7 && plan.count == 4);
    assert(!flight_radar_plan_tiles(&map, 1, 7, 3, &plan));
    assert(!plan.count && !plan.required);
    assert(!flight_radar_plan_tiles(&map, 7, 6, 4, &plan));
    assert(!flight_radar_plan_tiles(&map, 0, 21, 4, &plan));
    assert(!flight_radar_plan_tiles(&map, 0, 7, 17, &plan));
    assert(!flight_radar_plan_tiles(&map, 0, 7, 0, &plan));
    assert(!flight_radar_plan_tiles(NULL, 0, 7, 4, &plan));
    assert(!flight_radar_plan_tiles(&map, 0, 7, 4, NULL));
    assert(flight_map_init(&map, 85051128, 0, 10));
    assert(!flight_radar_plan_tiles(&map, 0, 7, 4, &plan));
    map.half_height = NAN;
    assert(!flight_radar_plan_tiles(&map, 0, 7, 4, &plan));
    puts("Radar XYZ planning passed: 108 viewports, projected coordinates, bounds and complete masks");
    return 0;
}
