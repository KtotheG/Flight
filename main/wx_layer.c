#include "wx_layer.h"
#include "flight_wxlayer.h"
#include "network.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define WX_VECTOR_MASK (FLIGHT_WX_LAYER_WIND | FLIGHT_WX_LAYER_CLOUD | FLIGHT_WX_LAYER_PRECIP | \
                        FLIGHT_WX_LAYER_TEMP | FLIGHT_WX_LAYER_CATEGORY)
#define WX_GRID_MASK (FLIGHT_WX_LAYER_WIND | FLIGHT_WX_LAYER_CLOUD | FLIGHT_WX_LAYER_PRECIP | \
                      FLIGHT_WX_LAYER_TEMP)
#define GRID_REFRESH_S 900
#define METAR_REFRESH_S 300
#define RETRY_S 120
#define STALE_S 3600
#define URL_SIZE 2560 /* 104-point Open-Meteo URL is about 2.1 KB */
/* Follow-mode recentre of the 104-point grid at most every 2 minutes, keeping
 * Open-Meteo use well inside its free per-hour budget; the grid's one-screen
 * margin keeps the view covered meanwhile. */
#define RECENTER_S 120

typedef struct {
    flight_map map; /* home viewport, or the follow anchor's (flight_map_offset) */
    uint32_t generation;
    bool grid, metar;
} wx_job;

typedef struct {
    flight_map map;
    uint32_t generation;
    bool grid_requested, metar_requested;
    bool grid_ok, metar_ok;
    flight_wx_grid grid;
    flight_wx_stations stations;
} wx_result;

static QueueHandle_t requests, results;

static bool same_map(const flight_map *a, const flight_map *b)
{
    return a->latitude_e6 == b->latitude_e6 && a->longitude_e6 == b->longitude_e6 &&
           a->radius_tenths_nm == b->radius_tenths_nm;
}

static bool fetch(const char *url, char **body, size_t *length)
{
    const int status = flight_https_text(url, NULL, body, length);
    if (status == 204) return true; /* empty body allowed for METAR */
    return status == 200 && *body && *length;
}

/* Worker: at most two HTTPS exchanges per job, never touches LVGL. */
static void wx_worker(void *context)
{
    (void)context;
    wx_job job;
    static wx_result result;
    for (;;) {
        if (xQueueReceive(requests, &job, portMAX_DELAY) != pdTRUE) continue;
        memset(&result, 0, sizeof result);
        result.map = job.map;
        result.generation = job.generation;
        result.grid_requested = job.grid;
        result.metar_requested = job.metar;
        char *url = malloc(URL_SIZE);
        char *body = NULL;
        size_t length = 0;
        const int64_t now = time(NULL);
        if (url && job.grid && flight_wx_grid_url(&job.map, url, URL_SIZE) && fetch(url, &body, &length))
            result.grid_ok = body && flight_wx_parse_grid(&job.map, body, length, now, &result.grid);
        free(body);
        body = NULL;
        length = 0;
        if (url && job.metar && flight_wx_metar_url(&job.map, url, URL_SIZE) && fetch(url, &body, &length))
            result.metar_ok = flight_wx_parse_metar(&job.map, body, length, now, &result.stations);
        free(body);
        free(url);
        xQueueSend(results, &result, portMAX_DELAY);
    }
}

static void to_ui_cells(const flight_wx_grid *grid, flight_ui_wx_cell *out, size_t *count)
{
    size_t n = grid->cell_count > FLIGHT_UI_WX_CELLS ? FLIGHT_UI_WX_CELLS : grid->cell_count;
    for (size_t i = 0; i < n; ++i) {
        const flight_wx_cell *c = &grid->cells[i];
        out[i] = (flight_ui_wx_cell){
            .east = c->east, .north = c->north, .temp_f = c->temp_f, .wind_kt = c->wind_kt,
            .wind_from_deg = c->wind_from_deg, .cloud_pct = c->cloud_pct, .precip_mm = c->precip_mm,
            .temp_valid = c->temp_valid, .wind_valid = c->wind_valid, .cloud_valid = c->cloud_valid,
            .precip_valid = c->precip_valid};
    }
    *count = n;
}

