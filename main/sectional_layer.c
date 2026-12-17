#include "sectional_layer.h"
#include "flight_sectional.h"
#include "network.h"
#include "esp_heap_caps.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "src/libs/lodepng/lodepng.h"
#include "src/libs/tjpgd/tjpgd.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RETRY_MS 120000
#define REFRESH_MS (24 * 3600 * 1000) /* FAA charts change on a 56-day cycle */
#define TILE_BYTES_MAX (256U * 1024U)
#define TILE_RGBA (4U * 256U * 256U)
#define CANVAS FLIGHT_SECTIONAL_CANVAS_BYTES

typedef struct {
    flight_map home; /* home viewport the anchor is relative to */
    flight_map map;  /* viewport actually fetched (home or a follow anchor) */
    uint32_t generation;
} sectional_job;

typedef struct {
    flight_map home, map;
    uint32_t generation;
    bool ok;
    uint8_t *pixels; /* owned by the receiver */
} sectional_result;

static QueueHandle_t requests, results;

static bool same_map(const flight_map *a, const flight_map *b)
{
    return a->latitude_e6 == b->latitude_e6 && a->longitude_e6 == b->longitude_e6 &&
           a->radius_tenths_nm == b->radius_tenths_nm;
}

/* ---- decode one 256x256 tile into RGBA ------------------------------------ */

typedef struct {
    const uint8_t *data;
    size_t size, pos;
    uint8_t *rgba;
} jpeg_io;

static size_t jpeg_in(JDEC *jd, uint8_t *buf, size_t n)
{
    jpeg_io *io = jd->device;
    size_t left = io->size - io->pos;
    if (n > left) n = left;
    if (buf) memcpy(buf, io->data + io->pos, n);
    io->pos += n;
    return n;
}

static int jpeg_out(JDEC *jd, void *bitmap, JRECT *rect)
{
    jpeg_io *io = jd->device;
    const uint8_t *src = bitmap;
    if (rect->right >= 256 || rect->bottom >= 256) return 0;
    for (unsigned y = rect->top; y <= rect->bottom; ++y) {
        uint8_t *dst = io->rgba + 4 * (y * 256 + rect->left);
        for (unsigned x = rect->left; x <= rect->right; ++x, dst += 4, src += 3) {
            dst[0] = src[0];
            dst[1] = src[1];
            dst[2] = src[2];
            dst[3] = 255;
        }
    }
    return 1;
}

static bool decode_jpeg(const uint8_t *data, size_t size, uint8_t *rgba)
{
    /* jd_decomp reports success even when the entropy stream ends early, so
     * require the end-of-image marker before decoding. */
    if (size < 4 || data[size - 2] != 0xff || data[size - 1] != 0xd9) return false;
    void *pool = malloc(8192);
    if (!pool) return false;
    jpeg_io io = {.data = data, .size = size, .rgba = rgba};
    JDEC jd;
    bool ok = jd_prepare(&jd, jpeg_in, pool, 8192, &io) == JDR_OK &&
              jd.width == 256 && jd.height == 256 &&
              jd_decomp(&jd, jpeg_out, 0) == JDR_OK;
    free(pool);
    return ok;
}

