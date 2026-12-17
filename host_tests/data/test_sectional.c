/* FC-25 FAA VFR Sectional host tests (ASan/UBSan).
 * Fixtures in fixtures/sectional are live FAA ArcGIS VFR_Sectional tiles for the
 * Tucson home view at 25 NM (zoom 9, all JPEG) plus one RGBA PNG edge tile,
 * fetched 2026-12-17. */
#include "sectional_layer.c"
#include <assert.h>
#include <math.h>
#include <stdio.h>

#ifndef FIXTURE_DIR
#define FIXTURE_DIR "host_tests/data/fixtures/sectional"
#endif

/* ---- fakes ------------------------------------------------------------------ */
static TickType_t ticks;
static bool locked, oom;
static int calls, forced_status;
static bool serve_truncated, serve_garbage, serve_any;
static unsigned ui_layers;
static const void *ui_sectional = (const void *)1;

TickType_t xTaskGetTickCount(void) { return ticks; }
void vTaskDelay(TickType_t t) { (void)t; }
bool bsp_display_lock(unsigned timeout) { (void)timeout; assert(!locked); locked = true; return true; }
void bsp_display_unlock(void) { assert(locked); locked = false; }
void *heap_caps_malloc(size_t size, unsigned flags)
{
    assert(flags == 3 && size == CANVAS);
    return oom ? NULL : malloc(size);
}
unsigned flight_ui_wx_layers(const flight_ui *ui) { (void)ui; return ui_layers; }
static float ui_anchor_east, ui_anchor_north, view_east, view_north;
void flight_ui_set_sectional(flight_ui *ui, const void *image, float east, float north)
{
    (void)ui;
    ui_sectional = image;
    ui_anchor_east = east;
    ui_anchor_north = north;
}
void flight_ui_get_view(const flight_ui *ui, float *east, float *north)
{
    (void)ui;
    *east = view_east;
    *north = view_north;
}
/* The tests move a settled camera: target == view. */
void flight_ui_get_view_target(const flight_ui *ui, float *east, float *north)
{
    flight_ui_get_view(ui, east, north);
}

static unsigned char storage[2][sizeof(sectional_result)];
static unsigned item_size[2];
static bool occupied[2];
QueueHandle_t xQueueCreate(unsigned len, unsigned size)
{
    (void)len;
    static int which;
    assert(size == sizeof(sectional_job) || size == sizeof(sectional_result));
    item_size[which] = size;
    return &storage[which++];
}
static int slot(QueueHandle_t q) { return q == (QueueHandle_t)&storage[0] ? 0 : 1; }
int xQueueSend(QueueHandle_t q, const void *item, unsigned wait)
{
    (void)wait;
    int s = slot(q);
    assert(!occupied[s]);
    memcpy(storage[s], item, item_size[s]);
    occupied[s] = true;
    return pdTRUE;
}
int xQueueReceive(QueueHandle_t q, void *item, unsigned wait)
{
    int s = slot(q);
    if (!occupied[s]) {
        assert(wait != portMAX_DELAY); /* worker would block: stop it in tests */
        return 0;
    }
    memcpy(item, storage[s], item_size[s]);
    occupied[s] = false;
    return pdTRUE;
}
int xTaskCreate(void (*fn)(void *), const char *name, unsigned stack, void *arg, unsigned prio, void *handle)
{
    (void)fn; (void)name; (void)stack; (void)arg; (void)prio; (void)handle;
    return pdPASS;
}

static uint8_t *read_file(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    *n = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(*n + 1);
    assert(b && fread(b, 1, *n, f) == *n);
    fclose(f);
    return b;
}

