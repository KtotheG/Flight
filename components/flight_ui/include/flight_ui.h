#ifndef FLIGHT_UI_H
#define FLIGHT_UI_H

#include "lvgl.h"
#include <stdbool.h>
#include <stddef.h>

#define FLIGHT_UI_WIDTH 1024
#define FLIGHT_UI_HEIGHT 600
#define FLIGHT_UI_TRACKS 64
#define FLIGHT_PHOTO_CREDIT "Sentinel-2 cloudless (s2maps.eu) by EOX IT Services GmbH\n" \
                            "Contains modified Copernicus Sentinel data 2024"

typedef enum {
    FLIGHT_UI_RANGE, FLIGHT_UI_MODE, FLIGHT_UI_THEME, FLIGHT_UI_TRACK,
    FLIGHT_UI_STATION, FLIGHT_UI_WEATHER, FLIGHT_UI_RELOCATE, FLIGHT_UI_WIFI,
    FLIGHT_UI_FAVORITE, FLIGHT_UI_PHONE, FLIGHT_UI_RING_COLOR
} flight_ui_action;

typedef struct {
    const char *id;
    const char *label;
    /* East and north offsets in units of the selected radius. */
    float east;
    float north;
} flight_ui_track;

typedef struct {
    const char *status;
    const char *location;
    const char *traffic;
    const char *weather;
    const char *map_status;
    const void *photo;
    const void *lights;
    const lv_image_dsc_t *rain;
    const char *rain_status;
    lv_opa_t darkness;
    lv_opa_t lights_opacity;
    const flight_ui_track *tracks;
    size_t track_count;
} flight_ui_view;

typedef enum {
    FLIGHT_RING_WHITE, FLIGHT_RING_CYAN, FLIGHT_RING_GREEN, FLIGHT_RING_AMBER,
    FLIGHT_RING_COLOR_COUNT
} flight_ring_color;

typedef void (*flight_ui_dispatch)(flight_ui_action action, unsigned value,
                                   const char *text, void *context);

typedef struct flight_ui flight_ui;

/* Create and update from the LVGL thread or under the board's display lock.
   Snapshot text and file paths are copied. Image descriptors remain borrowed until replaced. */
flight_ui *flight_ui_create(lv_obj_t *screen, flight_ui_dispatch dispatch, void *context);
void flight_ui_render(flight_ui *ui, const flight_ui_view *view);
/* Range values use tenths of a nautical mile (25 means 2.5 NM). */
void flight_ui_restore(flight_ui *ui, unsigned range_tenths_nm, bool photo_mode, unsigned theme);
void flight_ui_set_ring_color(flight_ui *ui, unsigned color);
#ifdef FLIGHT_FRAME_TRIAL
lv_obj_t *flight_ui_trial_rain(flight_ui *ui);
lv_obj_t *flight_ui_trial_marker(flight_ui *ui, size_t index);
#endif
bool flight_ui_rain_enabled(const flight_ui *ui);
void flight_ui_destroy(flight_ui *ui);

#endif
