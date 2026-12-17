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
    flight_map map;
    uint32_t generation;
} sectional_job;

typedef struct {
    flight_map map;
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
        sectional_result result = {.map = job.map, .generation = job.generation};
        result.pixels = sectional_build(&job.map);
        result.ok = result.pixels != NULL;
        xQueueSend(results, &result, portMAX_DELAY);
    }
}

/* ---- application side (display lock held) ---------------------------------- */

void sectional_layer_update(flight_ui *ui, const flight_map *map, uint32_t generation,
                            bool online)
{
    static bool busy, running;
    static uint8_t *shown;   /* published composite, referenced by image */
    static uint8_t *retired; /* replaced composite, released on the next pass */
    static bool retired_stale;
    static lv_image_dsc_t image;
    static flight_map shown_map;
    static bool have_shown;
    static bool failed;
    static flight_map failed_map;
    static TickType_t retry_at, shown_at;
    sectional_result result;
    if (!ui) return;
    const bool enabled = (flight_ui_wx_layers(ui) & FLIGHT_WX_LAYER_SECTIONAL) != 0;

    if (busy && xQueueReceive(results, &result, 0) == pdTRUE) {
        busy = false;
        const bool wanted = map && same_map(&result.map, map);
        if (result.ok && result.pixels && wanted) {
            /* The previous pass already dropped the retired descriptor cache. */
            free(retired);
            retired = shown;
            shown = result.pixels;
            shown_map = result.map;
            have_shown = true;
            shown_at = xTaskGetTickCount();
            failed = false;
            if (retired) {
                lv_image_cache_drop(&image);
                retired_stale = false;
            }
            image = (lv_image_dsc_t){
                .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888,
                           .w = FLIGHT_MAP_WIDTH, .h = FLIGHT_MAP_HEIGHT,
                           .stride = FLIGHT_MAP_WIDTH * 4},
                .data = shown, .data_size = CANVAS};
        } else {
            free(result.pixels);
            if (!result.ok && wanted) {
                failed = true;
                failed_map = result.map;
                retry_at = xTaskGetTickCount() + pdMS_TO_TICKS(RETRY_MS);
            }
        }
    }
    /* Release a replaced composite one locked pass after the descriptor stopped
     * referencing it (LVGL renders between passes). */
    if (retired && retired_stale) {
        free(retired);
        retired = NULL;
    }
    retired_stale = retired != NULL;

    /* Keyed by viewport only: a generation bump for the same home keeps the chart. */
    const bool current = have_shown && map && same_map(&shown_map, map);
    flight_ui_set_sectional(ui, enabled && current ? &image : NULL);

    /* Refresh an expired chart in the background while the previous one stays visible. */
    const bool expired = current && (TickType_t)(xTaskGetTickCount() - shown_at) >= pdMS_TO_TICKS(REFRESH_MS);
    if (!enabled || !map || !online || busy || (current && !expired)) return;
    if (failed && same_map(&failed_map, map) &&
        (int32_t)(xTaskGetTickCount() - retry_at) < 0)
        return;
    if (!requests) requests = xQueueCreate(1, sizeof(sectional_job));
    if (!results) results = xQueueCreate(1, sizeof(sectional_result));
    if (!running && requests && results)
        running = xTaskCreate(sectional_worker, "sectional", 12288, NULL, 2, NULL) == pdPASS;
    sectional_job job = {.map = *map, .generation = generation};
    busy = running && xQueueSend(requests, &job, 0) == pdTRUE;
}
