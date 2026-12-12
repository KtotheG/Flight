#include "rain_layer.h"
#include "flight_rain.h"
#include "flight_radar.h"
#include "flight_radar_pixels.h"
#include "network.h"
#include "esp_heap_caps.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "src/libs/lodepng/lodepng.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {
    flight_map map;
    uint32_t generation;
    int64_t cached, observed;
    int index;
    unsigned cooldown;
    bool success;
} rain_job;

static QueueHandle_t requests, results;
static uint8_t *buffers[2];

static bool fetch(rain_job *job, const char *url, char **data, size_t *size)
{
    flight_http_result info;
    int status = flight_https_exchange(url, NULL, 7000, data, size, &info);
#ifdef FLIGHT_FRAME_TRIAL
    const uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    ESP_LOGI("trial", "RAIN_HEAP internal=%u largest=%u low=%u",
             (unsigned)heap_caps_get_free_size(caps),
             (unsigned)heap_caps_get_largest_free_block(caps),
             (unsigned)heap_caps_get_minimum_free_size(caps));
    ESP_LOGI("trial", "RAIN_HTTP status=%d bytes=%u", status, (unsigned)*size);
#endif
    if (status == 429 || status == 403) job->cooldown = 3600;
    if (info.retry_after_s > (int)job->cooldown) job->cooldown = info.retry_after_s;
    return status == 200;
}

static bool rain_tile_header(const unsigned char *bytes, size_t size)
{
    /* Pinned LVGL decodes native scanlines into a 4-byte-per-pixel
     * draw buffer before color conversion. Reject 16-bit samples. */
    static const unsigned char expected[] = {
        137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R',
        0, 0, 1, 0, 0, 0, 1, 0
    };
    return bytes && size >= 33 && !memcmp(bytes, expected, sizeof expected) &&
           (bytes[24] == 1 || bytes[24] == 2 || bytes[24] == 4 || bytes[24] == 8);
}

static bool download(rain_job *job)
{
    flight_radar_plan plan;
    if (!flight_radar_plan_tiles(&job->map, 0, 7, 8, &plan)) return false;
#ifdef FLIGHT_FRAME_TRIAL
    char frame[FLIGHT_RAIN_PATH];
#endif
    char *data = NULL;
    size_t size = 0;
    if (fetch(job, "https://api.rainviewer.com/public/weather-maps.json", &data, &size)) {
#ifdef FLIGHT_FRAME_TRIAL
        const char *reason;
        job->observed = flight_rain_frame(data, size, time(NULL), &reason, frame);
        ESP_LOGI("trial", "RAIN_METADATA reason=%s", reason);
#else
        job->observed = flight_rain_latest(data, size, time(NULL));
#endif
    }
    free(data);
    if (!job->observed || job->observed < job->cached) return false;
    if (job->observed == job->cached) return true;
    uint8_t **target = &buffers[job->index];
    if (!*target) *target = heap_caps_malloc(FLIGHT_RADAR_CANVAS_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!*target) return false;
    memset(*target, 0, FLIGHT_RADAR_CANVAS_BYTES);
    uint64_t decoded = 0;
    for (unsigned i = 0; i < plan.count; ++i) {
        char url[160];
        if (!flight_wifi_online()) return false;
#ifdef FLIGHT_FRAME_TRIAL
        if (!flight_rain_frame_url(url, sizeof url, frame, job->observed, plan.zoom,
                                   plan.tiles[i].x, plan.tiles[i].y)) return false;
#else
        if (!flight_rain_url(url, sizeof url, job->observed, plan.zoom,
                             plan.tiles[i].x, plan.tiles[i].y)) return false;
#endif
        vTaskDelay(pdMS_TO_TICKS(1000));
        /* LVGL 9.3's bundled lodepng returns a draw buffer, not raw pixels. */
        lv_draw_buf_t *decoded_tile = NULL;
        unsigned w = 0, h = 0;
        /* Bound dimensions before allowing the decoder to allocate pixels. */
        bool ok = fetch(job, url, &data, &size) &&
            rain_tile_header((const unsigned char *)data, size) &&
            bsp_display_lock(100);
        if (ok) {
            LodePNGState decoder;
            lodepng_state_init(&decoder);
            decoder.decoder.zlibsettings.max_output_size = FLIGHT_RADAR_RGBA_BYTES + 512;
#ifdef LODEPNG_COMPILE_ANCILLARY_CHUNKS
            decoder.decoder.read_text_chunks = 0;
            decoder.decoder.max_icc_size = 32768;
#endif
            unsigned char *raw = NULL;
            unsigned error = lodepng_decode(&raw, &w, &h, &decoder,
                                             (const unsigned char *)data, size);
            lodepng_state_cleanup(&decoder);
            decoded_tile = (lv_draw_buf_t *)raw;
            ok = !error && w == 256 && h == 256 && decoded_tile && decoded_tile->data &&
                 decoded_tile->header.stride == 1024 &&
                 decoded_tile->data_size >= FLIGHT_RADAR_RGBA_BYTES;
            bsp_display_unlock();
            /* This unpublished buffer belongs solely to the worker. */
            if (ok) ok = flight_radar_paint(*target, &plan, i, decoded_tile->data);
            if (decoded_tile) {
                while (!bsp_display_lock(100)) vTaskDelay(pdMS_TO_TICKS(10));
                lv_draw_buf_destroy(decoded_tile);
                bsp_display_unlock();
            }
        }
        free(data);
        if (!ok) return false;
        decoded |= UINT64_C(1) << i;
    }
    return decoded == plan.required;
}

