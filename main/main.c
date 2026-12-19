#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "core_location_nvs.h"
#include "core_solar.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "sdkconfig.h"
#if CONFIG_FLIGHT_FRESHNESS_TELEMETRY
#include "freshness_timing.h"
#include "freshness_flush.h"
#endif
#include "flight_data.h"
#include "flight_feed.h"
#include "flight_follow.h"
#include "flight_geocode.h"
#include "flight_map.h"
#include "flight_cache.h"
#include "flight_netdiag.h"
#include "esp_system.h"
#include "flight_ui.h"
#include "flight_symbol.h"
#include "flight_color.h"
#include "rain_layer.h"
#include "wx_layer.h"
#include "sectional_layer.h"
#include "cJSON.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "network.h"
#include "phone.h"
#include "portal.h"
#include "nvs_flash.h"
#include "esp_vfs_fat.h"

#include <errno.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <inttypes.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

_Static_assert(FLIGHT_MAP_WIDTH == FLIGHT_UI_WIDTH && FLIGHT_MAP_HEIGHT == FLIGHT_UI_HEIGHT,
               "Map imagery and the display must have the same dimensions");
_Static_assert(BSP_LCD_H_RES == FLIGHT_UI_WIDTH && BSP_LCD_V_RES == FLIGHT_UI_HEIGHT,
               "Wrong display BSP");
_Static_assert(FLIGHT_AIRCRAFT_LIMIT == FLIGHT_UI_TRACKS,
               "Aircraft cap and marker cap differ");
_Static_assert(FLIGHT_FEED_MIN_TRUSTED_UTC == CORE_SOLAR_MIN_SYNCED_UTC,
               "Quota import and the solar clock gate must share one trusted epoch");

#define CACHE_DIR "/mapcache"
static wl_handle_t cache_wl = WL_INVALID_HANDLE;
#define WX_INTERVAL 300
#define AWC_STATION_SWITCH_INTERVAL 60
#define IMG_RETRY_INTERVAL 300

typedef struct {
    flight_ui_action action;
    unsigned value;
    char text[33];
    char second[64];
    double lat, lon; /* COMMAND_SETUP_SAVE only */
    /* COMMAND_SETUP_SAVE (empty when lat/lon are set) and COMMAND_HOME_QUERY:
       a street address, city/state, ZIP or "lat, lon" to resolve as home. */
    char query[FLIGHT_GEOCODE_QUERY_MAX];
} command;

static core_loc_t home;
static core_loc_nvs_t storage;
static flight_ui *ui;
static QueueHandle_t commands;
static SemaphoreHandle_t display_wake;
static nvs_handle_t settings;
static bool settings_open;
/* Tenths of an NM; values remain exact in the UI, cache key, and map bounds. */
static unsigned range_tenths_nm = 250;
static unsigned theme;
static unsigned ring_color = FLIGHT_RING_WHITE;
/* D16: FLIGHT_COLOR_CUSTOM_FLAG | 0xRRGGBB while a custom accent is active, else 0. */
static uint32_t ring_rgb;
static bool photo;
static unsigned alerts = FLIGHT_ALERTS_DEFAULT;
static unsigned alt_filter = FLIGHT_ALT_ALL;
/* Find / follow (feature 3): query resolved on the next draw against the shown snapshot. */
static char find_query[9];
static flight_follow follow_state;
static flight_follow_query follow_query;
static flight_trail follow_trail;
/* First-boot SoftAP setup (feature 5). */
enum { COMMAND_SETUP_SAVE = 0x1000, COMMAND_HOME_QUERY = 0x1001 }; /* main-internal, never reach flight_ui */
_Static_assert((unsigned)FLIGHT_PHONE_HOME == COMMAND_HOME_QUERY, "Phone home action and command differ");
static atomic_bool setup_active;
static char setup_text[560];
static char setup_ap[33], setup_pass[12];
/* Address entered in setup or on the phone, kept in NVS ("home_query") until it resolves.
   App task only after boot. */
static char home_query[FLIGHT_GEOCODE_QUERY_MAX];
static char home_status[192];
static int64_t home_query_next;
static unsigned home_query_failures;
/* Providers are asked on separate loop passes so drawing and commands continue between them. */
static flight_geocode_provider home_query_provider;
static flight_geocode_status home_query_first;
static int64_t restart_at_s;
static flight_alert_state alert_state;
static bool cache_ready;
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
static int64_t next_weather[FLIGHT_REPORT_TYPES], next_map[2];
static int64_t next_catalog, catalog_expires, relay_backoff;
static SemaphoreHandle_t traffic_lock;
static flight_traffic traffic_published;
#if CONFIG_FLIGHT_FRESHNESS_TELEMETRY
/* Copied with the immutable snapshot under traffic_lock. */
static flight_freshness_marks traffic_published_timing;
/* The BSP's LVGL refresh task and Flight UI submission share the display
   lock. The event callback runs in the LVGL task, never the DPI ISR. */
static flight_flush_tracker flush_tracker;

static void last_flush_event(lv_event_t *event)
{
    if (!flush_tracker.pending_submission_us ||
        !lv_display_flush_is_last(lv_event_get_current_target(event))) return;
    int64_t now_us = esp_timer_get_time();
    if (lv_event_get_code(event) == LV_EVENT_FLUSH_START)
        flight_flush_start(&flush_tracker, now_us);
    else
        flight_flush_finish(&flush_tracker, now_us);
}
#endif
static uint32_t traffic_published_generation;
static unsigned traffic_published_range;
static uint32_t traffic_published_identity;
static flight_feed_fix traffic_fix;
static flight_feed_quota traffic_quota;
static bool traffic_quota_ready;
static bool traffic_expedite_pending;
static char image_sources[2][128];
static char notice[64];
static const char *const report_names[] = {"METAR", "TAF", "ATIS", "ASOS", "AWOS"};

static lv_obj_t *dialog, *first_field, *second_field, *dialog_status;
static flight_ui_action dialog_action;

/* A binary signal coalesces redraws without taking a user command slot. */
static void wake_display(void)
{
    if (display_wake) xSemaphoreGive(display_wake);
}

static bool send_command(const command *value)
{
    if (xQueueSend(commands, value, 0) != pdTRUE) return false;
    wake_display();
    return true;
}