int flight_https_exchange(const char *url, const char *payload, int timeout,
                          char **out, size_t *length, flight_http_result *info)
{
    (void)info;
    assert(!payload && timeout == 7000 && !locked);
    ++calls;
    *out = NULL;
    *length = 0;
    if (forced_status) return forced_status;
    unsigned z, y, x;
    int used = 0;
    assert(sscanf(url, "https://tiles.arcgis.com/tiles/ssFJjBXIUyZDrSYZ/arcgis/rest/services/"
                       "VFR_Sectional/MapServer/tile/%u/%u/%u%n", &z, &y, &x, &used) == 3);
    assert(used && !url[used] && z >= 8 && z <= 12);
    char path[256];
    snprintf(path, sizeof path, FIXTURE_DIR "/z%u_%u_%u.tile", z, x, y);
    size_t n = 0;
    uint8_t *b = read_file(path, &n);
    /* Follow tests pan beyond the Tucson fixtures: serve a real chart tile. */
    if (!b && serve_any) b = read_file(FIXTURE_DIR "/z9_98_207.tile", &n);
    if (!b) return 404;
    if (serve_garbage) memcpy(b, "GIF89a!!", 8);
    if (serve_truncated) n /= 2;
    *out = (char *)b;
    *length = n;
    return 200;
}

/* Run the queued job exactly as the worker does. */
static void run_job(void)
{
    sectional_job job;
    assert(occupied[0]);
    memcpy(&job, storage[0], sizeof job);
    occupied[0] = false;
    sectional_result result = {.home = job.home, .map = job.map, .generation = job.generation};
    result.pixels = sectional_build(&job.map);
    result.ok = result.pixels != NULL;
    assert(!occupied[1]);
    memcpy(storage[1], &result, sizeof result);
    occupied[1] = true;
}

static flight_map home(unsigned radius)
{
    flight_map m;
    assert(flight_map_init(&m, 32222600, -110974700, radius));
    return m;
}

/* ---- portable math ------------------------------------------------------------ */
static void test_zoom_and_url(void)
{
    assert(flight_sectional_clamp_zoom(-5) == 8 && flight_sectional_clamp_zoom(0) == 8);
    assert(flight_sectional_clamp_zoom(7) == 8 && flight_sectional_clamp_zoom(8) == 8);
    assert(flight_sectional_clamp_zoom(10) == 10 && flight_sectional_clamp_zoom(12) == 12);
    assert(flight_sectional_clamp_zoom(13) == 12 && flight_sectional_clamp_zoom(22) == 12);
    char url[FLIGHT_SECTIONAL_URL_SIZE];
    assert(flight_sectional_url(7, 5, 6, url, sizeof url));
    assert(!strcmp(url, "https://tiles.arcgis.com/tiles/ssFJjBXIUyZDrSYZ/arcgis/rest/services/"
                        "VFR_Sectional/MapServer/tile/8/6/5"));
    assert(flight_sectional_url(13, 5, 6, url, sizeof url));
    assert(strstr(url, "/tile/12/6/5"));
    assert(flight_sectional_url(9, 97, 207, url, sizeof url));
    assert(strstr(url, "/tile/9/207/97"));
    assert(!flight_sectional_url(9, 1, 512, url, sizeof url)); /* row outside the world */
    assert(flight_sectional_url(9, 513, 1, url, sizeof url) && strstr(url, "/tile/9/1/1"));
    assert(!flight_sectional_url(9, 1, 1, url, 20));
    assert(!flight_sectional_url(9, 1, 1, NULL, sizeof url));
    puts("sectional zoom clamp and URL passed");
}

