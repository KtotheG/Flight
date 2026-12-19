#ifndef FLIGHT_UI_H
#define FLIGHT_UI_H

#include "lvgl.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FLIGHT_UI_WIDTH 1024
#define FLIGHT_UI_HEIGHT 600
#define FLIGHT_UI_TRACKS 64
#define FLIGHT_PHOTO_CREDIT "Sentinel-2 cloudless (s2maps.eu) by EOX IT Services GmbH\n" \
                            "Contains modified Copernicus Sentinel data 2024"

typedef enum {
    FLIGHT_UI_RANGE, FLIGHT_UI_MODE, FLIGHT_UI_THEME, FLIGHT_UI_TRACK,
    FLIGHT_UI_STATION, FLIGHT_UI_WEATHER, FLIGHT_UI_RELOCATE, FLIGHT_UI_WIFI,
    FLIGHT_UI_FAVORITE, FLIGHT_UI_PHONE, FLIGHT_UI_RING_COLOR,
    /* D16: value carries a custom 0xRRGGBB accent. Appended; existing values unchanged. */
    FLIGHT_UI_RING_RGB,
    /* Restyle (2026-12-14). Appended. value: bit0 new-aircraft notices, bit1 emergency banner. */
    FLIGHT_UI_ALERTS,
    /* Appended 2026-12-14. ALT_FILTER value: FLIGHT_ALT_* (flight_symbol.h).
       FIND text: callsign, flight number or ICAO hex typed by the user. */
    FLIGHT_UI_ALT_FILTER, FLIGHT_UI_FIND, FLIGHT_UI_FOLLOW_STOP
} flight_ui_action;

typedef struct {
    const char *id;
    const char *label;
    /* East and north offsets in units of the selected radius. */
    float east;
    float north;
    /* Bearings are clockwise from true north, valid only when marked known. */
    float true_heading_deg;
    float ground_track_deg;
    bool true_heading_known;
    bool ground_track_known;
    /* Appended 2026-12-14. ADS-B emitter category "A0".."C7" or NULL/"" (draws the
       original silhouette). emergency draws the symbol red. */
    const char *category;
    bool emergency;
} flight_ui_track;

typedef struct {
    const char *status;
    const char *location;
    const char *traffic;
    const char *weather;
    const char *map_status;
    const void *photo;
    const void *lights;
    const void *rain;
    /* Home-relative anchor (radius units) the rain raster was fetched around;
       (0, 0) for the home viewport. See flight_map_offset(). */
    float rain_anchor_east, rain_anchor_north;
    const char *rain_status;
    lv_opa_t darkness;
    lv_opa_t lights_opacity;
    const flight_ui_track *tracks;
    size_t track_count;
    /* Fresh selection only. Clear both when the position expires.
       FLIGHT_UI_TRACK carries a six-character ID or "" to close. */
    const char *selected_id;
    const char *detail;
    /* Appended 2026-12-14 (restyle). NULL shows a "--" placeholder / no banner. */
    const char *wifi;     /* bottom bar, e.g. "Wi-Fi 192.168.1.20" */
    const char *updated;  /* bottom bar, e.g. "Updated 3 s ago" */
    const char *clock;    /* bottom bar, local time */
    const char *alert;    /* banner text from flight_alert_scan() */
    bool alert_emergency; /* red banner */
    /* Appended 2026-12-14 (find/follow). trail: trail_points (east, north) pairs in
       units of the selected radius, oldest first; copied (max FLIGHT_UI_TRAIL_POINTS). */
    const char *follow;   /* e.g. "FOLLOWING SWA1423", NULL hides the chip */
    const float *trail;
    size_t trail_points;
    /* Appended 2026-12-14 (first-boot setup): instructions card, NULL hides it. */
    const char *setup;
    /* Explicit follow intent, independent of selected_id / detail. */
    const char *follow_id;
    bool follow_waiting, follow_last_valid;
    float follow_last_east, follow_last_north;
} flight_ui_view;

#define FLIGHT_UI_TRAIL_POINTS 128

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
/* Shared by selection lifetime and marker rendering. Projection alone
 * does not clip aircraft from a previous, wider range. */