static bool wait_for_display(command *value)
{
    if (!display_wake)
        return xQueueReceive(commands, value, pdMS_TO_TICKS(500)) == pdTRUE;
    /* Commands can outnumber signals. Never sleep with a queued command. */
    xSemaphoreTake(display_wake, uxQueueMessagesWaiting(commands) ? 0 : pdMS_TO_TICKS(500));
    return xQueueReceive(commands, value, 0) == pdTRUE;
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

/* HTTP server task: queue Wi-Fi, home and completion in order for the app task. */
static bool setup_submit(const flight_portal_form *form)
{
    /* One queue item carries the whole form, so a full queue rejects it with nothing applied. */
    command save = {.action = (flight_ui_action)COMMAND_SETUP_SAVE, .lat = form->latitude, .lon = form->longitude};
    snprintf(save.text, sizeof save.text, "%s", form->ssid);
    snprintf(save.second, sizeof save.second, "%s", form->password);
    snprintf(save.query, sizeof save.query, "%s", form->query);
    bool ok = send_command(&save);
    memset(&save, 0, sizeof save);
    return ok;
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
    if (action == FLIGHT_PHONE_HOME) {
        if (!text || strlen(text) >= sizeof cmd.query) return false;
        snprintf(cmd.query, sizeof cmd.query, "%s", text);
    } else if (text) {
        snprintf(cmd.text, sizeof cmd.text, "%s", text);
    }
    return send_command(&cmd);
}

static void restore_stations(void)
{
    char saved[5] = {0};
    size_t size = sizeof saved;
    memset(station, 0, sizeof station);
    if (nvs_get_str(settings, "station", saved, &size) == ESP_OK &&
        size == sizeof saved && saved[4] == 0)
        flight_icao_parse(saved, station);

    char slots[3][5];
    size = sizeof slots;
    memset(favorites, 0, sizeof favorites);
    if (nvs_get_blob(settings, "favorites", slots, &size) != ESP_OK ||
        size != sizeof slots) return;

    /* The favorites button stops at the first empty slot. Keep valid entries contiguous. */
    size_t count = 0;
    for (size_t i = 0; i < 3; ++i) {
        char code[5];
        if (slots[i][4] || !flight_icao_parse(slots[i], code)) continue;
        size_t j = 0;
        while (j < count && strcmp(code, favorites[j]) != 0) ++j;
        if (j == count) memcpy(favorites[count++], code, sizeof code);
    }
}

static void save_settings(void)
{
    if (!settings_open ||
        nvs_set_u16(settings, "range_t10", range_tenths_nm) != ESP_OK ||
        nvs_set_u8(settings, "theme", theme) != ESP_OK ||
        nvs_set_u8(settings, "ring_color", ring_color) != ESP_OK ||
        nvs_set_u32(settings, "ring_rgb", ring_rgb) != ESP_OK ||
        nvs_set_u8(settings, "photo", photo) != ESP_OK ||
        nvs_set_u8(settings, "alerts", alerts) != ESP_OK ||
        nvs_set_u8(settings, "alt_filter", alt_filter) != ESP_OK ||
        nvs_set_str(settings, "station", station) != ESP_OK ||
        nvs_set_blob(settings, "favorites", favorites, sizeof favorites) != ESP_OK ||
        nvs_commit(settings) != ESP_OK)
        snprintf(notice, sizeof notice, "Settings could not be saved");
}

/* Setup screen: join instructions plus the latest home lookup status. App task only;
   start_wifi publishes setup_ap/setup_pass before setting setup_active. */
static void compose_setup_text(void)
{
    snprintf(setup_text, sizeof setup_text,
             "FIRST-TIME SETUP\n1.  On your phone, join Wi-Fi  %s\n     password  %s\n"
             "2.  The setup page opens (or browse to http://192.168.4.1)\n"
             "3.  Enter your Wi-Fi and home address, ZIP code or coordinates, then Save.\n"
             "You can also use Wi-Fi and Set home location under Controls.%s%s",
             setup_ap, setup_pass, home_status[0] ? "\n\n" : "", home_status);
}

/* One status for the screen, the setup page and the phone page. */
static void set_home_status(bool error, bool pending, const char *format, ...)
    __attribute__((format(printf, 3, 4)));
static void set_home_status(bool error, bool pending, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(home_status, sizeof home_status, format, args);
    va_end(args);
    flight_setup_portal_set_message(home_status, error);
    flight_phone_set_home_status(home_status, error, pending);
    if (atomic_load(&setup_active)) compose_setup_text();
}

/* Persist (or with "" erase) the pending address. False leaves NVS unchanged or the key absent. */
static bool store_home_query(const char *query)
{
    if (!settings_open) return false;
    esp_err_t err = query[0] ? nvs_set_str(settings, "home_query", query) : nvs_erase_key(settings, "home_query");
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    return err == ESP_OK && nvs_commit(settings) == ESP_OK;
}

static void set_home_query(const char *query)
{
    snprintf(home_query, sizeof home_query, "%s", query);
    home_query_next = 0;
    home_query_failures = 0;
    home_query_provider = FLIGHT_GEOCODE_NOMINATIM;
    home_query_first = FLIGHT_GEOCODE_UNAVAILABLE;
}

/* Durably drop a pending address BEFORE explicit coordinates are saved, so a stale address
   can never be resolved after a restart and move home away from the newer coordinates. */
static bool cancel_home_query(void)
{
    /* Erase even when nothing is pending in RAM: an earlier erase may have failed. Without open
       settings no address could have been stored. */
    if (settings_open && !store_home_query("")) return false;
    set_home_query("");
    return true;
}

/* Explicit, user-entered home through the core location store (drift guard and boot
   guard included). Returns the store result; resets map and traffic state on a move. */
static core_fix_result_t apply_home(double lat, double lon)
{
    core_fix_t fix = {.pos = {lat, lon}, .confirmed = true};
    core_fix_result_t result = home.have_home ? core_loc_relocate_explicit(&home, fix)
                                              : core_loc_setup(&home, fix);
    if (home.needs_reload) core_loc_reload(&home);
    if (result == CORE_FIX_SETUP_DONE || result == CORE_FIX_RELOCATED) {
        next_map[0] = next_map[1] = next_nearest = 0;
        nearest[0] = 0;
        /* Explicit relocation starts a new Home view, never an old follow. */
        flight_follow_stop(&follow_state);
        find_query[0] = 0;
        traffic_expedite_pending = true;
    }
    return result;
}

static bool home_saved(core_fix_result_t result)
{
    return result == CORE_FIX_SETUP_DONE || result == CORE_FIX_RELOCATED || result == CORE_FIX_UNCHANGED;
}

/* The app task finished a home location: leave setup the same way a coordinate save does. */
static void finish_setup_if_ready(void)
{
    if (atomic_load(&setup_active) && home.have_home && flight_wifi_saved()) {
        flight_setup_portal_stop();
        atomic_store(&setup_active, false);
        snprintf(notice, sizeof notice, "Home saved, restarting");
        restart_at_s = esp_timer_get_time() / 1000000 + 3;
    }
}

static int geocode_fetch(const char *url, const char *user_agent, char **body, size_t *length, void *context)
{
    (void)context;
    return flight_https_exchange_as(url, NULL, user_agent, 7000, body, length, NULL);
}

/* Resolve a pending address once online. Never touches the stored home unless a lookup
   returned valid coordinates; a missing address clears the pending entry and says so. */
static bool refresh_home_query(int64_t monotonic)
{
    if (!home_query[0] || monotonic < home_query_next) return false;
    flight_geocode_place place;
    /* One HTTPS request per pass: Nominatim, then (on a later pass) Open-Meteo. */
    flight_geocode_status status = flight_geocode_ask(home_query_provider, home_query, geocode_fetch, NULL, &place);
    if (status != FLIGHT_GEOCODE_FOUND && home_query_provider == FLIGHT_GEOCODE_NOMINATIM) {
        home_query_first = status;
        home_query_provider = FLIGHT_GEOCODE_OPEN_METEO;
        return true;
    }
    if (status != FLIGHT_GEOCODE_FOUND) status = flight_geocode_combine(home_query_first, status);
    home_query_provider = FLIGHT_GEOCODE_NOMINATIM;
    if (status == FLIGHT_GEOCODE_FOUND) {
        core_fix_result_t result = apply_home(place.latitude, place.longitude);
        if (home_saved(result)) {
            ESP_LOGI("flight", "Home address resolved to %.5f, %.5f", place.latitude, place.longitude);
            set_home_status(false, false, "Home set to %s (%.5f, %.5f).", place.name[0] ? place.name : home_query,
                            place.latitude, place.longitude);
            snprintf(notice, sizeof notice, "Home address found");
            /* Should the erase fail, the same address resolves again after a restart (no newer home
               exists: explicit coordinates always cancel the address first). */
            if (!cancel_home_query()) {
                ESP_LOGW("flight", "Could not clear the resolved home address");
                home_query[0] = 0;
            }
            finish_setup_if_ready();
            return true;
        }
        if (result != CORE_FIX_STORE_ERROR && result != CORE_FIX_STALE) {
            set_home_status(true, false, "Could not use \"%s\" as home (%s). Enter another address or coordinates.",
                            home_query, core_fix_result_name(result));
            if (!cancel_home_query()) home_query[0] = 0;
            return true;
        }
        status = FLIGHT_GEOCODE_UNAVAILABLE; /* storage hiccup: keep the address and retry */
    }
    if (status == FLIGHT_GEOCODE_NOT_FOUND) {
        set_home_status(true, false, "Address not found: \"%s\". Check it, or enter a ZIP code or latitude, longitude.",
                        home_query);
        snprintf(notice, sizeof notice, "Home address not found");
        if (!cancel_home_query()) home_query[0] = 0;
        return true;
    }
    /* Network, provider or storage failure: keep the address and back off (15 s .. 10 min). */
    unsigned delay = 15u << (home_query_failures < 6 ? home_query_failures : 6);
    if (delay > 600) delay = 600;
    ++home_query_failures;
    /* From now, not from before the (possibly slow) failed requests. */
    home_query_next = esp_timer_get_time() / 1000000 + delay;
    set_home_status(false, true, "Looking up \"%s\": address lookup unavailable, retrying in %u s.", home_query, delay);
    return true;
}

/* A home entered as text (setup page, phone). Coordinates apply now; an address is saved
   and resolved by refresh_home_query once the display is online. */
static bool accept_home_text(const char *text)
{
    double lat, lon;
    char query[FLIGHT_GEOCODE_QUERY_MAX];
    switch (flight_location_classify(text, &lat, &lon, query, sizeof query)) {
    case FLIGHT_LOCATION_COORDS: {
        if (!cancel_home_query()) {
            set_home_status(true, false, "Home not saved (storage). Please try again.");
            snprintf(notice, sizeof notice, "Home not saved (storage)");
            return false;
        }
        core_fix_result_t result = apply_home(lat, lon);
        if (home_saved(result)) {
            set_home_status(false, false, "Home set to %.5f, %.5f.", lat, lon);
        } else {
            set_home_status(true, false, "Home not saved (%s).", core_fix_result_name(result));
        }
        snprintf(notice, sizeof notice, "Home: %s", core_fix_result_name(result));
        return home_saved(result);
    }
    case FLIGHT_LOCATION_QUERY:
        if (!store_home_query(query)) {
            set_home_status(true, false, "Could not save the address. Please try again.");
            return false;
        }
        set_home_query(query);
        set_home_status(false, true, "Looking up \"%s\"%s", query,
                        flight_wifi_online() ? "..." : " once the display is on Wi-Fi.");
        snprintf(notice, sizeof notice, "Looking up home address");
        return true;
    default:
        set_home_status(true, false, "Enter a street address, city and state, ZIP code, or latitude, longitude.");
        return false;
    }
}

static void handle_command(const command *cmd)
{
    if ((unsigned)cmd->action == COMMAND_HOME_QUERY) {
        accept_home_text(cmd->query);
        return;
    }
    if ((unsigned)cmd->action == COMMAND_SETUP_SAVE) {
        /* Restart only when THIS submission saved the home (or its address) and started the Wi-Fi connect. */
        core_fix_result_t result = CORE_FIX_UNCHANGED;
        bool home_ok;
        if (cmd->query[0]) {
            /* No internet on the setup network: keep the address in NVS and look it up after the restart. */
            home_ok = accept_home_text(cmd->query);
        } else if (!cancel_home_query()) {
            result = CORE_FIX_STORE_ERROR; /* a stale address must not outlive these coordinates */
            home_ok = false;
        } else {
            result = apply_home(cmd->lat, cmd->lon);
            /* UNCHANGED: this exact home is already stored, so it counts as saved (retry after a Wi-Fi failure). */
            home_ok = home_saved(result);
        }
        const bool wifi_ok = home_ok && atomic_load(&wifi_ready) &&
                             flight_wifi_connect(cmd->text, cmd->second) == ESP_OK;
        if (home_ok && wifi_ok && (home.have_home || home_query[0]) && flight_wifi_saved()) {
            flight_setup_portal_stop();
            atomic_store(&setup_active, false);
            snprintf(notice, sizeof notice, "Setup saved, restarting");
            restart_at_s = esp_timer_get_time() / 1000000 + 3;
        } else {
            snprintf(notice, sizeof notice, "Setup not saved (%s), try again",
                     !home_ok ? (cmd->query[0] ? "address" : core_fix_result_name(result)) : "Wi-Fi");
        }
        return;
    }
    switch (cmd->action) {
    case FLIGHT_UI_RANGE:
        range_tenths_nm = cmd->value;
        next_map[0] = next_map[1] = 0;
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
            ring_rgb = 0;
            save_settings();
        }
        break;
    case FLIGHT_UI_RING_RGB:
        if (cmd->value <= FLIGHT_COLOR_RGB_MASK) {
            ring_rgb = FLIGHT_COLOR_CUSTOM_FLAG | cmd->value;
            save_settings();
        }
        break;
    case FLIGHT_UI_ALT_FILTER:
        if (cmd->value < FLIGHT_ALT_FILTER_COUNT) {
            alt_filter = cmd->value;
            save_settings();
        }
        break;
    case FLIGHT_UI_FIND:
        flight_find_normalize(cmd->text, find_query);
        break;
    case FLIGHT_UI_ALERTS:
        alerts = cmd->value & FLIGHT_ALERTS_DEFAULT;
        save_settings();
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
        if (!cmd->text[0]) selected[0] = 0;
        else if (strlen(cmd->text) == 6) memcpy(selected, cmd->text, sizeof selected);
        /* Detail panel lifetime is independent of explicit follow intent. */
        break;
    case FLIGHT_UI_FOLLOW_STOP:
        flight_follow_stop(&follow_state);
        find_query[0] = 0;
        traffic_expedite_pending = true;
        break;
    case FLIGHT_UI_RELOCATE: {
        /* Explicit coordinates supersede any address still waiting for a lookup. */
        const bool had_query = home_query[0] != 0;
        core_fix_result_t result = cancel_home_query()
                                       ? apply_home(strtod(cmd->text, NULL), strtod(cmd->second, NULL))
                                       : CORE_FIX_STORE_ERROR;
        if (had_query) {
            if (home_saved(result)) set_home_status(false, false, "Home set from coordinates.");
            else set_home_status(true, false, "Home not saved (%s).", core_fix_result_name(result));
        }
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

static int device_http(const flight_http_request *request, flight_http_response *response, void *context)
{
    flight_http_result info = {.retry_after_s = -1};
    char *body = NULL;
    size_t length = 0;
    int status;
    int64_t started = esp_timer_get_time();
    status = flight_https_exchange(request->url, NULL, request->timeout_ms, &body, &length, &info);
    response->status = status;
    response->timed_out = info.timed_out;
    response->retry_after_s = info.retry_after_s;
    response->body = body;
    response->length = length;
    response->owns_body = body != NULL;
    int64_t completed = esp_timer_get_time();
    response->completed_mono_ms = completed / 1000;
    response->elapsed_ms = (completed - started) / 1000;
    if (response->elapsed_ms < 0) response->elapsed_ms = 0;
#if CONFIG_FLIGHT_FRESHNESS_TELEMETRY
    flight_freshness_marks *marks = context;
    *marks = (flight_freshness_marks){.https_started_us = started, .received_us = completed};
#else
    (void)context;
#endif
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
        expedite = req.expedite;
        if (expedite) traffic_fix.expedite = false;
        xSemaphoreGive(traffic_lock);
        if (!req.located || !req.online) {
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }
        if (expedite || req.generation != seen_generation || req.range_nm != seen_range)
            flight_feed_expedite(&feed);
        seen_generation = req.generation;
        seen_range = req.range_nm;
        void *http_context = NULL;
#if CONFIG_FLIGHT_FRESHNESS_TELEMETRY
        flight_freshness_marks marks = {0};
        http_context = &marks;
#endif
        result = flight_feed_poll_committed(&feed, mono_ms, now, req.lat_e6 / 1e6, req.lon_e6 / 1e6,
                                            req.query_nm, device_http, http_context, commit_aircraft_quota, NULL,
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
            bool current_request = flight_feed_fix_same(&req, &current);
            if (result == FLIGHT_FEED_OK && current_request) {
                if (traffic_published_generation == req.generation &&
                    traffic_published_range == req.range_nm &&
                    !flight_traffic_accept_snapshot(&parsed, &traffic_published)) {
                    traffic_published.refresh_failed = true;
                } else {
                    flight_traffic_sample_clock(&parsed, esp_timer_get_time() / 1000);
                    flight_traffic_expire(&parsed, time(NULL), FLIGHT_POSITION_STALE_S);
                    traffic_published = parsed;
                    traffic_published.refresh_failed = false;
                    traffic_published_generation = req.generation;
                    traffic_published_range = req.range_nm;
                    traffic_published_identity = req.identity;
#if CONFIG_FLIGHT_FRESHNESS_TELEMETRY
                    /* Exact provider replays keep the previous receipt anchor. */
                    if (parsed.received_mono_ms == marks.received_us / 1000) {
                        marks.published_us = esp_timer_get_time();
                        traffic_published_timing = marks;
                    }
#endif
                }
            } else if (result != FLIGHT_FEED_OK && current_request) {
                traffic_published.refresh_failed = true;
                ESP_LOGW("flight", "aircraft provider %s failed http=%d class=%d",
                         flight_provider_name(plan.provider), feed.last_status, (int)result);
            }
            xSemaphoreGive(traffic_lock);
            if (result != FLIGHT_FEED_OK || current_request)
                wake_display();
        }
    }
}

static int64_t awc_backoff, awc_nearest_until;
static int64_t awc_station_not_before[FLIGHT_TAF + 1];
static char awc_last_station[FLIGHT_TAF + 1][5];

static int awc_request(const char *url, char **body, size_t *length)
{
    flight_http_result info = {.retry_after_s = -1};
    int status = flight_https_exchange(url, NULL, 7000, body, length, &info);
    if (status == 429 || (status == 503 && info.retry_after_s > 0)) {
        int delay = info.retry_after_s;
        if (status == 429 && delay < 900) delay = 900;
        /* All three AWC endpoints share this deadline. Round completion
           upward so integer-second scheduling never shortens Retry-After. */
        awc_backoff = (esp_timer_get_time() + 999999) / 1000000 + delay;
    }
    return status;
}

static bool refresh_nearest(core_geo_t saved, int64_t monotonic, int64_t now)
{
    if (monotonic < next_nearest || monotonic < awc_backoff) return false;
    next_nearest = monotonic + 900;
    double width = fmin(8.0, 1.25 / cos(saved.lat * 0.017453292519943295));
    char url[170];
    snprintf(url, sizeof url,
             "https://aviationweather.gov/api/data/metar?bbox=%.5f,%.5f,%.5f,%.5f&format=json",
             fmax(-90.0, saved.lat - 1.25), fmax(-180.0, saved.lon - width),
             fmin(90.0, saved.lat + 1.25), fmin(180.0, saved.lon + width));
    char *body;
    size_t length;
    int status = awc_request(url, &body, &length);
    if (status == 200 && flight_weather_nearest(body, length, saved.lat, saved.lon, now, nearest)) {
        if ((!station[0] || strcmp(station, nearest) == 0) &&
            flight_weather_refresh(&reports[FLIGHT_METAR], FLIGHT_METAR, nearest, body, length, now)
                == FLIGHT_PARSE_OK)
            awc_nearest_until = monotonic + WX_INTERVAL;
    } else if (status == 200 || status == 204) {
        nearest[0] = 0;
    }
    free(body);
    return true;
}

static void refresh_awc(flight_report_type index, const char *active_station,
                        int64_t monotonic, int64_t now)
{
    if (monotonic < awc_backoff) return;
    /* Keep five-minute polling for the same airport. A different airport
       can advance that deadline after the per-endpoint minimum interval. */
    if (monotonic < next_weather[index] &&
        (monotonic < awc_station_not_before[index] ||
         strcmp(active_station, awc_last_station[index]) == 0)) return;
    /* The area response already contains the selected METAR. Only reuse it
       while current, for that station, and never in place of a TAF. */
    if (index == FLIGHT_METAR && monotonic < awc_nearest_until &&
        flight_weather_status(&reports[index], active_station, index, now) == FLIGHT_CURRENT)
        return;
    next_weather[index] = monotonic + WX_INTERVAL;
    awc_station_not_before[index] = monotonic + AWC_STATION_SWITCH_INTERVAL;
    memcpy(awc_last_station[index], active_station, sizeof awc_last_station[index]);
    char url[96];
    snprintf(url, sizeof url, "https://aviationweather.gov/api/data/%s?ids=%s&format=json",
             index == 0 ? "metar" : "taf", active_station);
    char *body;
    size_t length;
    int status = awc_request(url, &body, &length);
    if (status == 204) {
        flight_weather_refresh(&reports[index], index, active_station, "[]", 2, now);
    } else if (status != 200 ||
               flight_weather_refresh(&reports[index], index, active_station, body, length, now)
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
    next_weather[FLIGHT_ATIS] = monotonic + 1200;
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
        return; /* Let the display run before requesting the station report. */
    }
    if (catalog_type != type || strcmp(catalog_station, icao) != 0 ||
        monotonic >= catalog_expires) return;

    next_weather[type] = monotonic + WX_INTERVAL;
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
    if (!icao[0]) return;
    if (weather_type <= FLIGHT_TAF) {
        refresh_awc(weather_type, icao, monotonic, now);
    } else if (monotonic >= next_weather[weather_type]) {
        if (weather_type == FLIGHT_ATIS) refresh_atis(icao, monotonic, now);
        else refresh_surface(weather_type, icao, monotonic, now);
    }
}

/* A snapshot may arrive after draw() copied the previous one, or during
   flash-cache access. Leave its wake pending for wait_for_display() instead of sleeping
   behind a new HTTPS request. This cannot interrupt a request in progress. */
static bool redraw_pending(void)
{
    return uxQueueMessagesWaiting(commands) || (display_wake && uxSemaphoreGetCount(display_wake));
}

static bool refresh_map(const flight_map *map, int64_t monotonic, bool can_download)
{
    /* Both cached layers are hidden in radar mode. Avoid blocking the
       foreground aircraft draw loop on unused flash-cache and HTTPS operations. */
    if (!photo || !cache_ready) {
        memset(image_sources, 0, sizeof image_sources);
        return false;
    }
    bool requested = false;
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
        if (!exists && can_download && !requested && monotonic >= next_map[i] && !redraw_pending()) {
            requested = true;
            char keep_a[64], keep_b[64];
            exists = flight_map_key(map, FLIGHT_AERIAL, keep_a, sizeof keep_a) &&
                     flight_map_key(map, FLIGHT_NIGHT_LIGHTS, keep_b, sizeof keep_b) &&
                     flight_cache_reserve(CACHE_DIR, keep_a, keep_b) &&
                     flight_https_image(url, path, png);
            sizes[i] = -1;
            if (!exists) next_map[i] = monotonic + IMG_RETRY_INTERVAL;
        }
        if (exists) snprintf(image_sources[i], sizeof image_sources[i], "S:%s", path);
    }
    return requested;
}

static bool draw(const flight_map *map, uint32_t generation, int64_t now)
{
    static flight_ui_track tracks[FLIGHT_UI_TRACKS];
    static char weather[FLIGHT_REPORT_CAPACITY + 240];
    static flight_traffic shown;
    static uint32_t shown_generation;
    static unsigned shown_range;
    static uint32_t shown_identity, current_query_identity;
    static bool shown_valid;
#if CONFIG_FLIGHT_FRESHNESS_TELEMETRY
    static flight_freshness_marks shown_timing;
    static flight_freshness_tracker freshness_tracker;
#endif
    char location[80], aircraft_status[320], detail[384] = {0};
    static flight_alert_input alert_inputs[FLIGHT_UI_TRACKS];
    char wifi_text[48], updated_text[48], clock_text[16], alert_text[64];
    const char *alert = NULL, *updated = NULL, *clock_shown = NULL;
    bool alert_emergency = false;
    static float trail_xy[FLIGHT_TRAIL_POINTS][2];
    size_t trail_points = 0;
    char follow_text[40] = "";
    bool follow_live = false;
    float follow_east = 0, follow_north = 0;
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
#if CONFIG_FLIGHT_FRESHNESS_TELEMETRY
        shown_timing = traffic_published_timing;
#endif
        shown_generation = traffic_published_generation;
        shown_range = traffic_published_range;
        shown_identity = traffic_published_identity;
        current_query_identity = traffic_fix.identity;
        shown_valid = true;
        xSemaphoreGive(traffic_lock);
    }
    flight_traffic_sample_clock(&shown, esp_timer_get_time() / 1000);
    flight_traffic_expire(&shown, now, FLIGHT_POSITION_STALE_S);
    flight_availability traffic_state = flight_traffic_status(&shown, now);
    if (map && shown_valid && traffic_state != FLIGHT_UNAVAILABLE && shown_generation == generation) {
        double oldest = 0;
        const char *credit = flight_provider_credit_url(shown.provider);
        const char *provider = shown.provider[0] ? shown.provider : "aircraft feed";
        bool previous_area = shown_identity != current_query_identity;
        bool feed_stale = traffic_state == FLIGHT_STALE || !online || shown_range != range_tenths_nm;
        bool stale = feed_stale || previous_area;
        for (size_t i = 0; i < shown.count; ++i) {
            double age = flight_aircraft_position_age_s(&shown, &shown.aircraft[i], now);
            if (age > oldest) oldest = age;
        }
        if (shown.count == 0)
            snprintf(aircraft_status, sizeof aircraft_status, "%s | no fresh positions%s%s\n%s",
                     provider, stale ? " | stale" : "", previous_area ? " (previous area)" : "", credit);
        else
            snprintf(aircraft_status, sizeof aircraft_status,
                     "%s | oldest position %" PRId64 "s%s%s\n%zu positions%s%s\n%s",
                     provider, (int64_t)ceil(oldest), stale ? " | stale" : "",
                     shown.truncated ? " | capped" : "", shown.count,
                     shown_range != range_tenths_nm ? " (previous range)" : "",
                     previous_area ? " (previous area)" : "", credit);
        size_t alert_count = 0;
        for (size_t i = 0; i < shown.count && alert_count < FLIGHT_UI_TRACKS; ++i) {
            const flight_aircraft *a = &shown.aircraft[i];
            alert_inputs[alert_count++] = (flight_alert_input){
                .hex = a->hex, .label = a->callsign[0] ? a->callsign : a->hex, .squawk = a->squawk,
                .emergency_flag = a->emergency > FLIGHT_EMERGENCY_NONE,
                .eligible = !stale && flight_aircraft_alert_eligible(&shown, a, now)};
        }
        alert = flight_alert_scan(&alert_state, alert_inputs, alert_count, now, alert_text,
                                  sizeof alert_text, &alert_emergency, alerts);
        int64_t age_ms = esp_timer_get_time() / 1000 - shown.received_mono_ms;
        if (shown.received_mono_ms > 0 && age_ms >= 0) {
            snprintf(updated_text, sizeof updated_text, "Updated %" PRId64 " s ago%s", age_ms / 1000,
                     stale ? " (stale)" : "");
            updated = updated_text;
        }
        if (find_query[0]) {
            int best = 0;
            for (size_t i = 0; i < shown.count; ++i) {
                const flight_aircraft *a = &shown.aircraft[i];
                int score = flight_find_match(find_query, a->callsign, a->hex);
                if (score > best) {
                    best = score;
                    /* A fresh follow starts a fresh trail, not a line back to an old session. */
                    if (flight_follow_start(&follow_state, a->hex))
                        flight_trail_reset(&follow_trail, a->hex);
                    memcpy(selected, a->hex, sizeof selected);
                }
            }
            if (!best) snprintf(notice, sizeof notice, "Flight %s not in range", find_query);
            find_query[0] = 0;
        }
        for (size_t i = 0; i < shown.count && count < FLIGHT_UI_TRACKS; ++i) {
            const flight_aircraft *a = &shown.aircraft[i];
            float east, north;
            const bool emergency = flight_aircraft_alert_eligible(&shown, a, now) &&
                                   (flight_squawk_emergency(a->squawk) || a->emergency > FLIGHT_EMERGENCY_NONE);
            const bool followed = follow_state.id[0] && !strcmp(a->hex, follow_state.id);
            if (followed) {
                /* Hold the last real position across failed refreshes, previous-area
                 * responses and expired reports. Do not fabricate a fresh marker. */
                follow_live = !feed_stale && flight_aircraft_alert_eligible(&shown, a, now) &&
                              flight_follow_observe(&follow_state, a->hex, a->latitude, a->longitude);
                if (follow_live) {
                    flight_trail_add(&follow_trail, a->hex, (float)a->latitude, (float)a->longitude,
                                     esp_timer_get_time() / 1000);
                    snprintf(follow_text, sizeof follow_text, "FOLLOWING  %s", a->callsign[0] ? a->callsign : a->hex);
                } else {
                    continue;
                }
            }
            /* The followed plane stays visible whatever the altitude filter. */
            if (!flight_alt_filter_pass(alt_filter, a->altitude_known, a->altitude_ft, a->on_ground,
                                        emergency || followed))
                continue;
            if (!flight_map_project(map, a->latitude, a->longitude, &east, &north)) continue;
            tracks[count++] = (flight_ui_track){
                .id = a->hex, .label = a->callsign[0] ? a->callsign : a->hex,
                .east = east, .north = north,
                .true_heading_deg = a->true_heading_deg,
                .ground_track_deg = a->ground_track_deg,
                .true_heading_known = a->true_heading_known,
                .ground_track_known = a->ground_track_known,
                .category = a->category[0] ? a->category : NULL,
                .emergency = emergency,
            };
            /* The UI owns visibility in the current animated viewport, not home.
             * Supply detail for the selected candidate even when follow was just cleared. */
            if (!strcmp(selected, a->hex))
                flight_aircraft_detail_from_home(detail, sizeof detail, &shown, a, now, stale,
                                                 shown_range != range_tenths_nm,
                                                 map->latitude_e6 / 1e6, map->longitude_e6 / 1e6);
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
            snprintf(weather, sizeof weather, "%s %s | %s\nAge unavailable%s\n\n%s",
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
    const char *photo_source = photo && map && image_sources[0][0] ? image_sources[0] : NULL;
    const char *lights = timed && photo_source && image_sources[1][0] ? image_sources[1] : NULL;
    if (!detail[0]) selected[0] = 0;
    const bool follow_last_valid = map && follow_state.have_position &&
        flight_map_project(map, follow_state.lat, follow_state.lon, &follow_east, &follow_north);
    if (follow_state.id[0] && !follow_live)
        snprintf(follow_text, sizeof follow_text, "FOLLOW %s | STALE / WAITING", follow_state.id);
    if (follow_state.id[0] && map && !strcmp(follow_trail.hex, follow_state.id)) {
        for (unsigned i = 0; i < follow_trail.count; ++i) {
            const unsigned k = flight_trail_index(&follow_trail, i);
            float east, north;
            if (flight_map_project(map, follow_trail.lat[k], follow_trail.lon[k], &east, &north)) {
                trail_xy[trail_points][0] = east;
                trail_xy[trail_points][1] = north;
                ++trail_points;
            }
        }
    }
    char ip[16];
    if (!online) snprintf(wifi_text, sizeof wifi_text, "Wi-Fi offline");
    else if (flight_wifi_ip(ip, sizeof ip)) snprintf(wifi_text, sizeof wifi_text, "Wi-Fi connected  %s", ip);
    else snprintf(wifi_text, sizeof wifi_text, "Wi-Fi connected");
    if (now >= CORE_SOLAR_MIN_SYNCED_UTC) {
        time_t t = (time_t)now;
        struct tm utc;
        /* No time zone database on the device yet: label the clock UTC honestly. */
        if (gmtime_r(&t, &utc) && strftime(clock_text, sizeof clock_text, "%H:%M UTC", &utc))
            clock_shown = clock_text;
    }
    flight_ui_view view = {
        .wifi = wifi_text, .updated = updated, .clock = clock_shown,
        .alert = alert, .alert_emergency = alert_emergency,
        .follow = follow_text[0] ? follow_text : NULL, .follow_id = follow_state.id,
        .follow_waiting = !follow_live, .follow_last_valid = follow_last_valid,
        .follow_last_east = follow_east, .follow_last_north = follow_north,
        .trail = trail_points ? &trail_xy[0][0] : NULL,
        .trail_points = trail_points,
        .setup = atomic_load(&setup_active) ? setup_text : NULL,
        .selected_id = selected, .detail = detail,
        .status = status, .location = location, .traffic = aircraft_status, .weather = weather,
        .tracks = tracks, .track_count = count, .photo = photo_source, .lights = lights,
        .darkness = timed ? (lv_opa_t)((1.0 - solar.lighting.day) * 255.0) : 0,
        .lights_opacity = lights ? (lv_opa_t)(solar.lighting.lights * 255.0) : 0,
        .map_status = photo_source ? (lights ? FLIGHT_PHOTO_CREDIT " | NASA VIIRS"
                                            : FLIGHT_PHOTO_CREDIT " | Night layer unavailable")
                                   : cache_ready ? "Aerial imagery unavailable" : "Onboard map cache unavailable"
    };
    if (bsp_display_lock(100)) {
        flight_ui_restore(ui, range_tenths_nm, photo, theme);
        flight_ui_set_alerts(ui, alerts);
        flight_ui_set_alt_filter(ui, alt_filter);
        if (ring_rgb & FLIGHT_COLOR_CUSTOM_FLAG) flight_ui_set_ring_rgb(ui, ring_rgb & FLIGHT_COLOR_RGB_MASK);
        else flight_ui_set_ring_color(ui, ring_color);
        /* Layers are fetched around the follow view while following (FC-26). */
        rain_layer_update(&view, ui, flight_ui_rain_enabled(ui), map, generation, now,
                          online && now >= CORE_SOLAR_MIN_SYNCED_UTC);
        wx_layer_update(ui, map, generation, now, online && now >= CORE_SOLAR_MIN_SYNCED_UTC,
                        view.follow && *view.follow);
        sectional_layer_update(ui, map, generation, online && now >= CORE_SOLAR_MIN_SYNCED_UTC,
                               view.follow && *view.follow);
        if (!flight_ui_render(ui, &view)) selected[0] = 0;
#if CONFIG_FLIGHT_FRESHNESS_TELEMETRY
        int64_t submitted_us = esp_timer_get_time();
        bool current = map && shown_valid && traffic_state != FLIGHT_UNAVAILABLE &&
                       shown_generation == generation && shown_range == range_tenths_nm &&
                       shown_identity == current_query_identity &&
                       shown.received_mono_ms == shown_timing.received_us / 1000;
        flight_freshness_sample sample;
        bool log_freshness = flight_freshness_observe(
            &freshness_tracker, current ? shown_timing : (flight_freshness_marks){0},
            submitted_us, &sample);
        flight_flush_observation flush;
        bool log_flush = flight_flush_take(&flush_tracker, &flush);
        flight_flush_arm(&flush_tracker, log_freshness ? submitted_us : 0);
#endif
        bsp_display_unlock();
#if CONFIG_FLIGHT_FRESHNESS_TELEMETRY
        if (log_flush) {
            ESP_LOGI("flight_timing", "ui_submit_mono_us=%" PRId64
                     " submit_to_next_last_flush_return_us=%" PRId64
                     " next_last_flush_callback_us=%" PRId64,
                     flush.submitted_us, flush.last_callback_returned_us - flush.submitted_us,
                     flush.last_callback_returned_us - flush.last_callback_started_us);
        }
        if (log_freshness) {
            int64_t oldest_provider_age_ms = -1;
            for (size_t i = 0; i < shown.count; ++i) {
                int64_t age_ms = (int64_t)ceil(shown.aircraft[i].position_age_s * 1000.0);
                if (age_ms > oldest_provider_age_ms) oldest_provider_age_ms = age_ms;
            }
            ESP_LOGI("flight_timing", "ui_submit_mono_us=%" PRId64 " provider=%s snapshot_positions=%zu "
                     "oldest_provider_age_ms=%" PRId64 " https_us=%" PRId64
                     " receipt_to_publication_us=%" PRId64 " publication_to_ui_submit_us=%" PRId64
                     " ui_submit_interval_us=%" PRId64 " snapshot_submit_interval_us=%" PRId64,
                     submitted_us, shown.provider, shown.count, oldest_provider_age_ms, sample.https_us,
                     sample.receipt_to_publication_us, sample.publication_to_ui_submit_us,
                     sample.ui_submit_interval_us, sample.snapshot_submit_interval_us);
        }
#endif
        return true;
    }
    return false;
}

static int64_t netdiag_clock_ms(void) { return esp_timer_get_time() / 1000; }
static void netdiag_log(const char *line) { ESP_LOGW("flight_netdiag", "%s", line); }

static void start_wifi(void *arg)
{
    (void)arg;
    /* D11a: serial-log every link and hosted-transport transition with a
       monotonic timestamp; the boot reset reason anchors C6/P4 reset triage. */
    flight_netdiag_init(netdiag_clock_ms, netdiag_log);
    flight_netdiag_record(FLIGHT_NETDIAG_BOOT_RESET, (int)esp_reset_reason(),
                          FLIGHT_NETDIAG_NO_RSSI, NULL, 0);
    esp_err_t err = flight_wifi_start();
    atomic_store(&wifi_ready, err == ESP_OK);
    if (err != ESP_OK) ESP_LOGW("flight", "Wi-Fi startup failed: %s", esp_err_to_name(err));
    /* First boot: no stored Wi-Fi or no home yet. Offer phone setup over a SoftAP. */
    if (err == ESP_OK && (!flight_wifi_saved() || !home.have_home)) {
        /* The app task composes the setup text (with any lookup status) once it sees setup_active. */
        if (flight_setup_portal_start(setup_submit, setup_ap, sizeof setup_ap, setup_pass, sizeof setup_pass))
            atomic_store(&setup_active, true);
    }
    vTaskDelete(NULL);
}

/* Keep transient JSON trees out of internal RAM needed by TLS and Wi-Fi. */
static void *json_alloc(size_t bytes)
{
    return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

void app_main(void)
{
    cJSON_Hooks hooks = {.malloc_fn = json_alloc, .free_fn = free};
    cJSON_InitHooks(&hooks);
    if (nvs_flash_init() == ESP_OK) {
        if (core_loc_nvs_open(&storage) == ESP_OK)
            core_loc_init(&home, core_loc_nvs_ops(&storage));
        if (nvs_open("flight_ui", NVS_READWRITE, &settings) == ESP_OK) {
            settings_open = true;
            uint16_t saved_range = 0;
            uint8_t saved_theme = 0, saved_photo = 0;
            uint8_t saved_ring_color = FLIGHT_RING_WHITE;

            esp_err_t range_status = nvs_get_u16(settings, "range_t10", &saved_range);
            nvs_get_u8(settings, "theme", &saved_theme);
            nvs_get_u8(settings, "photo", &saved_photo);
            uint8_t saved_alerts = FLIGHT_ALERTS_DEFAULT;
            /* Absent before the restyle: both alert kinds stay on. */
            if (nvs_get_u8(settings, "alerts", &saved_alerts) == ESP_OK)
                alerts = saved_alerts & FLIGHT_ALERTS_DEFAULT;
            uint8_t saved_alt_filter = FLIGHT_ALT_ALL;
            if (nvs_get_u8(settings, "alt_filter", &saved_alt_filter) == ESP_OK &&
                saved_alt_filter < FLIGHT_ALT_FILTER_COUNT)
                alt_filter = saved_alt_filter;
            nvs_get_u8(settings, "ring_color", &saved_ring_color);
            uint32_t saved_ring_rgb = 0;
            /* Absent on pre-D16 records; any unknown bit falls back to the preset. */
            if (nvs_get_u32(settings, "ring_rgb", &saved_ring_rgb) == ESP_OK &&
                (saved_ring_rgb & FLIGHT_COLOR_CUSTOM_FLAG) &&
                !(saved_ring_rgb & ~(FLIGHT_COLOR_CUSTOM_FLAG | FLIGHT_COLOR_RGB_MASK)))
                ring_rgb = saved_ring_rgb;
            restore_stations();
            {
                /* An address saved during setup (or from the phone) that has not resolved yet. */
                char saved_query[FLIGHT_GEOCODE_QUERY_MAX * 2] = "", clean[FLIGHT_GEOCODE_QUERY_MAX];
                size_t query_size = sizeof saved_query;
                double unused_lat, unused_lon;
                esp_err_t query_status = nvs_get_str(settings, "home_query", saved_query, &query_size);
                if (query_status == ESP_OK &&
                    flight_location_classify(saved_query, &unused_lat, &unused_lon, clean, sizeof clean) ==
                        FLIGHT_LOCATION_QUERY) {
                    set_home_query(clean);
                    snprintf(home_status, sizeof home_status, "Looking up \"%s\" once the display is on Wi-Fi.",
                             clean);
                    flight_phone_set_home_status(home_status, false, true);
                } else if (query_status != ESP_ERR_NVS_NOT_FOUND) {
                    store_home_query("");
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
    display_wake = xSemaphoreCreateBinary();
    /* Match the pinned 7B BSP defaults except for the LVGL task stack.
     * Flash-backed JPEG decoding nests FatFS calls inside the draw task. */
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
    ui = flight_ui_create(lv_display_get_screen_active(display), ui_action, NULL);
    if (ui) {
        flight_ui_restore(ui, range_tenths_nm, photo, theme);
        flight_ui_set_ring_color(ui, ring_color);
#if CONFIG_FLIGHT_FRESHNESS_TELEMETRY
        lv_display_add_event_cb(display, last_flush_event, LV_EVENT_FLUSH_START, NULL);
        lv_display_add_event_cb(display, last_flush_event, LV_EVENT_FLUSH_FINISH, NULL);
#endif
    }
    bsp_display_unlock();
    if (!ui) return;
    bsp_display_backlight_on();
    /* The partition contains only replaceable provider imagery, never settings. */
    const esp_vfs_fat_mount_config_t cache_config = {
        .format_if_mount_failed = true, .max_files = 6, .allocation_unit_size = 4096,
    };
    cache_ready = esp_vfs_fat_spiflash_mount_rw_wl(CACHE_DIR, "mapcache", &cache_config, &cache_wl) == ESP_OK;
    ESP_LOGI("flight", "UI ready, home=%s, onboard map cache=%s", core_boot_name(home.boot),
             cache_ready ? "mounted" : "unavailable");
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
    bool defer_image = false;
    for (;;) {
        command cmd;
        if (wait_for_display(&cmd))
            handle_command(&cmd);
        if (restart_at_s && esp_timer_get_time() / 1000000 >= restart_at_s) esp_restart();
        if (atomic_load(&setup_active) && !setup_text[0]) {
            compose_setup_text();
            /* A pending address loaded at boot: show its status on the setup page too. */
            if (home_status[0]) flight_setup_portal_set_message(home_status, false);
        }
        uint32_t generation = 0;
        flight_map map;
        core_geo_t saved;
        bool located = core_loc_get_home(&home, &saved, &generation) &&
                       flight_map_init(&map, home.home.lat_e6, home.home.lon_e6, range_tenths_nm);
        int64_t now = time(NULL);
        int64_t monotonic = esp_timer_get_time() / 1000000;
        bool online = flight_wifi_online() && now >= CORE_SOLAR_MIN_SYNCED_UTC;
        if (phone_expires && (!flight_wifi_online() || monotonic >= phone_expires ||
                              !flight_phone_address_current())) {
            flight_phone_stop();
            phone_expires = 0;
        }
        if (last_generation != generation || last_range != range_tenths_nm) {
            memset(image_sources, 0, sizeof image_sources);
            last_generation = generation;
            last_range = range_tenths_nm;
        }
        bool rendered = draw(located ? &map : NULL, generation, now);
        if (traffic_lock && xSemaphoreTake(traffic_lock, pdMS_TO_TICKS(20)) == pdTRUE) {
            bool expedite = traffic_expedite_pending || traffic_fix.expedite;
            flight_map query_map = located ? flight_follow_query_map(&follow_query, &follow_state,
                                                                     &map, generation) : (flight_map){0};
            unsigned radius_nm = located ? flight_follow_query_radius_nm(&follow_query, &query_map) : 0;
            traffic_expedite_pending = false;
            /* The follow query centre never writes Home. The existing feed identity
               rejects replies from obsolete areas, and provider quotas/caps remain intact. */
            uint32_t old_identity = traffic_fix.identity;
            flight_feed_fix_publish(&traffic_fix, query_map.latitude_e6, query_map.longitude_e6, generation,
                                    range_tenths_nm, located && radius_nm > 0, online);
            traffic_fix.query_nm = radius_nm ? flight_feed_query_radius_nm(radius_nm) : 0;
            if (expedite || old_identity != traffic_fix.identity) traffic_fix.expedite = true;
            xSemaphoreGive(traffic_lock);
        }
        /* A pending home address resolves before any map or weather work needs the home. */
        if (rendered && !redraw_pending() && online && refresh_home_query(monotonic)) continue;
        /* At most one foreground HTTPS exchange between draws. Alternate
           image attempts with weather opportunities even when the flash cache is unavailable. */
        if (!rendered || redraw_pending()) continue;
        if (located && online && refresh_nearest(saved, monotonic, now)) continue;
        defer_image = located && refresh_map(&map, monotonic, online && !defer_image);
        if (online && !defer_image && !redraw_pending()) refresh_weather(monotonic, now);
    }
}