static void test_plan(void)
{
    const unsigned radii[] = {10, 25, 50, 100, 150, 250, 500, 1000};
    const unsigned zooms[] = {12, 12, 12, 11, 10, 9, 8, 8};
    flight_sectional_layout p;
    for (unsigned i = 0; i < 8; ++i) {
        flight_map m = home(radii[i]);
        assert(flight_sectional_plan(&m, &p));
        assert(p.zoom == zooms[i] && p.zoom >= 8 && p.zoom <= 12);
        assert(p.count > 0 && p.count <= FLIGHT_SECTIONAL_TILE_CAP);
        if (radii[i] < 1000) assert(p.side >= 256); /* never upscaled above zoom 8 */
        /* Tiles are contiguous and cover the whole 1024x600 home screen. */
        double min_l = 1e9, min_t = 1e9, max_r = -1e9, max_b = -1e9;
        for (unsigned k = 0; k < p.count; ++k) {
            min_l = fmin(min_l, p.tiles[k].left);
            min_t = fmin(min_t, p.tiles[k].top);
            max_r = fmax(max_r, p.tiles[k].left + p.side);
            max_b = fmax(max_b, p.tiles[k].top + p.side);
        }
        assert(min_l <= 0 && min_t <= 0 && max_r >= FLIGHT_MAP_WIDTH && max_b >= FLIGHT_MAP_HEIGHT);
    }
    /* 25 NM Tucson: home is the screen centre, so its projected pixel is (512, 300). */
    flight_map m = home(250);
    assert(flight_sectional_plan(&m, &p) && p.zoom == 9 && p.count == 12);
    float e, n, x, y;
    assert(flight_map_project(&m, 32.2226, -110.9747, &e, &n));
    flight_view_project(e, n, 0, 0, &x, &y);
    assert(fabsf(x - 512) < 0.01f && fabsf(y - 300) < 0.01f);
    /* KTUS, KDMA and KAVQ land inside the planned composite at their projected pixels. */
    const double ap[][2] = {{32.1161, -110.9410}, {32.1665, -110.8831}, {32.4096, -111.2184}};
    for (unsigned i = 0; i < 3; ++i) {
        assert(flight_map_project(&m, ap[i][0], ap[i][1], &e, &n));
        flight_view_project(e, n, 0, 0, &x, &y);
        assert(x > 0 && x < FLIGHT_MAP_WIDTH && y > 0 && y < FLIGHT_MAP_HEIGHT);
        bool covered = false;
        for (unsigned k = 0; k < p.count; ++k)
            covered |= x >= p.tiles[k].left && x < p.tiles[k].left + p.side &&
                       y >= p.tiles[k].top && y < p.tiles[k].top + p.side;
        assert(covered);
    }
    /* Follow shift uses the same projection as every other raster layer. */
    int dx, dy;
    flight_view_layer_shift(0.5f, -0.25f, &dx, &dy);
    assert(dx == -150 && dy == -75);
    assert(!flight_sectional_plan(NULL, &p) && !flight_sectional_plan(&m, NULL));
    flight_map bad = m;
    bad.half_height = NAN;
    assert(!flight_sectional_plan(&bad, &p) && p.count == 0);
    puts("sectional plan passed");
}

static void test_paint_failures(void)
{
    flight_map m = home(250);
    flight_sectional_layout p;
    assert(flight_sectional_plan(&m, &p));
    uint8_t *canvas = calloc(1, CANVAS);
    uint8_t *rgba = malloc(TILE_RGBA);
    assert(canvas && rgba);
    for (unsigned i = 0; i < TILE_RGBA; i += 4) {
        rgba[i] = 10; rgba[i + 1] = 20; rgba[i + 2] = 30; rgba[i + 3] = 255;
    }
    assert(!flight_sectional_paint(NULL, &p, 0, rgba));
    assert(!flight_sectional_paint(canvas, NULL, 0, rgba));
    assert(!flight_sectional_paint(canvas, &p, 0, NULL));
    assert(!flight_sectional_paint(canvas, &p, p.count, rgba));
    double side = p.side;
    p.side = NAN;
    assert(!flight_sectional_paint(canvas, &p, 0, rgba));
    p.side = side;
    for (unsigned k = 0; k < p.count; ++k) assert(flight_sectional_paint(canvas, &p, k, rgba));
    size_t holes = 0;
    for (size_t i = 0; i < (size_t)FLIGHT_MAP_WIDTH * FLIGHT_MAP_HEIGHT; ++i) {
        const uint8_t *q = canvas + 4 * i;
        if (q[0] != 30 || q[1] != 20 || q[2] != 10 || q[3] != 255) ++holes;
    }
    assert(holes == 0); /* every screen pixel painted exactly, BGRA order */
    free(canvas);
    free(rgba);
    puts("sectional paint and crop passed");
}