static uint8_t ui_category(flight_wx_category c)
{
    switch (c) {
    case FLIGHT_WX_CAT_VFR: return 1;
    case FLIGHT_WX_CAT_MVFR: return 2;
    case FLIGHT_WX_CAT_IFR: return 3;
    case FLIGHT_WX_CAT_LIFR: return 4;
    default: return 0;
    }
}

/* Samples are parsed relative to the fetched viewport; store them home-relative. */
static void shift_samples(flight_wx_grid *grid, flight_wx_stations *stations, float east, float north)
{
    for (size_t i = 0; grid && i < grid->cell_count; ++i) {
        grid->cells[i].east += east;
        grid->cells[i].north += north;
    }
    for (size_t i = 0; stations && i < stations->count; ++i) {
        stations->airports[i].east += east;
        stations->airports[i].north += north;
    }
}

/* Same home and range as the current viewport: the samples can be placed. */
static bool usable(bool have, const flight_map *fetched, uint32_t fetched_generation,
                   const flight_map *map, uint32_t generation)
{
    float east, north;
    return have && map && fetched_generation == generation &&
           flight_map_anchor_of(map, fetched, &east, &north);
}

void wx_layer_update(flight_ui *ui, const flight_map *map, uint32_t generation, int64_t now,
                     bool online, bool following)
{
    static bool busy, running;
    static flight_wx_grid grid;
    static flight_wx_stations stations;
    static flight_map grid_map, station_map;
    static bool have_grid, have_stations;
    static int64_t grid_next, metar_next, grid_fail_until, metar_fail_until;
    static uint32_t grid_generation, station_generation;
    static bool grid_failed, metar_failed;
    static char status[160];
    static float anchor_east, anchor_north;
    static int64_t grid_recenter_at, metar_recenter_at;
    wx_result result;
    const unsigned layers = flight_ui_wx_layers(ui);
    const int64_t mono = esp_timer_get_time() / 1000000;
    float view_east = 0, view_north = 0;
    flight_ui_get_view_target(ui, &view_east, &view_north); /* where the view settles */
    /* The one-screen sample margin covers the drift; no exact recentres. */
    flight_layer_anchor_update(following && map, view_east, view_north, FLIGHT_WX_RECENTER_RADII,
                               false, &anchor_east, &anchor_north);
    flight_map wanted;
    float wanted_east, wanted_north;
    bool have_wanted = map && flight_map_offset(map, anchor_east, anchor_north, &wanted,
                                                &wanted_east, &wanted_north);
    if (map && !have_wanted) {
        anchor_east = anchor_north = 0;
        have_wanted = flight_map_offset(map, 0, 0, &wanted, &wanted_east, &wanted_north);
    }

    if (busy && xQueueReceive(results, &result, 0) == pdTRUE) {
        busy = false;
        float east = 0, north = 0;
        if (map && result.generation == generation && flight_map_anchor_of(map, &result.map, &east, &north)) {
            shift_samples(&result.grid, &result.stations, east, north);
            if (result.grid_requested && result.grid_ok) {
                grid = result.grid;
                grid_map = result.map;
                grid_generation = generation;
                have_grid = true;
                grid_failed = false;
                grid_next = mono + GRID_REFRESH_S;
            } else if (result.grid_requested) {
                grid_failed = true;
                grid_fail_until = mono + RETRY_S;
            }
            if (result.metar_requested && result.metar_ok) {
                stations = result.stations;
                station_map = result.map;
                station_generation = generation;
                have_stations = true;
                metar_failed = false;
                metar_next = mono + METAR_REFRESH_S;
            } else if (result.metar_requested) {
                metar_failed = true;
                metar_fail_until = mono + RETRY_S;
            }
        }
    }

    /* "current": placeable (same home and range, any anchor). "here": fetched for
     * the wanted anchor. A placeable grid for another anchor stays on screen and
     * is recentred at most every RECENTER_S. */
    const bool grid_current = usable(have_grid, &grid_map, grid_generation, map, generation);
    const bool stations_current = usable(have_stations, &station_map, station_generation, map, generation);
    const bool grid_here = grid_current && have_wanted && same_map(&grid_map, &wanted);
    const bool stations_here = stations_current && have_wanted && same_map(&station_map, &wanted);
    if (map && have_wanted && online && !busy && (layers & WX_VECTOR_MASK)) {
        const bool want_grid = (layers & WX_GRID_MASK) && mono >= grid_fail_until &&
                               (!grid_current || mono >= grid_next ||
                                (!grid_here && mono >= grid_recenter_at));
        const bool want_metar = (layers & FLIGHT_WX_LAYER_CATEGORY) && mono >= metar_fail_until &&
                                (!stations_current || mono >= metar_next ||
                                 (!stations_here && mono >= metar_recenter_at));
        if (want_grid || want_metar) {
            if (want_grid) grid_recenter_at = mono + RECENTER_S;
            if (want_metar) metar_recenter_at = mono + RECENTER_S;
            if (!requests) requests = xQueueCreate(1, sizeof(wx_job));
            if (!results) results = xQueueCreate(1, sizeof(wx_result));
            if (!running && requests && results)
                running = xTaskCreate(wx_worker, "wx_layers", 12288, NULL, 2, NULL) == pdPASS;
            wx_job job = {.map = wanted, .generation = generation, .grid = want_grid, .metar = want_metar};
            busy = running && xQueueSend(requests, &job, 0) == pdTRUE;
        }
    }

    if (layers & WX_VECTOR_MASK) {
        static flight_ui_wx_cell cells[FLIGHT_UI_WX_CELLS];
        size_t count = 0;
        if (grid_current) to_ui_cells(&grid, cells, &count);
        flight_ui_set_wx_grid(ui, cells, grid_current ? count : 0);
        static flight_ui_wx_airport airports[FLIGHT_UI_WX_AIRPORTS];
        size_t n = 0;
        if (stations_current) {
            for (size_t i = 0; i < stations.count && n < FLIGHT_UI_WX_AIRPORTS; ++i) {
                airports[n].east = stations.airports[i].east;
                airports[n].north = stations.airports[i].north;
                airports[n].category = ui_category(stations.airports[i].category);
                snprintf(airports[n].id, sizeof airports[n].id, "%s", stations.airports[i].id);
                ++n;
            }
        }
        flight_ui_set_wx_airports(ui, airports, n);
        /* Stale when old, when the last refresh failed, or while offline. */
        /* Only enabled sources contribute to the STALE warning. */
        const bool grid_stale = (layers & WX_GRID_MASK) && grid_current && (grid_failed || !online ||
                                (now > grid.fetched && now - grid.fetched > STALE_S));
        const bool metar_stale = (layers & FLIGHT_WX_LAYER_CATEGORY) && stations_current &&
                                 (metar_failed || !online ||
                                  (now > stations.fetched && now - stations.fetched > STALE_S));
        snprintf(status, sizeof status, "%s%s%s%s",
                 (layers & WX_GRID_MASK) ? (grid_current ? "Open-Meteo.com" : "Open-Meteo loading/unavailable") : "",
                 (layers & WX_GRID_MASK) && (layers & FLIGHT_WX_LAYER_CATEGORY) ? " | " : "",
                 (layers & FLIGHT_WX_LAYER_CATEGORY)
                     ? (stations_current ? "aviationweather.gov METAR" : "METAR loading/unavailable") : "",
                 (grid_stale || metar_stale) ? " | STALE" : "");
        flight_ui_set_wx_status(ui, status);
    } else {
        flight_ui_set_wx_status(ui, NULL);
    }
}