bool flight_ui_in_view(float east, float north, bool photo);
/* Return whether the selected track survived clipping in the displayed map. */
bool flight_ui_render(flight_ui *ui, const flight_ui_view *view);
/* Range values use tenths of a nautical mile (25 means 2.5 NM). */
void flight_ui_restore(flight_ui *ui, unsigned range_tenths_nm, bool photo_mode, unsigned theme);
void flight_ui_set_ring_color(flight_ui *ui, unsigned color);
/* Custom accent from the HSV picker or phone; clears the preset selection. */
void flight_ui_set_ring_rgb(flight_ui *ui, uint32_t rgb);
bool flight_ui_rain_enabled(const flight_ui *ui);
/* FLIGHT_ALERTS_* bits (flight_symbol.h). Default both on. */
void flight_ui_set_alerts(flight_ui *ui, unsigned alerts);
/* FLIGHT_ALT_* index; shown in the legend and the bottom bar. */
void flight_ui_set_alt_filter(flight_ui *ui, unsigned filter);
void flight_ui_destroy(flight_ui *ui);
/* FC-23 extra weather layers (2026-12-17). Samples are HOME-relative radius units,
   like tracks, and are drawn through flight_view_project() with the current follow
   view centre, so every layer pans with the map. Copied by the UI. */
#define FLIGHT_UI_WX_CELLS 104
#define FLIGHT_UI_WX_AIRPORTS 32
typedef struct {
    float east, north;
    float temp_f, wind_kt, wind_from_deg, cloud_pct, precip_mm;
    bool temp_valid, wind_valid, cloud_valid, precip_valid;
} flight_ui_wx_cell;
typedef struct {
    char id[5];
    float east, north;
    uint8_t category; /* 0 unknown, 1 VFR, 2 MVFR, 3 IFR, 4 LIFR */
} flight_ui_wx_airport;
enum {
    FLIGHT_WX_LAYER_WIND = 1u << 0, FLIGHT_WX_LAYER_CLOUD = 1u << 1,
    FLIGHT_WX_LAYER_PRECIP = 1u << 2, FLIGHT_WX_LAYER_TEMP = 1u << 3,
    FLIGHT_WX_LAYER_CATEGORY = 1u << 4, FLIGHT_WX_LAYER_SECTIONAL = 1u << 5
};
/* Replace the weather samples (counts are clamped to the maxima). NULL/0 clears. */
void flight_ui_set_wx_grid(flight_ui *ui, const flight_ui_wx_cell *cells, size_t count);
void flight_ui_set_wx_airports(flight_ui *ui, const flight_ui_wx_airport *airports, size_t count);
/* Status line for the enabled extra layers (e.g. attribution / STALE), NULL hides it. */
void flight_ui_set_wx_status(flight_ui *ui, const char *status);
/* FLIGHT_WX_LAYER_* bits currently enabled by the Controls layer buttons. */
unsigned flight_ui_wx_layers(const flight_ui *ui);
void flight_ui_set_wx_layers(flight_ui *ui, unsigned layers);
/* Full-screen raster (FAA sectional composite), borrowed like view->rain, fetched
   around a home-relative anchor ((0, 0) = home viewport; see flight_map_offset()).
   Placed with flight_view_anchored_shift() so it pans with the follow camera. NULL hides. */
void flight_ui_set_sectional(flight_ui *ui, const void *image, float anchor_east,
                             float anchor_north);

/* Follow view (2026-12-15): current view centre, home-relative radius units, (0,0) at home.
   Layers drawn outside flight_ui (weather overlays) must place points with
   flight_view_project(..., east, north) from flight_map.h using this centre, and shift
   full-screen raster layers with flight_view_layer_shift(). */
void flight_ui_get_view(const flight_ui *ui, float *east, float *north);
/* Where the follow camera is easing to (the followed aircraft; home when not
   following). Fetched layers anchor here so a recentred raster lands where the
   view settles instead of where it was when the fetch started. */
void flight_ui_get_view_target(const flight_ui *ui, float *east, float *north);

#endif
