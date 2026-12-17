#include "rain_layer.h"
#include "flight_radar.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <stdio.h>
#include <time.h>

typedef struct {
    flight_map map; /* home viewport, or the follow anchor's (flight_map_offset) */
    uint32_t generation;
    bool ready, failed, building;
    flight_map building_map; /* viewport part-way through its downloads */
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
        job.building = flight_radar_building(&job.building_map);
        xQueueSend(results, &job, portMAX_DELAY);
    }
}

void rain_layer_update(flight_ui_view *view, const flight_ui *ui, bool enabled,
                       const flight_map *map, uint32_t generation, int64_t now, bool online)
{
    static bool busy, running, failed, detached;
    static int64_t observed, next_us;
    static flight_map published;
    static uint32_t published_generation;
    static float published_east, published_north, anchor_east, anchor_north;
    static unsigned active;
    static lv_image_dsc_t images[2];
    static bool building;
    static flight_map building_map;
    static uint32_t building_generation;
    static char caption[160];
    /* Follow mode: fetch around the view centre (home otherwise). The published
     * frame stays on screen at its own anchor until the recentred one is ready;
     * flight_radar keeps front/back buffers, so this adds no memory. */
    float view_east = 0, view_north = 0;
    if (ui) flight_ui_get_view_target(ui, &view_east, &view_north); /* where the view settles */
    const bool following = view && view->follow && *view->follow;
    static int64_t anchored_us;
    const int64_t anchor_mono = esp_timer_get_time();
    const bool exact = anchor_mono - anchored_us >= FLIGHT_LAYER_EXACT_S * INT64_C(1000000);
    if (flight_layer_anchor_update(following && map, view_east, view_north,
                                   FLIGHT_LAYER_RECENTER_RADII, exact, &anchor_east, &anchor_north))
        anchored_us = anchor_mono;
    flight_map wanted;
    float wanted_east, wanted_north;
    bool have_wanted = map && flight_map_offset(map, anchor_east, anchor_north, &wanted,
                                                &wanted_east, &wanted_north);
    if (map && !have_wanted) {
        anchor_east = anchor_north = 0;
        have_wanted = flight_map_offset(map, 0, 0, &wanted, &wanted_east, &wanted_north);
    }
    rain_job job;
    if (busy && xQueueReceive(results, &job, 0) == pdTRUE) {
        busy = false;
        building = job.building;
        building_map = job.building_map;
        building_generation = job.generation;
        float east = 0, north = 0;
        if (map && generation == job.generation && map->radius_tenths_nm == job.map.radius_tenths_nm &&
            flight_map_anchor_of(map, &job.map, &east, &north)) {
            failed = job.failed;
            int64_t stamp = 0;
            const uint8_t *pixels = enabled && job.ready ? flight_radar_publish(&job.map, &stamp) : NULL;
            if (pixels) {
                observed = stamp;
                published = job.map;
                published_generation = generation;
                published_east = east;
                published_north = north;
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
        /* Finish a part-downloaded composite for its own anchor before moving on:
         * flight_radar discards it if the requested viewport changes. */
        float be, bn;
        const bool finish = building && building_generation == generation &&
                            flight_map_anchor_of(map, &building_map, &be, &bn);
        job = (rain_job){.map = finish ? building_map : have_wanted ? wanted : *map,
                         .generation = generation};
        busy = running && xQueueSend(requests, &job, 0) == pdTRUE;
        next_us = mono + (busy ? 1000000 : 60000000);
        if (!busy) failed = true;
    }
    /* Any frame of the current home and range is placeable at its own anchor. */
    float east = 0, north = 0;
    if (published_generation != generation || !flight_map_anchor_of(map, &published, &east, &north) ||
        observed <= 0 || observed > now || now - observed >= 1800) {
        view->rain_status = online && running && !failed ?
            "RainViewer.com | Loading precipitation" : "RainViewer.com | Precipitation unavailable";
        return;
    }
    time_t stamp = observed;
    struct tm utc;
    if (!gmtime_r(&stamp, &utc)) return;
    snprintf(caption, sizeof caption,
             "RainViewer.com | Radar %02d:%02d UTC%s | Blank may mean no coverage",
             utc.tm_hour, utc.tm_min, failed || !online || now - observed >= 900 ? " | STALE" : "");
    view->rain = &images[active];
    view->rain_anchor_east = published_east;
    view->rain_anchor_north = published_north;
    view->rain_status = caption;
}
