#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "core_location_nvs.h"
#include "core_solar.h"
#include "esp_log.h"
#include "esp_timer.h"
#ifdef FLIGHT_COMPANION_TRIAL
#include "esp_hosted.h"
#include "esp_system.h"
#include "esp_attr.h"
#include "flight_companion.h"
#endif
#include "flight_data.h"
#include "flight_feed.h"
#include "flight_map.h"
#include "rain_layer.h"
#include "flight_cache.h"
#include "flight_ui.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "network.h"
#include "phone.h"
#include "nvs_flash.h"

#include <errno.h>
#include <stdatomic.h>
#include <inttypes.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifdef FLIGHT_FRAME_TRIAL
#include <sys/time.h>
#include "cJSON.h"
#include "esp_heap_caps.h"

/* Trial only. Keep short-lived public JSON trees out of the internal
 * allocator used for TLS. Install once before starting application tasks. */
static void *trial_json_alloc(size_t bytes)
{
    return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}
#endif
#include <unistd.h>

_Static_assert(FLIGHT_MAP_WIDTH == FLIGHT_UI_WIDTH && FLIGHT_MAP_HEIGHT == FLIGHT_UI_HEIGHT,
               "Map imagery and the display must have the same dimensions");
_Static_assert(BSP_LCD_H_RES == FLIGHT_UI_WIDTH && BSP_LCD_V_RES == FLIGHT_UI_HEIGHT,
               "Wrong display BSP");
_Static_assert(FLIGHT_AIRCRAFT_LIMIT == FLIGHT_UI_TRACKS,
               "Aircraft cap and marker cap differ");
_Static_assert(FLIGHT_FEED_MIN_TRUSTED_UTC == CORE_SOLAR_MIN_SYNCED_UTC,
               "Quota import and the solar clock gate must share one trusted epoch");

#define CACHE_DIR BSP_SD_MOUNT_POINT "/flight"
#define IMG_RETRY_INTERVAL 300

typedef struct {
    flight_ui_action action;
    unsigned value;
    char text[33];
    char second[64];
} command;

static core_loc_t home;
static core_loc_nvs_t storage;
static flight_ui *ui;
static QueueHandle_t commands;
static nvs_handle_t settings;
static bool settings_open;
/* Tenths of an NM; values remain exact in the UI, cache key, and map bounds. */
static unsigned range_tenths_nm = 250;
static unsigned theme;
static unsigned ring_color = FLIGHT_RING_WHITE;
static bool photo;
static bool sd_ready;
static atomic_bool wifi_ready;
static char station[5];
static char nearest[5];
static char favorites[3][5];
static int64_t next_nearest, phone_expires;
static char phone_url[64];
static char selected[7];
static flight_report_type weather_type;
static flight_weather reports[FLIGHT_REPORT_TYPES];
static char catalog_station[5];
static flight_report_type catalog_type = FLIGHT_REPORT_TYPES;
static int64_t next_weather[FLIGHT_REPORT_TYPES], next_map;
static int64_t next_catalog, catalog_expires, relay_backoff;
static SemaphoreHandle_t traffic_lock;
static flight_traffic traffic_published;
static uint32_t traffic_published_generation;
static unsigned traffic_published_range;
static flight_feed_fix traffic_fix;
static unsigned traffic_selection_tenths_nm; /* Protected by traffic_lock. */
static flight_feed_quota traffic_quota;
static bool traffic_quota_ready;
static bool traffic_expedite_pending;
static char image_sources[2][128];
static char notice[64];
static const char *const report_names[] = {"METAR", "TAF", "ATIS", "ASOS", "AWOS"};

static lv_obj_t *dialog, *first_field, *second_field, *dialog_status;
static flight_ui_action dialog_action;

static bool send_command(const command *value)
{
    return xQueueSend(commands, value, 0) == pdTRUE;
}

static void close_dialog(lv_event_t *event)
{
    (void)event;
    lv_obj_delete(dialog);
    dialog = NULL;
}

static void save_dialog(lv_event_t *event)
{
    command value = {.action = dialog_action};
    const char *first = lv_textarea_get_text(first_field);
    const char *second = lv_textarea_get_text(second_field);
    if (dialog_action == FLIGHT_UI_RELOCATE) {
        char *end_a, *end_b;
        double lat = strtod(first, &end_a), lon = strtod(second, &end_b);
        if (end_a == first || end_b == second || *end_a || *end_b ||
            !core_geo_valid((core_geo_t){lat, lon})) {
            lv_label_set_text(dialog_status, "Enter valid decimal coordinates.");
            return;
        }
    } else {
        size_t length = strlen(second);
        if (!*first || (length > 0 && length < 8)) {
            lv_label_set_text(dialog_status, "Enter an SSID and a Wi-Fi password of at least 8 characters.");
            return;
        }
    }
    snprintf(value.text, sizeof value.text, "%s", first);
    snprintf(value.second, sizeof value.second, "%s", second);
    if (!send_command(&value)) {
        lv_label_set_text(dialog_status, "Busy. Try again.");
        return;
    }
    close_dialog(event);
}

static void focus_keyboard(lv_event_t *event)
{
    lv_keyboard_set_textarea(lv_event_get_user_data(event), lv_event_get_target(event));
}

static lv_obj_t *input_field(int x, const char *placeholder, unsigned maximum)
{
    lv_obj_t *input = lv_textarea_create(dialog);
    lv_obj_set_pos(input, x, 66);
    lv_obj_set_size(input, 290, 42);
    lv_textarea_set_one_line(input, true);
    lv_textarea_set_placeholder_text(input, placeholder);
    lv_textarea_set_max_length(input, maximum);
    return input;
}

