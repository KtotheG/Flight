#include "flight_radar.c"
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

static void pixel_checks(void)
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
            assert(flight_radar_plan_tiles(&map, 1, j ? 15 : 7, 8, &plan));
            if (!i && !j) assert(plan.side > 32767);
            check(&plan);
        }
    }
    /* FC-26: a rain raster planned around a follow anchor is the home plan
     * translated by exactly the anchor's pixels, so it aligns with the map. */
    {
        flight_map home_map, moved;
        flight_radar_plan a, b;
        assert(flight_map_init(&home_map, 32222600, -110974700, 250));
        assert(flight_radar_plan_tiles(&home_map, 0, 7, 8, &a));
        const float offsets[][2] = {{0.2f, 0}, {0.9f, 0.1f}, {-1.3f, 0.7f}, {2.75f, 0.52f}};
        for (unsigned k = 0; k < sizeof offsets / sizeof *offsets; ++k) {
            float ae, an;
            unsigned shared = 0;
            assert(flight_map_offset(&home_map, offsets[k][0], offsets[k][1], &moved, &ae, &an));
            assert(flight_radar_plan_tiles(&moved, 0, 7, 8, &b) && b.zoom == a.zoom);
            for (unsigned i = 0; i < a.count; ++i)
                for (unsigned j = 0; j < b.count; ++j)
                    if (a.tiles[i].x == b.tiles[j].x && a.tiles[i].y == b.tiles[j].y) {
                        ++shared;
                        assert(fabs(b.tiles[j].left + ae * 300 - a.tiles[i].left) < 0.05);
                        assert(fabs(b.tiles[j].top - an * 300 - a.tiles[i].top) < 0.05);
                    }
            assert(shared > 0);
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
}

static int64_t elapsed, stamp = 1800000000;
static int calls, allocations, status = 200, retry = -1;
static bool locked, online = true, oom, corrected;
static unsigned char *png;
static size_t pnglen;

int64_t esp_timer_get_time(void) { return elapsed; }
bool flight_wifi_online(void) { return online; }
bool bsp_display_lock(unsigned timeout)
{
    assert(!locked && timeout == 100);
    return locked = true;
}
void bsp_display_unlock(void)
{
    assert(locked);
    locked = false;
}

void *heap_caps_malloc(size_t size, unsigned flags)
{
    assert(size == FLIGHT_RADAR_CANVAS_BYTES && flags == 3);
    if (oom) return NULL;
    assert(++allocations <= 2);
    return malloc(size);
}

#define DOC(token) "{\"host\":\"" RAIN_HOST "\",\"radar\":{\"past\":[" \
    "{\"time\":1800000000,\"path\":\"/v2/radar/" token "\"}]}}"

int flight_https_exchange(const char *url, const char *payload, int timeout,
                          char **data, size_t *size, flight_http_result *info)
{
    assert(!locked && !payload && timeout == 7000 && online);
    ++calls;
    info->retry_after_s = retry;
    if (status != 200) return status;
    if (!strcmp(url, MANIFEST)) {
        *data = malloc(512);
        *size = snprintf(*data, 512, "{\"host\":\"" RAIN_HOST "\",\"radar\":{\"past\":["
                         "{\"time\":%" PRId64 ",\"path\":\"/v2/radar/opaque_id-%u\"}]}}", stamp, corrected ? 778U : 777U);
    } else {
        unsigned id, z, x, y;
        int consumed = 0;
        assert(sscanf(url, RAIN_HOST "/v2/radar/opaque_id-%u/256/%u/%u/%u/2/1_1.png%n",
                      &id, &z, &x, &y, &consumed) == 4);
        assert(id == (corrected ? 778U : 777U));
        assert(consumed && !url[consumed] && z <= 7 && x < (1U << z) && y < (1U << z));
        *data = malloc(pnglen);
        memcpy(*data, png, pnglen);
        *size = pnglen;
    }
    return 200;
}

static bool get(const flight_map *map, int seconds)
{
    elapsed += INT64_C(1000000) * seconds;
    int before = calls;
    bool result = flight_radar_refresh(map, stamp + 5);
    assert(calls - before <= 1 && !locked);
    return result;
}

static void complete(const flight_map *map)
{
    for (int i = 0; i < 9; ++i)
        if (get(map, 1)) return;
    assert(false);
}

int main(void)
{
    pixel_checks();
    char selected[FLIGHT_RAIN_PATH];
#define READ(doc) latest(doc, sizeof(doc) - 1, stamp, selected)
    assert(READ(DOC("1800000000")) == stamp);
    assert(!READ(DOC("1799999999")));
    assert(!READ(DOC("foo/../../invalid")));
    assert(!READ(DOC("foo%2Fevilabc")));
    assert(!READ(DOC("foo?x=evilabc")));
    assert(!READ(DOC("evil\\u0000name1111")));
    assert(!READ(DOC("opaque_id-777") "null"));
    assert(!latest(DOC("1800000000"), sizeof DOC("1800000000") - 1, stamp + 1800, selected));
    assert(!latest(DOC("1800000000"), sizeof DOC("1800000000") - 1, stamp - 1, selected));

    /* A conflicting pair cannot become valid just by moving the newest
       frame ahead of it. Identical repeats are harmless. */
#define SERIES(items) "{\"host\":\"" RAIN_HOST "\",\"radar\":{\"past\":[" items "]}}"
#define OLD_A "{\"time\":1799999999,\"path\":\"/v2/radar/opaque_id-777\"}"
#define OLD_B "{\"time\":1799999999,\"path\":\"/v2/radar/opaque_id-778\"}"
#define NEWEST "{\"time\":1800000000,\"path\":\"/v2/radar/1800000000\"}"
    assert(!READ(SERIES(OLD_A "," OLD_B "," NEWEST)));
    assert(!READ(SERIES(NEWEST "," OLD_A "," OLD_B)));
    assert(!READ(SERIES(OLD_B "," NEWEST "," OLD_A)));
    assert(!READ(SERIES(OLD_B "," OLD_A "," NEWEST)));
    assert(!READ(SERIES(NEWEST "," OLD_B "," OLD_A)));
    assert(!READ(SERIES(OLD_A "," NEWEST "," OLD_B)));
    assert(READ(SERIES(OLD_A "," NEWEST "," OLD_A)) == stamp);
    assert(!strcmp(selected, "/v2/radar/1800000000"));
#undef NEWEST
#undef OLD_B
#undef OLD_A
#undef SERIES

    lv_init();
    memset(rgba, 0, sizeof rgba);
    for (size_t i = 0; i < sizeof rgba; i += 4) memcpy(rgba + i, "\030\023\145\201", 4);
    assert(!lodepng_encode32(&png, &pnglen, rgba, 256, 256));
    flight_map map, other;
    assert(flight_map_init(&map, 0, 0, 25));
    assert(flight_map_init(&other, 0, 0, 250));
    int64_t observed = 0;
    online = false;
    assert(!get(&map, 0) && !calls);
    online = true;
    oom = true;
    assert(!get(&map, 0) && flight_radar_failed());
    oom = false;
    assert(!get(&map, 300) && calls == 2);
    assert(!get(&map, 0) && calls == 2);
    assert(!get(&map, 1) && calls == 3);
    flight_map in_progress;
    assert(flight_radar_building(&in_progress) && in_progress.radius_tenths_nm == map.radius_tenths_nm);
    assert(!flight_radar_publish(&map, &observed));
    complete(&map);
    assert(!flight_radar_building(NULL)); /* ready: no longer part-way */
    assert(!flight_radar_publish(&other, &observed));
    const uint8_t *first = flight_radar_publish(&map, &observed);
    assert(first && observed == stamp && !flight_radar_failed());
    for (size_t i = 0; i < sizeof forward; i += 4) assert(!memcmp(first + i, "\145\023\030\201", 4));
    int before = calls;
    assert(!get(&map, 299) && calls == before);
    assert(get(&map, 1) && calls == before + 1);
    assert(flight_radar_publish(&map, &observed) == first);
    stamp += 600;
    assert(!get(&map, 300));
    status = 429;
    retry = 7200;
    assert(!get(&map, 1) && flight_radar_failed());
    before = calls;
    assert(!get(&other, 7199) && calls == before);
    assert(!flight_radar_failed()); /* A throttled request belongs to the first viewport. */
    assert(!get(&map, 0) && flight_radar_failed() && calls == before);
    status = 200;
    retry = -1;
    assert(!get(&other, 1));
    unsigned char depth = png[24];
    png[24] = 16;
    assert(!get(&other, 1) && flight_radar_failed());
    png[24] = depth;
    assert(!flight_radar_publish(&other, &observed) && observed == stamp - 600);
    assert(!get(&map, 300));
    assert(!get(&map, 1));
    complete(&other);
    for (size_t i = 0; i < sizeof forward; i += 4) assert(!memcmp(first + i, "\145\023\030\201", 4));
    const uint8_t *second = flight_radar_publish(&other, &observed);
    assert(second && second != first && observed == stamp);
    stamp += 600;
    elapsed += INT64_C(300000000);
    complete(&other);
    assert(flight_radar_publish(&other, &observed) == first && observed == stamp && allocations == 2);
    stamp -= 600;
    elapsed += INT64_C(300000000);
    assert(!flight_radar_refresh(&other, stamp + 601) && flight_radar_failed());
    assert(!flight_radar_publish(&other, &observed) && observed == stamp + 600);
    stamp += 1200;
    assert(!get(&other, 300));
    assert(!get(&other, 1));
    status = 403;
    assert(!get(&other, 1) && flight_radar_failed());
    before = calls;
    assert(!get(&map, 3599) && calls == before);
    assert(!flight_radar_publish(&other, &observed));
    assert(flight_radar_release_idle());
    assert(!front.pixels && !back.pixels && !ready && !reuse);
    assert(!get(&other, 0) && calls == before); /* keep 403 cooldown */
    allocations = 0;
    status = 200;
    complete(&map);
    assert(flight_radar_publish(&map, &observed) && allocations == 1);
    complete(&other);
    assert(ready && back.pixels && allocations == 2);
    assert(!flight_radar_release_idle());
    assert(front.pixels && !back.pixels && !ready && !back.stamp);
    assert(!flight_radar_publish(&other, &observed));
    before = calls;
    assert(!get(&map, 0) && calls == before);
    elapsed += INT64_C(300000000);
    assert(flight_radar_release_idle() && !front.pixels);
    assert(flight_radar_release_idle());
    /* A revised path at the same observation time identifies a different
     * tile set. Never acknowledge it using the old visible canvas. */
    allocations = 0;
    complete(&map);
    first = flight_radar_publish(&map, &observed);
    assert(first && observed == stamp);
    corrected = true;
    assert(!get(&map, 300));
    assert(!flight_radar_publish(&map, &observed));
    complete(&map);
    second = flight_radar_publish(&map, &observed);
    assert(second && second != first && observed == stamp);
    before = calls;
    assert(get(&map, 300) && calls == before + 1);
    assert(flight_radar_publish(&map, &observed) == second);
    elapsed += INT64_C(300000000);
    assert(flight_radar_release_idle());
    lv_free(png);
    lv_deinit();
    puts("Radar passed: manifest, mocked HTTPS, LVGL decode, cache, OOM, 429, invalid depth, viewport switch");
}