/* ---- decode ------------------------------------------------------------------- */
static void test_decode(void)
{
    uint8_t *rgba = malloc(TILE_RGBA);
    size_t n = 0;
    uint8_t *jpg = read_file(FIXTURE_DIR "/z9_98_207.tile", &n);
    assert(jpg && decode_tile(jpg, n, rgba));
    /* Truncated JPEG (no end marker) and corrupt bodies are rejected, not decoded partially. */
    assert(!decode_tile(jpg, n / 2, rgba));
    assert(!decode_tile(jpg, 3, rgba));
    size_t pn = 0;
    uint8_t *png = read_file(FIXTURE_DIR "/edge_rgba.png", &pn);
    assert(png && png[0] == 137 && decode_tile(png, pn, rgba));
    size_t transparent = 0;
    for (size_t i = 3; i < TILE_RGBA; i += 4) transparent += rgba[i] == 0;
    assert(transparent > 0); /* PNG alpha survives for chart edges */
    assert(!decode_tile(png, pn / 2, rgba));
    const uint8_t junk[16] = "not an image!!!";
    assert(!decode_tile(junk, sizeof junk, rgba));
    assert(!decode_tile(NULL, 10, rgba));
    free(jpg);
    free(png);
    free(rgba);
    puts("sectional JPEG/PNG decode and rejection passed");
}

/* ---- firmware layer state ----------------------------------------------------- */
static flight_ui *const UI = (flight_ui *)&ui_layers;

static void update(const flight_map *m, uint32_t gen, bool online)
{
    sectional_layer_update(UI, m, gen, online, false);
}

static void follow(const flight_map *m, uint32_t gen, bool following)
{
    sectional_layer_update(UI, m, gen, true, following);
}

/* Pass enough locked passes for every retired composite to be released. */
static void drain(const flight_map *m, uint32_t gen, bool following)
{
    follow(m, gen, following);
    follow(m, gen, following);
}

/* FC-26: follow-mode recentring. The home chart is pinned, an anchored chart is
 * built around the follow view, the previous chart stays on screen at its own
 * anchor until the new one lands, and returning home is instant. Memory stays
 * bounded at two composites, every replaced buffer is released (ASan). */
static void test_anchor_alignment(void)
{
    /* A chart planned for a follow anchor is the home plan translated by exactly
     * the anchor's pixels: same zoom, same tiles, tile origins offset by anchor*300. */
    flight_map m = home(250), moved;
    flight_sectional_layout a, b;
    assert(flight_sectional_plan(&m, &a));
    const float offsets[][2] = {{0.2f, 0}, {0.9f, 0.1f}, {-1.3f, 0.7f}, {2.75f, 0.52f}};
    for (unsigned k = 0; k < sizeof offsets / sizeof *offsets; ++k) {
        float ae, an;
        assert(flight_map_offset(&m, offsets[k][0], offsets[k][1], &moved, &ae, &an));
        assert(flight_sectional_plan(&moved, &b) && b.zoom == a.zoom && fabs(b.side - a.side) < 1e-9);
        unsigned shared = 0;
        for (unsigned i = 0; i < a.count; ++i) {
            for (unsigned j = 0; j < b.count; ++j) {
                if (a.tiles[i].x != b.tiles[j].x || a.tiles[i].y != b.tiles[j].y) continue;
                ++shared;
                assert(fabs((b.tiles[j].left + ae * 300) - a.tiles[i].left) < 0.05);
                assert(fabs((b.tiles[j].top - an * 300) - a.tiles[i].top) < 0.05);
            }
        }
        assert(shared > 0);
    }
    puts("sectional anchored plan alignment passed");
}

