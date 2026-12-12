#include "rain_layer.h"
#include "flight_radar.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <stdio.h>
#include <time.h>

typedef struct {
    flight_map map;
    uint32_t generation;
    bool ready, failed;
} rain_job;

static QueueHandle_t requests, results;

/* The application sends no further request until it has consumed the
 * completion and replaced the LVGL reference. Only the back buffer is painted. */
static void rain_worker(void *context)
{
    (void)context;
    rain_job job;
    for (;;) {
        if (xQueueReceive(requests, &job, portMAX_DELAY) != pdTRUE) continue;
        job.ready = flight_radar_refresh(&job.map, time(NULL));
        job.failed = flight_radar_failed();
        xQueueSend(results, &job, portMAX_DELAY);
    }
}

void rain_layer_update(flight_ui_view *view, bool enabled, const flight_map *map,
                       uint32_t generation, int64_t now, bool online)
{
    static bool busy, running, failed, detached;
    static int64_t observed, next_us;
    static flight_map published;
    static unsigned active;
    static lv_image_dsc_t images[2];
    static char caption[160];
    rain_job job;
    if (busy && xQueueReceive(results, &job, 0) == pdTRUE) {
        busy = false;
        if (map && generation == job.generation && map->radius_tenths_nm == job.map.radius_tenths_nm) {
            failed = job.failed;
            int64_t stamp = 0;
            const uint8_t *pixels = enabled && job.ready ? flight_radar_publish(map, &stamp) : NULL;
            if (pixels) {
                observed = stamp;
                published = *map;
                failed = false;
                if (images[active].data != pixels) {
                    active ^= 1;
                    lv_image_cache_drop(&images[active]);
                    images[active] = (lv_image_dsc_t){
                        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888,
                                   .w = FLIGHT_MAP_WIDTH, .h = FLIGHT_MAP_HEIGHT,
                                   .stride = FLIGHT_MAP_WIDTH * 4},
                        .data = pixels, .data_size = FLIGHT_MAP_WIDTH * FLIGHT_MAP_HEIGHT * 4
                    };
                }
            }
        }
    }
    if (!enabled) {
        /* The off click has detached the LVGL source. No worker may be
         * decoding or queued while we drop references and trim PSRAM. */
        if (!busy && (!detached || observed)) {
            if (!detached) {
                unsigned spare = active ^ 1;
                if (images[spare].data) lv_image_cache_drop(&images[spare]);
                images[spare] = (lv_image_dsc_t){0};
                if (images[active].data) lv_image_cache_drop(&images[active]);
                detached = true;
            }
            if (flight_radar_release_idle()) {
                images[active] = (lv_image_dsc_t){0};
                observed = 0;
            }
        }
        return;
    }
    detached = false;
    if (!map) return;
    int64_t mono = esp_timer_get_time();
    if (online && !busy && mono >= next_us) {
        if (!requests) requests = xQueueCreate(1, sizeof job);
        if (!results) results = xQueueCreate(1, sizeof job);
        if (!running && requests && results)
            running = xTaskCreate(rain_worker, "rain", 12288, NULL, 2, NULL) == pdPASS;
        job = (rain_job){.map = *map, .generation = generation};
        busy = running && xQueueSend(requests, &job, 0) == pdTRUE;
        next_us = mono + (busy ? 1000000 : 60000000);
        if (!busy) failed = true;
    }
    if (published.latitude_e6 != map->latitude_e6 || published.longitude_e6 != map->longitude_e6 ||
        published.radius_tenths_nm != map->radius_tenths_nm ||
        observed <= 0 || observed > now || now - observed >= 1800) {
        view->rain_status = online && running && !failed ?
            "RainViewer.com | Loading precipitation" : "RainViewer.com | Precipitation unavailable";
        return;
    }
    time_t stamp = observed;
    struct tm utc;
    if (!gmtime_r(&stamp, &utc)) return;
    snprintf(caption, sizeof caption,
             "RainViewer.com | Precipitation %02d:%02d UTC%s\nRegional radar. Blank areas may lack coverage.",
             utc.tm_hour, utc.tm_min, failed || !online || now - observed >= 900 ? " | STALE" : "");
    view->rain = &images[active];
    view->rain_status = caption;
}