static void worker(void *arg)
{
    (void)arg;
    rain_job job;
    for (;;) {
        if (xQueueReceive(requests, &job, portMAX_DELAY) != pdTRUE) continue;
        job.success = download(&job);
#ifdef FLIGHT_FRAME_TRIAL
        flight_end_tiles();
        ESP_LOGI("trial", "RAIN_RESULT success=%d observed=%lld", job.success, (long long)job.observed);
#endif
        xQueueSend(results, &job, portMAX_DELAY);
    }
}

void rain_layer_update(flight_ui_view *view, bool enabled, const flight_map *map,
                       uint32_t generation, int64_t now, bool online)
{
    static flight_radar state;
    static uint32_t home;
    static unsigned range;
    static int active;
    static int64_t next, blocked;
    static bool busy, running;
    static char caption[144];
    static lv_image_dsc_t images[2];
    int64_t mono = esp_timer_get_time() / 1000000;
    if (!map || generation != home || range != map->radius_tenths_nm) {
        state = (flight_radar){0};
        home = generation;
        range = map ? map->radius_tenths_nm : 0;
        next = 0;
    }
    rain_job job;
    if (busy && xQueueReceive(results, &job, 0) == pdTRUE) {
        busy = false;
        blocked = mono + job.cooldown;
        if (map && job.generation == generation && job.map.radius_tenths_nm == range) {
            if (!job.success || !flight_radar_commit(&state, job.observed, now, 1, 1))
                state.failed = true;
            else if (job.cached != job.observed) {
                active = job.index;
                lv_image_cache_drop(&images[active]);
                images[active] = (lv_image_dsc_t){
                    .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888,
                               .w = FLIGHT_MAP_WIDTH, .h = FLIGHT_MAP_HEIGHT, .stride = FLIGHT_MAP_WIDTH * 4},
                    .data = buffers[active], .data_size = FLIGHT_RADAR_CANVAS_BYTES};
            }
            next = mono + 300;
        }
    }
    if (!enabled || !map) return;
    if (!busy && online && mono >= next && mono >= blocked) {
        if (!requests) requests = xQueueCreate(1, sizeof job);
        if (!results) results = xQueueCreate(1, sizeof job);
        if (!running && requests && results)
            running = xTaskCreate(worker, "rain", 12288, NULL, 2, NULL) == pdPASS;
        job = (rain_job){.map = *map, .generation = generation,
                         .cached = state.observed, .index = 1 - active, .cooldown = 60};
        busy = running && xQueueSend(requests, &job, 0) == pdTRUE;
        if (!busy) next = mono + 60;
    }
    flight_availability status = flight_radar_status(&state, now, online);
    if (status == FLIGHT_UNAVAILABLE) {
        view->rain_status = busy ? "RainViewer | Loading precipitation" : "RainViewer | Precipitation unavailable";
        return;
    }
    time_t stamp = state.observed;
    struct tm utc;
    if (!gmtime_r(&stamp, &utc)) return;
    snprintf(caption, sizeof caption, "Precipitation %02d:%02d UTC%s | RainViewer.com | Regional\nBlank areas may lack coverage.",
             utc.tm_hour, utc.tm_min, status == FLIGHT_STALE ? " STALE" : "");
    view->rain = &images[active];
    view->rain_status = caption;
}