static void test_layer_follow(void)
{
    flight_map m = home(250);
    const uint32_t gen = 9;
    ui_layers = FLIGHT_WX_LAYER_SECTIONAL;
    ticks += RETRY_MS + 1;
    view_east = view_north = 0;
    follow(&m, gen, false);
    if (occupied[0]) { run_job(); follow(&m, gen, false); }
    const void *home_img = ui_sectional;
    assert(home_img && ui_anchor_east == 0 && ui_anchor_north == 0);
    assert(slots[SLOT_HOME].pixels && !slots[SLOT_AWAY].pixels);

    /* Pan 0.9 radius east while following: home chart stays up, shifted, and a
     * chart anchored at the view is requested. */
    serve_any = true;
    view_east = 0.9f;
    view_north = 0.1f;
    follow(&m, gen, true);
    assert(ui_sectional == home_img && occupied[0]);
    sectional_job job;
    memcpy(&job, storage[0], sizeof job);
    float ae, an;
    assert(same_map(&job.home, &m) && flight_map_anchor_of(&m, &job.map, &ae, &an));
    assert(fabsf(ae - 0.9f) * 300 < 0.6f && fabsf(an - 0.1f) * 300 < 0.6f);
    run_job();
    follow(&m, gen, true);
    const void *away_img = ui_sectional;
    assert(away_img && away_img != home_img && ui_anchor_east == ae && ui_anchor_north == an);
    assert(flight_view_anchor_gap(view_east, view_north, ui_anchor_east, ui_anchor_north) == 0);
    assert(slots[SLOT_HOME].pixels && slots[SLOT_AWAY].pixels); /* home pinned */
    const lv_image_dsc_t *img = away_img;
    size_t holes = 0;
    for (size_t i = 0; i < 1024 * 600; ++i) holes += img->data[4 * i + 3] == 0;
    assert(holes == 0); /* the anchored chart fills the whole screen */

    /* Drift inside the threshold: no refetch. */
    int before = calls;
    view_east = 0.9f + FLIGHT_LAYER_RECENTER_RADII * 0.9f;
    follow(&m, gen, true);
    assert(!occupied[0] && calls == before && ui_sectional == away_img);

    /* Past the threshold: the current chart stays (no blank frame) until the
     * recentred one replaces it in place; the old buffer is freed after a pass. */
    view_east = 1.5f;
    follow(&m, gen, true);
    assert(occupied[0] && ui_sectional == away_img && ui_anchor_east == ae);
    const uint8_t *old_pixels = slots[SLOT_AWAY].pixels;
    run_job();
    follow(&m, gen, true);
    assert(ui_sectional != away_img && ui_sectional != home_img && ui_anchor_east > 1.49f);
    assert(slots[SLOT_AWAY].pixels != old_pixels && retired[0] == old_pixels);
    drain(&m, gen, true);
    assert(!retired[0] && !retired[1]);

    /* A result for an older anchor still lands and is shown at its own anchor. */
    view_east = 2.0f;
    follow(&m, gen, true);
    assert(occupied[0]);
    view_east = 2.6f; /* moved again before the result arrived */
    run_job();
    follow(&m, gen, true);
    assert(ui_anchor_east > 1.99f && ui_anchor_east < 2.01f);
    assert(occupied[0]); /* and the newer anchor is requested right away */
    run_job();
    follow(&m, gen, true);
    assert(ui_anchor_east > 2.59f && ui_anchor_east < 2.61f);

    /* Exact recentre once the view has been off-anchor (by whole pixels) for
     * FLIGHT_LAYER_EXACT_S: a settled view ends fully covered. */
    view_east = 2.6f + 10 / 300.0f;
    follow(&m, gen, true);
    assert(!occupied[0]);
    ticks += FLIGHT_LAYER_EXACT_S * 1000 + 1;
    follow(&m, gen, true);
    assert(occupied[0]);
    run_job();
    follow(&m, gen, true);
    assert(flight_view_anchor_gap(view_east, view_north, ui_anchor_east, ui_anchor_north) == 0);

    /* Follow ends: the view eases home; the pinned home chart returns with no
     * fetch, and once home the follow slot is released. */
    before = calls;
    view_east = 0.05f;
    view_north = 0;
    follow(&m, gen, false);
    assert(ui_sectional == home_img && ui_anchor_east == 0 && !occupied[0] && calls == before);
    view_east = 0;
    follow(&m, gen, false);
    assert(!slots[SLOT_AWAY].pixels && ui_sectional == home_img);
    drain(&m, gen, false);
    assert(!retired[0] && !retired[1] && calls == before);

    /* Range change while following: anchored chart of another range is never shown. */
    flight_map m50 = home(500);
    view_east = 0.9f;
    follow(&m50, gen, true);
    assert(ui_sectional == NULL);
    for (int k = 0; k < 2 && occupied[0]; ++k) { /* home and away charts take turns */
        run_job();
        follow(&m50, gen, true);
    }
    assert(ui_sectional != NULL && ui_anchor_east > 0.89f);
    view_east = 0;
    /* The 50 NM home chart took the home slot: back at 25 NM the chart of the
     * other range is never shown and the 25 NM home chart is fetched again. */
    follow(&m, gen, false);
    assert(ui_sectional == NULL && occupied[0]);
    run_job();
    follow(&m, gen, false);
    assert(ui_sectional != NULL && ui_anchor_east == 0 && same_map(&slots[SLOT_HOME].map, &m));
    home_img = ui_sectional;
    serve_any = false;
    drain(&m, gen, false);

    /* Sectional enabled while following far away with no home chart: after the
     * away chart lands the home chart is fetched too, so stopping follow later
     * (even offline) shows a complete home chart with no fetch. */
    follow(&m, gen, false);
    if (occupied[0]) { run_job(); follow(&m, gen, false); }
    ui_layers = 0; /* Sectional off: no chart held at all */
    slot_release(&slots[SLOT_HOME]);
    slot_release(&slots[SLOT_AWAY]);
    drain(&m, gen, false);
    assert(!occupied[0] && !retired[0] && !retired[1]);
    serve_any = true;
    view_east = 2.2f;
    view_north = 0.3f;
    follow(&m, gen, true);
    assert(!occupied[0]);
    ui_layers = FLIGHT_WX_LAYER_SECTIONAL; /* turned on while following far away */
    follow(&m, gen, true);
    assert(occupied[0]);
    run_job();
    view_east = 2.6f; /* the aircraft keeps moving: the away anchor is stale again */
    follow(&m, gen, true); /* away chart shown; the missing home chart gets this turn */
    assert(slots[SLOT_AWAY].pixels && !slots[SLOT_HOME].pixels && occupied[0]);
    memcpy(&job, storage[0], sizeof job);
    assert(same_map(&job.map, &m));
    run_job();
    follow(&m, gen, true);
    assert(slots[SLOT_HOME].pixels && ui_anchor_east > 2.19f);
    assert(occupied[0]); /* then the moved away anchor */
    memcpy(&job, storage[0], sizeof job);
    assert(!same_map(&job.map, &m));
    run_job();
    follow(&m, gen, true);
    assert(ui_anchor_east > 2.59f && slots[SLOT_HOME].pixels);
    before = calls;
    view_east = view_north = 0;
    sectional_layer_update(UI, &m, gen, false, false); /* offline */
    assert(ui_anchor_east == 0 && ui_sectional != NULL && !occupied[0] && calls == before);
    drain(&m, gen, false);

    /* Backoff holds for every anchor of the same home while the aircraft moves. */
    forced_status = 503;
    view_east = 1.0f;
    follow(&m, gen, true);
    assert(occupied[0]);
    run_job();
    follow(&m, gen, true); /* failure recorded */
    before = calls;
    for (int k = 1; k <= 5; ++k) {
        view_east = 1.0f + 0.5f * (float)k; /* new anchor every pass */
        follow(&m, gen, true);
        assert(!occupied[0] && calls == before);
    }
    ticks += RETRY_MS + 1;
    forced_status = 0;
    follow(&m, gen, true);
    assert(occupied[0]);
    run_job();
    follow(&m, gen, true);
    view_east = 0;
    serve_any = false;
    drain(&m, gen, false);
    puts("sectional follow recentring passed");
}