static bool decode_png(const uint8_t *data, size_t size, uint8_t *rgba)
{
    /* PNG IHDR must say 256x256 before allocating a decode buffer. */
    if (size < 24 || data[16] || data[17] || data[18] != 1 || data[19] ||
        data[20] || data[21] || data[22] != 1 || data[23])
        return false;
    if (!bsp_display_lock(1000)) return false;
    LodePNGState decoder;
    lodepng_state_init(&decoder);
    decoder.decoder.zlibsettings.max_output_size = TILE_RGBA + 512U;
#ifdef LODEPNG_COMPILE_ANCILLARY_CHUNKS
    decoder.decoder.read_text_chunks = 0;
    decoder.decoder.max_icc_size = 32768;
#endif
    unsigned char *raw = NULL;
    unsigned w = 0, h = 0;
    unsigned error = lodepng_decode(&raw, &w, &h, &decoder, data, size);
    lodepng_state_cleanup(&decoder);
    bsp_display_unlock();

    /* LVGL 9.3's bundled decoder returns a private draw buffer, not bytes. */
    lv_draw_buf_t *buf = (lv_draw_buf_t *)raw;
    if (!buf) return false;
    bool ok = !error && w == 256 && h == 256 && buf->data && buf->header.stride == 1024 &&
              buf->data_size >= TILE_RGBA;
    if (ok) memcpy(rgba, buf->data, TILE_RGBA);
    while (!bsp_display_lock(100)) { /* Wait for the UI. */ }
    lv_draw_buf_destroy(buf);
    bsp_display_unlock();
    return ok;
}

static bool decode_tile(const uint8_t *data, size_t size, uint8_t *rgba)
{
    if (!data || size < 8) return false;
    if (data[0] == 0xff && data[1] == 0xd8) return decode_jpeg(data, size, rgba);
    static const uint8_t png_sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (!memcmp(data, png_sig, 8)) return decode_png(data, size, rgba);
    return false;
}

/* ---- worker: never touches LVGL objects ------------------------------------ */

/* Build the full composite for one viewport. NULL on any plan, fetch, decode,
 * paint or allocation failure; every temporary buffer is released here. */