static void dialog_button(int x, const char *title, lv_event_cb_t callback)
{
    lv_obj_t *button = lv_button_create(dialog);
    lv_obj_set_pos(button, x, 132);
    lv_obj_set_size(button, 180, 44);
    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, title);
    lv_obj_center(label);
    lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, NULL);
}

static void show_dialog(flight_ui_action action)
{
    if (dialog) return;
    bool location = action == FLIGHT_UI_RELOCATE;
    dialog_action = action;
    dialog = lv_obj_create(lv_layer_top());
    lv_obj_set_size(dialog, 640, 440);
    lv_obj_center(dialog);
    lv_obj_remove_flag(dialog, LV_OBJ_FLAG_SCROLLABLE);
    dialog_status = lv_label_create(dialog);
    lv_obj_set_width(dialog_status, 595);
    lv_label_set_text(dialog_status, location ? "Set home using decimal coordinates from your map app."
                                            : "Connect to a 2.4 GHz Wi-Fi network.");
    first_field = input_field(0, location ? "Latitude" : "Network name", 32);
    second_field = input_field(304, location ? "Longitude" : "Password", 63);
    if (!location) lv_textarea_set_password_mode(second_field, true);
    if (location) {
        lv_textarea_set_accepted_chars(first_field, "-0123456789.");
        lv_textarea_set_accepted_chars(second_field, "-0123456789.");
    }
    dialog_button(0, "Cancel", close_dialog);
    dialog_button(410, location ? "Confirm home" : "Connect", save_dialog);
    lv_obj_t *keyboard = lv_keyboard_create(dialog);
    lv_obj_set_size(keyboard, 595, 218);
    lv_obj_align(keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_mode(keyboard, location ? LV_KEYBOARD_MODE_NUMBER : LV_KEYBOARD_MODE_TEXT_LOWER);
    lv_keyboard_set_textarea(keyboard, first_field);
    lv_obj_add_event_cb(first_field, focus_keyboard, LV_EVENT_CLICKED, keyboard);
    lv_obj_add_event_cb(second_field, focus_keyboard, LV_EVENT_CLICKED, keyboard);
    lv_obj_add_event_cb(keyboard, save_dialog, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(keyboard, close_dialog, LV_EVENT_CANCEL, NULL);
}

static void ui_action(flight_ui_action action, unsigned value, const char *text, void *context)
{
    (void)context;
    if (action == FLIGHT_UI_RELOCATE || action == FLIGHT_UI_WIFI) {
        show_dialog(action);
        return;
    }
    command cmd = {.action = action, .value = value};
    if (text) snprintf(cmd.text, sizeof cmd.text, "%s", text);
    send_command(&cmd);
}

static bool phone_submit(flight_ui_action action, unsigned value, const char *text)
{
    command cmd = {.action = action, .value = value};
    if (text) snprintf(cmd.text, sizeof cmd.text, "%s", text);
    return send_command(&cmd);
}

static void save_settings(void)
{
    if (!settings_open ||
        nvs_set_u16(settings, "range_t10", range_tenths_nm) != ESP_OK ||
        nvs_set_u8(settings, "theme", theme) != ESP_OK ||
        nvs_set_u8(settings, "ring_color", ring_color) != ESP_OK ||
        nvs_set_u8(settings, "photo", photo) != ESP_OK ||
        nvs_set_str(settings, "station", station) != ESP_OK ||
        nvs_set_blob(settings, "favorites", favorites, sizeof favorites) != ESP_OK ||
        nvs_commit(settings) != ESP_OK)
        snprintf(notice, sizeof notice, "Settings could not be saved");
}

static void handle_command(const command *cmd)
{
    switch (cmd->action) {
    case FLIGHT_UI_RANGE:
        range_tenths_nm = cmd->value;
        next_map = 0;
        traffic_expedite_pending = true;
        save_settings();
        break;
    case FLIGHT_UI_MODE:
        photo = cmd->value;
        save_settings();
        break;
    case FLIGHT_UI_THEME:
        theme = cmd->value;
        save_settings();
        break;
    case FLIGHT_UI_RING_COLOR:
        if (cmd->value < FLIGHT_RING_COLOR_COUNT) {
            ring_color = cmd->value;
            save_settings();
        }
        break;
    case FLIGHT_UI_WEATHER:
        if (cmd->value < FLIGHT_REPORT_TYPES) weather_type = cmd->value;
        break;
    case FLIGHT_UI_STATION:
        if (flight_icao_parse(cmd->text, station)) {
            size_t index = 0;
            while (index < 2 && memcmp(favorites[index], station, sizeof station) != 0) ++index;
            memmove(favorites + 1, favorites, index * sizeof favorites[0]);
            memcpy(favorites[0], station, sizeof station);
            save_settings();
        }
        break;
    case FLIGHT_UI_FAVORITE: {
        size_t index = 0;
        while (index < 3 && memcmp(station, favorites[index], sizeof station) != 0) ++index;
        if (!station[0]) memcpy(station, favorites[0], sizeof station);
        else if (index + 1 < 3 && favorites[index + 1][0])
            memcpy(station, favorites[index + 1], sizeof station);
        else station[0] = 0;
        save_settings();
        break;
    }
    case FLIGHT_UI_PHONE:
        if (phone_expires) {
            flight_phone_stop();
            phone_expires = 0;
        } else if (flight_wifi_online() && flight_phone_start(phone_submit, phone_url, sizeof phone_url)) {
            phone_expires = esp_timer_get_time() / 1000000 + 300;
        } else {
            snprintf(notice, sizeof notice, "Phone controls require Wi-Fi");
        }
        break;
    case FLIGHT_UI_TRACK:
        if (strlen(cmd->text) == 6) memcpy(selected, cmd->text, sizeof selected);
        break;
    case FLIGHT_UI_RELOCATE: {
        core_fix_t fix = {.pos = {strtod(cmd->text, NULL), strtod(cmd->second, NULL)},
                          .confirmed = true};
        core_fix_result_t result = home.have_home ? core_loc_relocate_explicit(&home, fix)
                                                  : core_loc_setup(&home, fix);
        if (result == CORE_FIX_SETUP_DONE || result == CORE_FIX_RELOCATED) {
            next_map = next_nearest = 0;
            nearest[0] = 0;
            traffic_expedite_pending = true;
        }
        if (home.needs_reload) core_loc_reload(&home);
        snprintf(notice, sizeof notice, "Home: %s", core_fix_result_name(result));
        break;
    }
    case FLIGHT_UI_WIFI: {
        esp_err_t err = atomic_load(&wifi_ready) ? flight_wifi_connect(cmd->text, cmd->second) : ESP_FAIL;
        snprintf(notice, sizeof notice, "%s",
                 err == ESP_OK ? "Connecting to Wi-Fi" : "Wi-Fi setup failed");
        break;
    }
    }
}

#ifdef FLIGHT_FRAME_TRIAL
/* Only the display thread and callers holding the display lock touch this. */
static struct {
    int64_t source_ms, previous_ms, retrieved_ms;
    unsigned sequence;
    bool drawn, flushed;
    char identity[7];
} frame;
static int64_t received_ms, published_ms;
static unsigned published_sequence, trial_request;
static bool rain_drawn, rain_flushed;
static void rain_draw_complete(lv_event_t *e)
{
    (void)e;
    rain_drawn = true;
}

static int64_t utc_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

static void marker_drawn(lv_event_t *e)
{
    if (lv_event_get_target(e) == flight_ui_trial_marker(ui, 0))
        frame.drawn = true;
}

static void frame_flushed(lv_event_t *e)
{
    if (rain_drawn && !rain_flushed && lv_display_flush_is_last(lv_event_get_target(e))) {
        ESP_LOGI("trial", "RAIN_FLUSH");
        rain_flushed = true;
    }
    if (!frame.drawn || frame.flushed || !frame.sequence ||
        !lv_display_flush_is_last(lv_event_get_target(e))) return;
    frame.flushed = true;
    const int64_t finish = utc_ms();
    ESP_LOGI("trial", "FRAME seq=%u utc=%" PRId64 " age_ms=%" PRId64
             " receipt_to_flush_ms=%" PRId64 " source_delta_ms=%" PRId64,
             frame.sequence, finish, frame.source_ms ? finish - frame.source_ms : -1,
             finish - frame.retrieved_ms,
             frame.previous_ms && frame.source_ms ? frame.source_ms - frame.previous_ms : -1);
}
#endif

static int device_http(const flight_http_request *request, flight_http_response *response, void *context)
{
    flight_http_result info = {.retry_after_s = -1};
    char *body = NULL;
    size_t length = 0;
    int status;
    int64_t started = esp_timer_get_time();
    (void)context;
#ifdef FLIGHT_FRAME_TRIAL
    ESP_LOGI("trial", "BEGIN req=%u", ++trial_request);
#endif
    status = flight_https_exchange(request->url, NULL, request->timeout_ms, &body, &length, &info);
#ifdef FLIGHT_FRAME_TRIAL
    received_ms = utc_ms();
    ESP_LOGI("trial", "FETCH req=%u status=%d utc=%" PRId64 " elapsed_ms=%" PRId64,
             trial_request, status, received_ms, (esp_timer_get_time() - started) / 1000);
#endif
    response->status = status;
    response->timed_out = info.timed_out;
    response->retry_after_s = info.retry_after_s;
    response->body = body;
    response->length = length;
    response->owns_body = body != NULL;
    response->elapsed_ms = (esp_timer_get_time() - started) / 1000;
    if (response->elapsed_ms < 0) response->elapsed_ms = 0;
    response->completed_unix_s = time(NULL);
    return 0;
}

static bool commit_aircraft_quota(const flight_feed_quota *blob, void *context)
{
    (void)context;
    if (!settings_open || !blob) return false;
    if (nvs_set_blob(settings, "ac_quota", blob, sizeof *blob) != ESP_OK) return false;
    if (nvs_commit(settings) != ESP_OK) return false;
    if (traffic_lock && xSemaphoreTake(traffic_lock, pdMS_TO_TICKS(50)) == pdTRUE) {
        traffic_quota = *blob;
        xSemaphoreGive(traffic_lock);
    }
    return true;
}

/* Blocking HTTPS stays on this task. The UI task only copies the snapshot. */
static void traffic_task(void *arg)
{
    flight_feed feed;
    static flight_traffic parsed;
    uint32_t seen_generation = 0;
    unsigned seen_range = 0;
    bool quota_loaded = false;
    (void)arg;
    flight_feed_init(&feed);
    flight_feed_seed(&feed, (uint32_t)esp_timer_get_time() | 1u);
    for (;;) {
        int64_t mono_ms = esp_timer_get_time() / 1000;
        int64_t now = time(NULL);
        flight_feed_fix req;
        flight_feed_plan plan;
        flight_feed_class result;
        bool expedite;
        if (traffic_quota_ready && !quota_loaded) {
            flight_feed_quota_result imported = FLIGHT_FEED_QUOTA_UNSYNCED;
            if (traffic_lock && xSemaphoreTake(traffic_lock, pdMS_TO_TICKS(50)) == pdTRUE) {
                imported = flight_feed_import_quota(&feed, &traffic_quota, now, mono_ms);
                xSemaphoreGive(traffic_lock);
            }
            if (imported == FLIGHT_FEED_QUOTA_UNSYNCED) {
                vTaskDelay(pdMS_TO_TICKS(200));
                continue;
            }
            quota_loaded = true;
        }
        if (!traffic_lock || xSemaphoreTake(traffic_lock, pdMS_TO_TICKS(50)) != pdTRUE) {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        req = traffic_fix;
        unsigned selection = traffic_selection_tenths_nm;
        expedite = req.expedite;
        if (expedite) traffic_fix.expedite = false;
        xSemaphoreGive(traffic_lock);
        if (!req.located || !req.online) {
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }
        if (expedite || req.generation != seen_generation || selection != seen_range)
            flight_feed_expedite(&feed);
        seen_generation = req.generation;
        seen_range = selection;
        result = flight_feed_poll_committed(&feed, mono_ms, now, req.lat_e6 / 1e6, req.lon_e6 / 1e6,
                                            req.range_nm, device_http, NULL, commit_aircraft_quota, NULL,
                                            &plan, &parsed);
        if (result == FLIGHT_FEED_WAIT || result == FLIGHT_FEED_COMMIT_FAILED) {
            int64_t wait_ms = plan.ready_at_ms - mono_ms;
            if (wait_ms < 100) wait_ms = 100;
            if (wait_ms > 400) wait_ms = 400;
            vTaskDelay(pdMS_TO_TICKS((int)wait_ms));
            continue;
        }
        if (xSemaphoreTake(traffic_lock, pdMS_TO_TICKS(50)) == pdTRUE) {
            flight_feed_fix current = traffic_fix;
            /* Identity, not a second read of the separate fields, decides publication. */
            if (result == FLIGHT_FEED_OK && selection == traffic_selection_tenths_nm && flight_feed_fix_same(&req, &current)) {
                if (traffic_published_generation == req.generation && traffic_published_range == selection)
                    flight_traffic_age_replay(&parsed, &traffic_published);
                flight_traffic_expire(&parsed, time(NULL), FLIGHT_POSITION_STALE_S);
                traffic_published = parsed;
#ifdef FLIGHT_FRAME_TRIAL
                published_ms = received_ms;
                ++published_sequence;
                ESP_LOGI("trial", "PUBLISH req=%u seq=%u provider_ms=%" PRId64
                         " position_ms=%" PRId64 " feed=%d",
                         trial_request, published_sequence, parsed.provider_now_ms,
                         parsed.count ? parsed.aircraft[0].position_time_ms : (int64_t)0,
                         (int)plan.provider);
#endif
                traffic_published.refresh_failed = false;
                traffic_published_generation = req.generation;
                traffic_published_range = selection;
            } else if (result != FLIGHT_FEED_OK) {
                traffic_published.refresh_failed = true;
                ESP_LOGW("flight", "aircraft provider %s failed http=%d class=%d",
                         flight_provider_name(plan.provider), feed.last_status, (int)result);
            }
            xSemaphoreGive(traffic_lock);
        }
    }
}

static void refresh_nearest(core_geo_t saved, int64_t monotonic, int64_t now)
{
    if (monotonic < next_nearest) return;
    next_nearest = monotonic + 900;
    double width = fmin(8.0, 1.25 / cos(saved.lat * 0.017453292519943295));
    char url[170];
    snprintf(url, sizeof url,
             "https://aviationweather.gov/api/data/metar?bbox=%.5f,%.5f,%.5f,%.5f&format=json",
             fmax(-90.0, saved.lat - 1.25), fmax(-180.0, saved.lon - width),
             fmin(90.0, saved.lat + 1.25), fmin(180.0, saved.lon + width));
    char *body;
    size_t length;
    int status = flight_https_text(url, NULL, &body, &length);
    if (status == 200 && flight_weather_nearest(body, length, saved.lat, saved.lon, now, nearest)) {
        if (!station[0] || strcmp(station, nearest) == 0)
            flight_weather_parse(&reports[0], FLIGHT_METAR, nearest, body, length, now);
    } else if (status == 200 || status == 204) {
        nearest[0] = 0;
    }
    free(body);
}

static void refresh_awc(flight_report_type index, const char *active_station,
                        int64_t monotonic, int64_t now)
{
    next_weather[index] = monotonic + FLIGHT_WX_INTERVAL_S;
    char url[96];
    snprintf(url, sizeof url, "https://aviationweather.gov/api/data/%s?ids=%s&format=json",
             index == 0 ? "metar" : "taf", active_station);
    char *body;
    size_t length;
    int status = flight_https_text(url, NULL, &body, &length);
    if (status == 429) next_weather[index] = monotonic + 900;
    if (status == 204) {
        flight_weather_parse(&reports[index], index, active_station, "[]", 2, now);
    } else if (status != 200 ||
               flight_weather_parse(&reports[index], index, active_station, body, length, now)
               == FLIGHT_PARSE_INVALID) {
        reports[index].refresh_failed = true;
    }
    free(body);
}

static int relay_request(const char *tool, const char *icao, int64_t monotonic,
                         char **body, size_t *length)
{
    char payload[192];
    snprintf(payload, sizeof payload,
             "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\","
             "\"params\":{\"name\":\"%s\",\"arguments\":{\"icao\":\"%s\"}}}", tool, icao);
    int status = flight_https_text("https://atisrelay.com/mcp", payload, body, length);
    if (status == 429) relay_backoff = monotonic + 3600;
    return status;
}

static void refresh_atis(const char *icao, int64_t monotonic, int64_t now)
{
    if (monotonic < relay_backoff) return;
    next_weather[FLIGHT_ATIS] = monotonic + FLIGHT_ATIS_INTERVAL_S;
    char *body;
    size_t length;
    int status = relay_request("get_datis", icao, monotonic, &body, &length);
    flight_weather *report = &reports[FLIGHT_ATIS];
    if (status != 200 || flight_atis_parse(report, icao, body, length, now) == FLIGHT_PARSE_INVALID)
        report->refresh_failed = true;
    free(body);
}

static void refresh_surface(flight_report_type type, const char *icao,
                            int64_t monotonic, int64_t now)
{
    if (icao[0] != 'K') return;
    if ((strcmp(catalog_station, icao) != 0 || monotonic >= catalog_expires) &&
        monotonic >= next_catalog && monotonic >= relay_backoff) {
        next_catalog = monotonic + 3600;
        char *body;
        size_t length;
        int status = relay_request("get_awos", icao, monotonic, &body, &length);
        if (status == 200) {
            catalog_type = flight_surface_catalog(icao, body, length);
            memcpy(catalog_station, icao, sizeof catalog_station);
            catalog_expires = monotonic + 7 * 86400;
        }
        free(body);
    }
    if (catalog_type != type || strcmp(catalog_station, icao) != 0 ||
        monotonic >= catalog_expires) return;

    next_weather[type] = monotonic + FLIGHT_WX_INTERVAL_S;
    char url[240];
    snprintf(url, sizeof url,
             "https://mesonet.agron.iastate.edu/cgi-bin/request/asos.py?station=%s"
             "&data=metar&hours=1&tz=Etc%%2FUTC&format=onlycomma&latlon=no&elev=no"
             "&missing=empty&trace=empty&direct=no&report_type=1", icao + 1);
    char *body;
    size_t length;
    int status = flight_https_text(url, NULL, &body, &length);
    if (status == 429) next_weather[type] = monotonic + 1800;
    flight_weather *report = &reports[type];
    if (status != 200 ||
        flight_surface_parse(report, type, icao, body, length, now) == FLIGHT_PARSE_INVALID)
        report->refresh_failed = true;
    free(body);
}

static void refresh_weather(int64_t monotonic, int64_t now)
{
    const char *icao = station[0] ? station : nearest;
    if (!icao[0] || monotonic < next_weather[weather_type]) return;
    if (weather_type <= FLIGHT_TAF) refresh_awc(weather_type, icao, monotonic, now);
    else if (weather_type == FLIGHT_ATIS) refresh_atis(icao, monotonic, now);
    else refresh_surface(weather_type, icao, monotonic, now);
}

static void refresh_map(const flight_map *map, int64_t monotonic, bool can_download)
{
    if (!sd_ready) return;
    bool retry = false;
    for (unsigned i = 0; i < 2; ++i) {
        char key[64], url[512], path[112];
        /* Range and location changes clear both sources before refresh. */
        bool known = image_sources[i][0] != 0;
        image_sources[i][0] = 0;
        if (!flight_map_key(map, i, key, sizeof key) || !flight_map_url(map, i, url, sizeof url))
            continue;
        snprintf(path, sizeof path, "%s/%s", CACHE_DIR, key);
        /* FatFS accepts short filename aliases only unless LFN is enabled. */
        struct stat info;
        bool png = i == FLIGHT_NIGHT_LIGHTS;
        /* Avoid reopening unchanged images on every UI poll. */
        static off_t sizes[2];
        static time_t modified[2];
        bool present = stat(path, &info) == 0;
        if (!present && errno != ENOENT) continue;
        bool exists = known && present && sizes[i] == info.st_size &&
                      modified[i] == info.st_mtime;
        if (!exists && present) {
            flight_cache_status status = flight_cache_inspect(path, png);
            if (status == FLIGHT_CACHE_UNREADABLE) continue;
            exists = status == FLIGHT_CACHE_FRAMED;
            if (exists) {
                sizes[i] = info.st_size;
                modified[i] = info.st_mtime;
            }
        }
        if (!exists && can_download && monotonic >= next_map) {
            exists = flight_https_image(url, path, png);
            sizes[i] = -1;
            retry |= !exists;
        }
        if (exists) snprintf(image_sources[i], sizeof image_sources[i], "S:%s", path);
    }
    if (retry) next_map = monotonic + IMG_RETRY_INTERVAL;
}

static void draw(const flight_map *map, uint32_t generation, int64_t now)
{
    static flight_ui_track tracks[FLIGHT_UI_TRACKS];
    static char weather[FLIGHT_REPORT_CAPACITY + 240];
    static flight_traffic shown;
    static uint32_t shown_generation;
    static unsigned shown_range;
    static bool shown_valid;
#ifdef FLIGHT_FRAME_TRIAL
    static unsigned sequence;
    static int64_t receipt;
#endif
    char location[80], aircraft_status[352];
    char status[100];
    bool online = flight_wifi_online();
    if (map)
        snprintf(location, sizeof location, "Home %.5f, %.5f",
                 map->latitude_e6 / 1e6, map->longitude_e6 / 1e6);
    else
        snprintf(location, sizeof location, "Home: %s", core_boot_name(home.boot));
    if (phone_expires) snprintf(status, sizeof status, "%s", phone_url);
    else snprintf(status, sizeof status, "%s%s%s", online ? "Wi-Fi connected" : "Wi-Fi offline",
             notice[0] ? " | " : "", notice);

    unsigned count = 0;
    if (traffic_lock && xSemaphoreTake(traffic_lock, pdMS_TO_TICKS(20)) == pdTRUE) {
        shown = traffic_published;
#ifdef FLIGHT_FRAME_TRIAL
        sequence = published_sequence;
        receipt = published_ms;
#endif
        shown_generation = traffic_published_generation;
        shown_range = traffic_published_range;
        shown_valid = true;
        xSemaphoreGive(traffic_lock);
    }
    flight_traffic_expire(&shown, now, FLIGHT_POSITION_STALE_S);
    flight_availability traffic_state = flight_traffic_status(&shown, now);
    if (map && shown_valid && traffic_state != FLIGHT_UNAVAILABLE && shown_generation == generation) {
        double oldest = 0;
        const char *credit = flight_provider_credit_url(shown.provider);
        const char *provider = shown.provider[0] ? shown.provider : "aircraft feed";
        bool stale = traffic_state == FLIGHT_STALE || !online || shown_range != range_tenths_nm;
        for (size_t i = 0; i < shown.count; ++i) {
            double age = flight_aircraft_position_age_s(&shown, &shown.aircraft[i], now);
            if (age > oldest) oldest = age;
        }
        if (shown.count == 0)
            snprintf(aircraft_status, sizeof aircraft_status, "%s | no fresh positions%s\n%s",
                     provider, stale ? " | stale" : "", credit);
        else
            snprintf(aircraft_status, sizeof aircraft_status,
                     "%s | oldest position %" PRId64 "s%s%s\n%zu positions%s\n%s",
                     provider, (int64_t)ceil(oldest), stale ? " | stale" : "",
                     shown.truncated ? " | capped" : "", shown.count,
                     shown_range != range_tenths_nm ? " (previous range)" : "", credit);
        for (size_t i = 0; i < shown.count && count < FLIGHT_UI_TRACKS; ++i) {
            const flight_aircraft *a = &shown.aircraft[i];
            float east, north;
            if (!flight_map_project(map, a->latitude, a->longitude, &east, &north)) continue;
            tracks[count++] = (flight_ui_track){a->hex, a->callsign[0] ? a->callsign : a->hex, east, north};
            if (strcmp(selected, a->hex) == 0) {
                char detail[170];
                if (flight_aircraft_detail(detail, sizeof detail, &shown, a, now)) {
                    char summary[150];
                    snprintf(summary, sizeof summary, "%.149s", aircraft_status);
                    snprintf(aircraft_status, sizeof aircraft_status, "%s%s\n%s",
                             stale ? "Stale | " : "", detail, summary);
                }
            }
        }
    } else {
        snprintf(aircraft_status, sizeof aircraft_status, "Aircraft data unavailable");
    }

    const char *active_station = station[0] ? station : nearest;
    const flight_weather *r = &reports[weather_type];
    flight_availability weather_state = flight_weather_status(r, active_station, weather_type, now);
    const char *source = weather_type <= FLIGHT_TAF ? "AviationWeather.gov" :
                         weather_type == FLIGHT_ATIS ? "ATIS Relay / FAA SWIM" :
                         "IEM / NOAA MADIS HF, METAR encoding";
    if (weather_state != FLIGHT_UNAVAILABLE) {
        if (r->reported_at > 0 && now >= r->reported_at)
            snprintf(weather, sizeof weather, "%s %s | %s\n%s %" PRId64
                     " min ago%s%s\n\n%s", active_station, report_names[weather_type], source,
                     weather_type == FLIGHT_ATIS ? "Provider observed" : "Reported",
                     (now - r->reported_at) / 60,
                     weather_state == FLIGHT_STALE || !online ? " | stale" : "",
                     weather_type == FLIGHT_ATIS ? "\nNOT FOR OPERATIONAL USE" : "", r->text);
        else
            snprintf(weather, sizeof weather, "%s %s | %s\nAge unavailable | stale%s\n\n%s",
                     active_station, report_names[weather_type], source,
                     weather_type == FLIGHT_ATIS ? "\nNOT FOR OPERATIONAL USE" : "", r->text);
    } else {
        snprintf(weather, sizeof weather, "%s %s unavailable\n%s",
                 active_station[0] ? active_station : "Airport", report_names[weather_type], source);
    }

    if (nearest[0]) {
        size_t used = strlen(weather);
        snprintf(weather + used, sizeof weather - used, "\n\nNearest reporting airport: %s", nearest);
    }
    core_solar_result_t solar;
    bool timed = core_solar_for_home(&home, now, &solar);
    const char *photo_source = map && image_sources[0][0] ? image_sources[0] : NULL;
    const char *lights = timed && photo_source && image_sources[1][0] ? image_sources[1] : NULL;
    flight_ui_view view = {
        .status = status, .location = location, .traffic = aircraft_status, .weather = weather,
        .tracks = tracks, .track_count = count, .photo = photo_source, .lights = lights,
        .darkness = timed ? (lv_opa_t)((1.0 - solar.lighting.day) * 255.0) : 0,
        .lights_opacity = lights ? (lv_opa_t)(solar.lighting.lights * 255.0) : 0,
        .map_status = photo_source ? (lights ? FLIGHT_PHOTO_CREDIT " | NASA VIIRS"
                                            : FLIGHT_PHOTO_CREDIT " | Night layer unavailable")
                                   : sd_ready ? "Aerial imagery unavailable" : "SD unavailable"
    };
    if (bsp_display_lock(100)) {
        flight_ui_restore(ui, range_tenths_nm, photo, theme);
        flight_ui_set_ring_color(ui, ring_color);
        rain_layer_update(&view, flight_ui_rain_enabled(ui), map, generation, now, online && now >= CORE_SOLAR_MIN_SYNCED_UTC);
        flight_ui_render(ui, &view);
#ifdef FLIGHT_FRAME_TRIAL
        static bool observing_rain;
        if (view.rain && !observing_rain) {
            lv_obj_t *layer = flight_ui_trial_rain(ui);
            lv_obj_add_event_cb(layer, rain_draw_complete, LV_EVENT_DRAW_MAIN_END, NULL);
            observing_rain = true;
            lv_obj_invalidate(layer);
        }
        if (sequence != frame.sequence && count && shown.count &&
            strcmp(tracks[0].id, shown.aircraft[0].hex) == 0) {
            lv_obj_t *marker = flight_ui_trial_marker(ui, 0);
            static bool observing;
            if (marker && !lv_obj_has_flag(marker, LV_OBJ_FLAG_HIDDEN)) {
                if (!observing) {
                    lv_obj_add_event_cb(marker, marker_drawn, LV_EVENT_DRAW_MAIN_END, NULL);
                    observing = true;
                }
                frame.previous_ms = frame.flushed && !strcmp(frame.identity, tracks[0].id)
                    ? frame.source_ms : 0;
                memcpy(frame.identity, tracks[0].id, sizeof frame.identity);
                frame.source_ms = shown.aircraft[0].position_time_ms;
                frame.retrieved_ms = receipt;
                frame.sequence = sequence;
                ESP_LOGI("trial", "SUBMIT seq=%u", sequence);
                frame.drawn = frame.flushed = false;
                lv_obj_invalidate(marker);
            }
        }
#endif
        bsp_display_unlock();
    }
}

#ifdef FLIGHT_COMPANION_TRIAL
/* A software reset reacquires the SDIO link and restores persisted settings.
 * Keep the lock across soft resets, without periodic flash writes. */
#define FIRST_RESTART 0x43564c41u
#define RECOVERY_LOCK 0x43564c4bu
static RTC_NOINIT_ATTR uint32_t recovery_lock;
static atomic_bool restart_requested;

static void monitor_companion(void)
{
    flight_companion state = {.locked = recovery_lock == RECOVERY_LOCK};
    for (;;) {
        esp_hosted_coprocessor_fwver_t version = {0};
        int64_t started = esp_timer_get_time();
        esp_err_t result = esp_hosted_get_coprocessor_fwversion(&version);
        int64_t ended = esp_timer_get_time();
        /* 1.4.7 returns ESP_FAIL for a missing response after 5 s. */
        bool timeout = result == ESP_FAIL && ended - started >= 4900000;
        bool reply = result == ESP_OK && version.major1 != 0;
        bool restart = flight_companion_sample(&state, ended / 1000, reply, timeout);
        if (flight_companion_rearmed(&state)) recovery_lock = 0;
        if (restart) {
            ESP_LOGW("resetprobe", "slave_reset rc=%d", (int)esp_hosted_slave_reset());
            vTaskDelay(pdMS_TO_TICKS(2000));
            version = (esp_hosted_coprocessor_fwver_t){0};
            esp_err_t checked = esp_hosted_get_coprocessor_fwversion(&version);
            ESP_LOGW("resetprobe", "version rc=%d major=%u", (int)checked, (unsigned)version.major1);
            if (checked != ESP_OK || !version.major1) {
                atomic_store(&restart_requested, true);
                return;
            }
            flight_companion_sample(&state, esp_timer_get_time() / 1000, true, false);
        }
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}

#endif

static void start_wifi(void *arg)
{
    (void)arg;
    esp_err_t err = flight_wifi_start();
#ifdef FLIGHT_FRAME_TRIAL
    if (err == ESP_OK) err = flight_wifi_connect("myssid", "mypassword");
#endif
    atomic_store(&wifi_ready, err == ESP_OK);
#ifdef FLIGHT_COMPANION_TRIAL
    if (err == ESP_OK) monitor_companion();
#endif
    if (err != ESP_OK) ESP_LOGW("flight", "Wi-Fi startup failed: %s", esp_err_to_name(err));
    vTaskDelete(NULL);
}

void app_main(void)
{
    /* Also checked in the packaged image, independently of the build cache. */
#if defined(FLIGHT_FRAME_TRIAL) || defined(FLIGHT_COMPANION_TRIAL)
    puts("FLIGHT:SIMULATOR:1");
#ifdef FLIGHT_FRAME_TRIAL
    cJSON_Hooks hooks = {.malloc_fn = trial_json_alloc, .free_fn = free};
    cJSON_InitHooks(&hooks);
#endif
#else
    puts("FLIGHT:DEVICE:1");
#endif
    if (nvs_flash_init() == ESP_OK) {
        if (core_loc_nvs_open(&storage) == ESP_OK)
            core_loc_init(&home, core_loc_nvs_ops(&storage));
        if (nvs_open("flight_ui", NVS_READWRITE, &settings) == ESP_OK) {
            settings_open = true;
            uint16_t saved_range = 0;
            uint8_t saved_theme = 0, saved_photo = 0;
            uint8_t saved_ring_color = FLIGHT_RING_WHITE;

            size_t size = sizeof station;
            esp_err_t range_status = nvs_get_u16(settings, "range_t10", &saved_range);
            nvs_get_u8(settings, "theme", &saved_theme);
            nvs_get_u8(settings, "photo", &saved_photo);
            nvs_get_u8(settings, "ring_color", &saved_ring_color);
            nvs_get_str(settings, "station", station, &size);
            size = sizeof favorites;
            if (nvs_get_blob(settings, "favorites", favorites, &size) == ESP_OK) {
                for (size_t i = 0; i < 3; ++i) {
                    favorites[i][4] = 0;
                    if (!flight_icao_parse(favorites[i], favorites[i])) favorites[i][0] = 0;
                }
            }
            if (range_status == ESP_ERR_NVS_NOT_FOUND) {
                /* Legacy key is never overwritten: interrupted upgrades cannot mix units. */
                if (nvs_get_u16(settings, "range", &saved_range) == ESP_OK &&
                    (saved_range == 10 || saved_range == 25 || saved_range == 50 || saved_range == 100))
                    range_tenths_nm = (unsigned)saved_range * 10;
            } else if (range_status == ESP_OK) {
                static const unsigned supported[] = {10,25,50,100,250,300,400,500,1000};
                for (size_t i = 0; i < sizeof supported / sizeof supported[0]; ++i)
                    if (saved_range == supported[i]) range_tenths_nm = saved_range;
            }
            {
                size_t quota_bytes = 0;
                unsigned char quota_raw[FLIGHT_FEED_QUOTA_V2_BYTES];
                /* Query the stored length first. A v1 record is 20 bytes and does not
                   fit the check `length == sizeof` of the 40-byte v2 struct. */
                if (nvs_get_blob(settings, "ac_quota", NULL, &quota_bytes) == ESP_OK &&
                    quota_bytes > 0 && quota_bytes <= sizeof quota_raw &&
                    nvs_get_blob(settings, "ac_quota", quota_raw, &quota_bytes) == ESP_OK &&
                    flight_feed_quota_decode(quota_raw, quota_bytes, &traffic_quota))
                    traffic_quota_ready = true;
            }
            theme = !!saved_theme;
            if (saved_ring_color < FLIGHT_RING_COLOR_COUNT) ring_color = saved_ring_color;
            photo = !!saved_photo;
        }
    }
    commands = xQueueCreate(16, sizeof(command));
    /* Match the pinned 7B BSP defaults except for the LVGL task stack.
     * SD-backed JPEG decoding nests FatFS calls inside the draw task. */
    bsp_display_cfg_t cfg = {
        .lvgl_port_cfg = ESP_LVGL_PORT_INIT_CONFIG(),
        .buffer_size = BSP_LCD_DRAW_BUFF_SIZE,
        .double_buffer = BSP_LCD_DRAW_BUFF_DOUBLE,
        .flags = {
#if !CONFIG_BSP_LCD_COLOR_FORMAT_RGB888
            .buff_dma = true,
#endif
            .sw_rotate = true,
        },
    };
    cfg.lvgl_port_cfg.task_stack = 16384;
    lv_display_t *display = bsp_display_start_with_config(&cfg);
    if (!display || !commands || !bsp_display_lock(1000)) {
        ESP_LOGE("flight", "Display or settings queue unavailable");
        return;
    }
#ifdef FLIGHT_FRAME_TRIAL
    lv_display_add_event_cb(display, frame_flushed, LV_EVENT_FLUSH_FINISH, NULL);
#endif
    ui = flight_ui_create(lv_display_get_screen_active(display), ui_action, NULL);
    if (ui) {
        flight_ui_restore(ui, range_tenths_nm, photo, theme);
        flight_ui_set_ring_color(ui, ring_color);
    }
    bsp_display_unlock();
    if (!ui) return;
    bsp_display_backlight_on();
    sd_ready = bsp_sdcard_mount() == ESP_OK;
    if (sd_ready && mkdir(CACHE_DIR, 0777) != 0 && errno != EEXIST) sd_ready = false;
    ESP_LOGI("flight", "UI ready, home=%s, SD=%s", core_boot_name(home.boot),
             sd_ready ? "mounted" : "unavailable");
    ESP_LOGI("flight", "Display settings: range=%.1f NM, mode=%s, theme=%u, ring=%u",
             range_tenths_nm / 10.0, photo ? "photo" : "radar", theme, ring_color);
    if (xTaskCreate(start_wifi, "flight_wifi", 6144, NULL, 4, NULL) != pdPASS)
        ESP_LOGW("flight", "Could not start Wi-Fi task");
    traffic_lock = xSemaphoreCreateMutex();
    if (!traffic_lock ||
        xTaskCreate(traffic_task, "flight_traffic", 20480, NULL, 3, NULL) != pdPASS)
        ESP_LOGW("flight", "Could not start aircraft feed");

    uint32_t last_generation = 0;
    unsigned last_range = 0;
    for (;;) {
#ifdef FLIGHT_COMPANION_TRIAL
        /* Restart only between commands and synchronous SD/cache writes. */
        if (atomic_load(&restart_requested)) {
            recovery_lock = recovery_lock == FIRST_RESTART ? RECOVERY_LOCK : FIRST_RESTART;
            ESP_LOGW("flight", "Repeated local C6 timeouts, restarting to restore SDIO");
            esp_restart();
        }
#endif
        command cmd;
        if (xQueueReceive(commands, &cmd, pdMS_TO_TICKS(500)) == pdTRUE)
            handle_command(&cmd);
        uint32_t generation = 0;
        flight_map map;
        core_geo_t saved;
        bool located = core_loc_get_home(&home, &saved, &generation) &&
                       flight_map_init(&map, home.home.lat_e6, home.home.lon_e6, range_tenths_nm);
        int64_t now = time(NULL);
        int64_t monotonic = esp_timer_get_time() / 1000000;
        bool online = flight_wifi_online() && now >= CORE_SOLAR_MIN_SYNCED_UTC;
        if (phone_expires && (!flight_wifi_online() || monotonic >= phone_expires)) {
            flight_phone_stop();
            phone_expires = 0;
        }
        if (last_generation != generation || last_range != range_tenths_nm) {
            memset(image_sources, 0, sizeof image_sources);
            last_generation = generation;
            last_range = range_tenths_nm;
        }
        draw(located ? &map : NULL, generation, now);
        if (traffic_lock && xSemaphoreTake(traffic_lock, pdMS_TO_TICKS(20)) == pdTRUE) {
            bool expedite = traffic_expedite_pending || traffic_fix.expedite;
            traffic_expedite_pending = false;
            flight_feed_fix_publish(&traffic_fix, home.home.lat_e6, home.home.lon_e6, generation,
                                    located ? flight_map_traffic_radius_nm(&map) : 0, located, online);
            traffic_selection_tenths_nm = range_tenths_nm;
            if (expedite) traffic_fix.expedite = true;
            xSemaphoreGive(traffic_lock);
        }
        if (located) refresh_map(&map, monotonic, online);
        if (online) {
            if (located) refresh_nearest(saved, monotonic, now);
            refresh_weather(monotonic, now);
        }
    }
}