static void test_layer(void)
{
    flight_map m = home(250);
    ui_layers = 0;
    update(&m, 1, true);
    assert(calls == 0 && ui_sectional == NULL); /* disabled: never fetches */

    ui_layers = FLIGHT_WX_LAYER_SECTIONAL;
    update(&m, 1, false);
    assert(calls == 0); /* offline: no fetch */
    update(&m, 1, true);
    assert(occupied[0] && calls == 0 && ui_sectional == NULL);
    run_job();
    assert(calls == 12);
    update(&m, 1, true);
    assert(ui_sectional != NULL);
    const lv_image_dsc_t *img = ui_sectional;
    assert(img->header.w == 1024 && img->header.h == 600 && img->data);
    size_t holes = 0;
    for (size_t i = 0; i < 1024 * 600; ++i) holes += img->data[4 * i + 3] == 0;
    assert(holes == 0);
    int before = calls;
    update(&m, 1, true);
    assert(calls == before && !occupied[0]); /* current composite: no refetch */

    /* Toggle off hides without refetching; on again reuses the composite. */
    ui_layers = 0;
    update(&m, 1, true);
    assert(ui_sectional == NULL);
    ui_layers = FLIGHT_WX_LAYER_SECTIONAL;
    update(&m, 1, true);
    assert(ui_sectional == img && !occupied[0]);

    /* Range change hides the old composite and refetches. Failure keeps... the
     * old composite is for another range, so the layer stays hidden and retries later. */
    flight_map m50 = home(500);
    forced_status = 503;
    update(&m50, 1, true);
    assert(ui_sectional == NULL && occupied[0]);
    run_job();
    update(&m50, 1, true);
    assert(ui_sectional == NULL);
    before = calls;
    update(&m50, 1, true);
    assert(!occupied[0] && calls == before); /* backoff */
    ticks += RETRY_MS + 1;
    forced_status = 0;

    /* Returning to 25 NM shows the retained composite again (same viewport). */
    flight_map m25 = home(250);
    update(&m25, 2, true);
    assert(ui_sectional == img && !occupied[0]);

    /* Stale result after a home change is discarded. */
    flight_map moved;
    assert(flight_map_init(&moved, 33000000, -111000000, 250));
    forced_status = 404; /* moved home has no fixtures */
    update(&moved, 4, true); /* starts a job for the moved home */
    assert(ui_sectional == NULL && occupied[0]);
    run_job();
    update(&m25, 5, true); /* home moved back before the result arrived: dropped */
    assert(ui_sectional == img);
    forced_status = 0;
    ticks += RETRY_MS + 1;

    /* Out of memory is a clean failure. */
    ticks += RETRY_MS + 1;
    oom = true;
    update(&moved, 4, true);
    if (occupied[0]) run_job();
    update(&moved, 4, true);
    assert(ui_sectional == NULL);
    oom = false;
    puts("sectional layer state passed");
}

int main(void)
{
    lv_init();
    test_zoom_and_url();
    test_plan();
    test_paint_failures();
    test_decode();
    test_layer();
    test_anchor_alignment();
    test_layer_follow();
    puts("FC-25 sectional tests passed");
    return 0;
}