static uint8_t *sectional_build(const flight_map *map)
{
    flight_sectional_layout plan;
    uint8_t *canvas = NULL, *rgba = NULL;
    if (flight_sectional_plan(map, &plan)) {
        canvas = heap_caps_malloc(CANVAS, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        rgba = malloc(TILE_RGBA);
    }
    bool ok = canvas && rgba;
    if (ok) memset(canvas, 0, CANVAS); /* transparent where no chart exists */
    for (unsigned i = 0; ok && i < plan.count; ++i) {
        char url[FLIGHT_SECTIONAL_URL_SIZE];
        char *body = NULL;
        size_t length = 0;
        ok = flight_sectional_url(plan.zoom, plan.tiles[i].x, plan.tiles[i].y, url, sizeof url) &&
             flight_https_exchange(url, NULL, 7000, &body, &length, NULL) == 200 &&
             body && length && length <= TILE_BYTES_MAX &&
             decode_tile((const uint8_t *)body, length, rgba) &&
             flight_sectional_paint(canvas, &plan, i, rgba);
        free(body);
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    free(rgba);
    if (!ok) {
        free(canvas);
        canvas = NULL;
    }
    return canvas;
}

static void sectional_worker(void *context)
{
    (void)context;
    sectional_job job;
    for (;;) {
        if (xQueueReceive(requests, &job, portMAX_DELAY) != pdTRUE) continue;
        sectional_result result = {.home = job.home, .map = job.map, .generation = job.generation};
        result.pixels = sectional_build(&job.map);
        result.ok = result.pixels != NULL;
        xQueueSend(results, &result, portMAX_DELAY);
    }
}

/* ---- application side (display lock held) ----------------------------------
 * Two composite slots, both 1024x600 BGRA in PSRAM (2.4 MB each):
 *   SLOT_HOME  the home viewport, pinned while following so the return home is
 *              instant (no refetch, no blank frame);
 *   SLOT_AWAY  the latest follow-anchored viewport (flight_map_offset()).
 * The UI shows whichever compatible slot leaves the smaller uncovered strip for
 * the current view, at that slot's own anchor, so a recentred composite simply
 * replaces the previous one in place. Steady state: 1 slot at home, 2 while
 * following; a replaced buffer is freed one locked pass later (LVGL may still
 * be drawing it) and the worker builds at most one more, so the worst case is
 * bounded at 2 slots + 2 retired + 1 in flight. */
enum { SLOT_HOME, SLOT_AWAY, SLOTS };

typedef struct {
    uint8_t *pixels;
    flight_map home, map;
    float east, north; /* home-relative anchor of this composite */
    TickType_t at;
    lv_image_dsc_t image[2]; /* ping-pong so a new composite is a new LVGL source */
    unsigned which;
} sectional_slot;

static sectional_slot slots[SLOTS];
static uint8_t *retired[2];
static bool retired_stale[2];
static float anchor_east, anchor_north;

static void retire(uint8_t *pixels)
{
    if (!pixels) return;
    for (unsigned i = 0; i < 2; ++i) {
        if (!retired[i]) {
            retired[i] = pixels;
            retired_stale[i] = false;
            return;
        }
    }
    /* Both entries busy (cannot happen: one result per pass). Never leak. */
    free(pixels);
}

static void slot_release(sectional_slot *slot)
{
    for (unsigned i = 0; i < 2; ++i) lv_image_cache_drop(&slot->image[i]);
    retire(slot->pixels);
    *slot = (sectional_slot){0};
}

static void slot_store(sectional_slot *slot, const sectional_result *result, float east, float north)
{
    uint8_t *old = slot->pixels;
    const unsigned which = slot->which ^ 1;
    lv_image_cache_drop(&slot->image[slot->which]);
    lv_image_cache_drop(&slot->image[which]);
    slot->pixels = result->pixels;
    slot->home = result->home;
    slot->map = result->map;
    slot->east = east;
    slot->north = north;
    slot->at = xTaskGetTickCount();
    slot->which = which;
    slot->image[which] = (lv_image_dsc_t){
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888,
                   .w = FLIGHT_MAP_WIDTH, .h = FLIGHT_MAP_HEIGHT,
                   .stride = FLIGHT_MAP_WIDTH * 4},
        .data = slot->pixels, .data_size = CANVAS};
    slot->image[which ^ 1] = (lv_image_dsc_t){0};
    retire(old);
}

/* Same home viewport (home coordinates and range): the slot can be placed exactly. */
static bool slot_usable(const sectional_slot *slot, const flight_map *home)
{
    return slot->pixels && home && same_map(&slot->home, home);
}

void sectional_layer_update(flight_ui *ui, const flight_map *map, uint32_t generation,
                            bool online, bool following)
{
    static bool busy, running;
    static bool failed;
    static flight_map failed_home; /* backoff applies to every anchor of this home */
    static bool home_turn; /* after an away fetch the home chart gets the next turn */
    static TickType_t retry_at;
    sectional_result result;
    if (!ui) return;
    const bool enabled = (flight_ui_wx_layers(ui) & FLIGHT_WX_LAYER_SECTIONAL) != 0;

    /* Release replaced composites one locked pass after the descriptor stopped
     * referencing them (LVGL renders between passes). */
    for (unsigned i = 0; i < 2; ++i) {
        if (retired[i] && retired_stale[i]) {
            free(retired[i]);
            retired[i] = NULL;
        }
        retired_stale[i] = retired[i] != NULL;
    }

    /* Anchor the fetch around the follow view (home when not following). */
    float view_east = 0, view_north = 0, target_east = 0, target_north = 0;
    flight_ui_get_view(ui, &view_east, &view_north);
    flight_ui_get_view_target(ui, &target_east, &target_north);
    static TickType_t anchored_at;
    const bool exact = (TickType_t)(xTaskGetTickCount() - anchored_at) >=
                       pdMS_TO_TICKS(FLIGHT_LAYER_EXACT_S * 1000);
    if (flight_layer_anchor_update(following && map, target_east, target_north,
                                   FLIGHT_LAYER_RECENTER_RADII, exact, &anchor_east, &anchor_north))
        anchored_at = xTaskGetTickCount();
    flight_map wanted;
    float wanted_east = 0, wanted_north = 0;
    bool have_wanted = map && flight_map_offset(map, anchor_east, anchor_north, &wanted,
                                                &wanted_east, &wanted_north);
    if (map && !have_wanted) { /* anchor not representable: fall back to home */
        anchor_east = anchor_north = 0;
        have_wanted = flight_map_offset(map, 0, 0, &wanted, &wanted_east, &wanted_north);
    }

    if (busy && xQueueReceive(results, &result, 0) == pdTRUE) {
        busy = false;
        float east = 0, north = 0;
        /* Any composite of the current home and range is placeable at its own
         * anchor, even if the view has since moved on: show it, never blank. */
        const bool usable = map && same_map(&result.home, map) &&
                            flight_map_anchor_of(map, &result.map, &east, &north);
        if (result.ok && result.pixels && usable) {
            const bool home_view = same_map(&result.map, map);
            slot_store(&slots[home_view ? SLOT_HOME : SLOT_AWAY], &result, east, north);
            failed = false;
        } else {
            free(result.pixels);
            /* Any anchor of the current home: a moving follow anchor must not
             * bypass the timeout/service-error backoff. */
            if (!result.ok && map && same_map(&result.home, map)) {
                failed = true;
                failed_home = result.home;
                retry_at = xTaskGetTickCount() + pdMS_TO_TICKS(RETRY_MS);
            }
        }
    }

    /* Back home and the home chart is on screen: give the follow slot's PSRAM back. */
    if (!following && slots[SLOT_AWAY].pixels && slot_usable(&slots[SLOT_HOME], map) &&
        anchor_east == 0 && anchor_north == 0 && view_east == 0 && view_north == 0)
        slot_release(&slots[SLOT_AWAY]);

    /* Show the usable slot that leaves the smaller uncovered strip. */
    const sectional_slot *show = NULL;
    unsigned best = 0;
    for (unsigned i = 0; i < SLOTS; ++i) {
        if (!slot_usable(&slots[i], map)) continue;
        unsigned gap = flight_view_anchor_gap(view_east, view_north, slots[i].east, slots[i].north);
        if (!show || gap < best) {
            show = &slots[i];
            best = gap;
        }
    }
    if (enabled && show)
        flight_ui_set_sectional(ui, &show->image[show->which], show->east, show->north);
    else
        flight_ui_set_sectional(ui, NULL, 0, 0);

    /* Fetch the wanted viewport unless a slot already holds it and is fresh;
     * refresh an expired chart in the background while the old one stays visible.
     * Then make sure the home chart exists too (Sectional may have been enabled
     * while following far away), so the return home is always covered. */
    if (!enabled || !have_wanted || !online || busy) return;
    if (failed && same_map(&failed_home, map) &&
        (int32_t)(xTaskGetTickCount() - retry_at) < 0)
        return;
    /* Take turns: a moving aircraft keeps the away anchor stale, which must not
     * starve a missing home chart. */
    const flight_map *targets[2] = {home_turn ? map : &wanted, home_turn ? &wanted : map};
    const flight_map *fetch = NULL;
    for (unsigned t = 0; t < 2 && !fetch; ++t) {
        const sectional_slot *holder = NULL;
        for (unsigned i = 0; i < SLOTS; ++i)
            if (slot_usable(&slots[i], map) && same_map(&slots[i].map, targets[t])) holder = &slots[i];
        const bool expired = holder &&
                             (TickType_t)(xTaskGetTickCount() - holder->at) >= pdMS_TO_TICKS(REFRESH_MS);
        if (!holder || expired) fetch = targets[t];
    }
    if (!fetch) return;
    home_turn = !same_map(fetch, map);
    if (!requests) requests = xQueueCreate(1, sizeof(sectional_job));
    if (!results) results = xQueueCreate(1, sizeof(sectional_result));
    if (!running && requests && results)
        running = xTaskCreate(sectional_worker, "sectional", 12288, NULL, 2, NULL) == pdPASS;
    sectional_job job = {.home = *map, .map = *fetch, .generation = generation};
    busy = running && xQueueSend(requests, &job, 0) == pdTRUE;
}
