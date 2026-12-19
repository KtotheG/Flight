#include "flight_ui.h"
#include "aircraft_mask.h"
#include "src/draw/lv_image_decoder_private.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "flight_color.h"
#include "flight_symbol.h"
#include "flight_map.h"
#include <stdlib.h>

/* Restyle palette: dark navy chrome, thin cyan accent lines. */
#define UI_NAVY 0x0a1628
#define UI_NAVY2 0x10233a
#define UI_CYAN 0x22d3ee
#define UI_TEXT 0xd8f3ff
#define UI_RED 0xe02424

enum {
    SWEEP_REVOLUTION_MS = 6000,
    SWEEP_FRAME_MS = 40,
    SWEEP_TRAIL_SEGMENTS = 15,
    SWEEP_SEGMENT_DEGREES = 4,
    RING_WIDTH = 3,
    MARKER_WIDTH = 94,
    MARKER_HEIGHT = 66,
    MARKER_ANCHOR_Y = 26,
    AIRCRAFT_MIN_SPAN = 12,
    AIRCRAFT_MAX_SPAN = 40,
    AIRCRAFT_REFERENCE_SPAN = 25,
    AIRCRAFT_REFERENCE_RANGE = 250,
    BEARING_UNKNOWN = -1
};

/* Values are tenths of an NM, matching FLIGHT_UI_RANGE. */
static const unsigned ranges[] = {10, 25, 50, 100, 250, 300, 400, 500, 1000};

static void format_range(char *out, size_t size, unsigned tenths)
{
    if (tenths % 10) snprintf(out, size, "%u.%u NM radius", tenths / 10, tenths % 10);
    else snprintf(out, size, "%u NM radius", tenths / 10);
}

static const struct {
    const char *name;
    uint32_t rgb;
} ring_colors[FLIGHT_RING_COLOR_COUNT] = {
    [FLIGHT_RING_WHITE] = {"White", 0xffffff},
    [FLIGHT_RING_CYAN] = {"Cyan", 0x55eaff},
    [FLIGHT_RING_GREEN] = {"Green", 0x8cff7e},
    [FLIGHT_RING_AMBER] = {"Amber", 0xffc45b}
};

typedef struct {
    lv_obj_t *button;
    lv_obj_t *label;
    char id[7];
    int16_t bearing;
    unsigned span;
    lv_color_t color;
    bool pressed;
    uint8_t symbol;
    bool emergency;
    float east, north; /* home-relative, re-placed while the follow view pans */
    bool present;      /* slot holds a drawable track (ignoring the viewport) */
    bool shown;
} track_marker;

/* Glide of one aircraft between successive feed positions. Feed positions arrive in
 * steps (about once per second); drawing them directly makes every aircraft hop.
 * The drawn position travels in a straight line from where it was when the latest
 * position arrived to that latest position over one update interval, so it moves
 * at constant speed about one update behind the feed, stays continuous when a new
 * position arrives, and holds at the latest report when the feed is late. */
typedef struct {
    char id[7];
    bool used, have_prev;
    bool current; /* reported in the snapshot being rendered */
    float rep_east, rep_north;     /* latest reported position */
    float prev_east, prev_north;   /* previous distinct reported position */
    float from_east, from_north;   /* drawn position when the latest report arrived */
    float vel_east, vel_north;     /* radius units per ms */
    float east, north;             /* drawn position */
    uint32_t rep_ms, prev_ms, seen_ms;
    uint32_t interval_ms;
} track_motion;

struct flight_ui {
    flight_ui_dispatch dispatch;
    void *context;
    lv_obj_t *root;
    lv_obj_t *map;
    lv_obj_t *rain, *rain_status, *rain_button;
    unsigned rain_level;
    lv_obj_t *photo;
    lv_obj_t *darkness;
    lv_obj_t *lights;
    lv_obj_t *rings[3];
    lv_obj_t *sweep;
    lv_timer_t *sweep_timer;
    uint32_t sweep_tick;
    uint32_t sweep_phase_ms;
    lv_point_precise_t sweep_tips[SWEEP_TRAIL_SEGMENTS + 1];
    lv_obj_t *map_status;
    lv_obj_t *status;
    lv_obj_t *location;
    lv_obj_t *traffic;
    lv_obj_t *weather_panel;
    lv_obj_t *detail_panel, *detail_close;
    lv_obj_t *detail_title;
    lv_obj_t *detail;
    lv_obj_t *detail_source;
    char selected_id[7];
    bool detail_left;
    lv_obj_t *header;
    lv_obj_t *toolbar;
    lv_obj_t *controls;
    lv_obj_t *weather;
    lv_obj_t *station;
    lv_obj_t *keyboard;
    lv_obj_t *range_label;
    lv_obj_t *mode_label;
    lv_obj_t *confirm;
    lv_obj_t *settings;
    lv_obj_t *ring_options[FLIGHT_RING_COLOR_COUNT];
    lv_obj_t *hue, *sat, *val, *preview;
    int32_t custom_rgb; /* -1 while a preset is active */
    track_marker track[FLIGHT_UI_TRACKS];
    unsigned range_index;
    unsigned theme;
    bool photo_mode;
    /* Photo mode with no usable imagery: draw a scale-true vector basemap instead of a blank panel. */
    bool basemap;
    /* Night lights are upsampled once (bicubic) into this buffer instead of being stretched every frame. */
    lv_draw_buf_t *lights_buf;
    char lights_path[96];
    /* Night composite: darkened, blue-tinted sharp day photo plus the smoothed VIIRS glow, built at runtime. */
    lv_draw_buf_t *night_buf;
    const void *photo_src;
    const void *night_lights;
    char photo_key[128], lights_key[128];
    lv_opa_t night_darkness, night_glow;
    bool night_active;
    /* A failed build is not retried until the photo, lights or lighting values change. */
    bool night_failed;
    const void *failed_photo, *failed_lights;
    char failed_photo_key[128], failed_lights_key[128];
    lv_opa_t failed_darkness, failed_glow;
    /* Test hook: counts composite build attempts. */
    unsigned night_builds;
    /* Restyle chrome (appended after every original root child). */
    lv_obj_t *topbar, *top_range, *alert_toggle, *emrg_toggle, *wx_toggle;
    lv_obj_t *bottom, *bottom_wifi, *bottom_age, *bottom_clock, *bottom_range;
    lv_obj_t *compass[4], *ring_labels[3];
    lv_obj_t *legend, *banner;
    unsigned alerts;
    /* Feature 2 / 3 */
    lv_obj_t *range_buttons, *alt_buttons;
    unsigned alt_filter;
    lv_obj_t *find, *find_text, *follow_chip, *trail_layer, *setup_card;
    float trail[FLIGHT_UI_TRAIL_POINTS][2];
    size_t trail_count;
    /* Follow view: current and target view centre, home-relative radius units. */
    float view_east, view_north, target_east, target_north;
    int shift_x, shift_y;
    bool shift_valid;
    lv_timer_t *view_timer;
    bool view_photo;
    /* FC-23 extra weather layers + FC-25 sectional (2026-12-17). */
    lv_obj_t *sectional, *wx_layer, *wx_status, *layers_panel, *layer_buttons[6];
    unsigned wx_layers;
    flight_ui_wx_cell wx_cells[FLIGHT_UI_WX_CELLS];
    size_t wx_cell_count;
    flight_ui_wx_airport wx_airports[FLIGHT_UI_WX_AIRPORTS];
    size_t wx_airport_count;
    const void *sectional_src;
    /* Anchors of the borrowed rain and sectional rasters (home-relative radius units). */
    float rain_anchor_east, rain_anchor_north, sectional_anchor_east, sectional_anchor_north;
    /* Smooth follow (2026-12-17): per-aircraft glide between feed updates, keyed by ID. */
    track_motion motion[FLIGHT_UI_TRACKS];
    bool following;
    bool follow_waiting; /* no live report; hold the last real position */
    bool follow_locked;   /* camera has acquired the followed aircraft and tracks it exactly */
    char follow_id[7];
    unsigned motion_range;
    uint32_t acquire_ms;  /* when the current follow acquisition started */
    float acquire_east, acquire_north; /* camera centre when it started */
};

static lv_obj_t *at(lv_obj_t *object, int x, int y, int w, int h)
{
    lv_obj_set_align(object, LV_ALIGN_TOP_LEFT);
    lv_obj_set_pos(object, x, y);
    lv_obj_set_size(object, w, h);
    return object;
}

static lv_obj_t *label(lv_obj_t *parent, int x, int y, int w, const char *text)
{
    lv_obj_t *result = lv_label_create(parent);
    lv_obj_set_pos(result, x, y);
    lv_obj_set_width(result, w);
    lv_label_set_text(result, text);
    return result;
}

static lv_obj_t *panel(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *result = at(lv_obj_create(parent), x, y, w, h);
    lv_obj_set_style_pad_all(result, 0, 0);
    lv_obj_set_style_border_width(result, 0, 0);
    lv_obj_remove_flag(result, LV_OBJ_FLAG_SCROLLABLE);
    return result;
}

static lv_obj_t *button(lv_obj_t *parent, int x, int y, int w, const char *text,
                        lv_event_cb_t callback, flight_ui *ui)
{
    lv_obj_t *result = at(lv_button_create(parent), x, y, w, 42);
    lv_obj_set_style_bg_color(result, lv_color_hex(UI_NAVY2), 0);
    lv_obj_set_style_border_color(result, lv_color_hex(UI_CYAN), 0);
    lv_obj_set_style_border_width(result, 1, 0);
    lv_obj_set_style_radius(result, 4, 0);
    lv_obj_set_style_shadow_width(result, 0, 0);
    lv_obj_set_style_text_color(result, lv_color_hex(UI_TEXT), 0);
    lv_obj_center(label(result, 0, 0, LV_SIZE_CONTENT, text));
    lv_obj_add_event_cb(result, callback, LV_EVENT_CLICKED, ui);
    return result;
}

static void emit(flight_ui *ui, flight_ui_action action, unsigned value, const char *text)
{
    if (ui->dispatch) ui->dispatch(action, value, text, ui->context);
}

static void chrome(lv_obj_t *obj, lv_opa_t opa)
{
    lv_obj_set_style_bg_color(obj, lv_color_hex(UI_NAVY), 0);
    lv_obj_set_style_bg_opa(obj, opa, 0);
    lv_obj_set_style_border_color(obj, lv_color_hex(UI_CYAN), 0);
    lv_obj_set_style_border_width(obj, 1, 0);
    lv_obj_set_style_radius(obj, 4, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(UI_TEXT), 0);
}

static void update_range_text(flight_ui *ui);

static void visible(lv_obj_t *obj, bool show)
{
    if (show) lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

static void draw_sweep(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(ui->sweep, &area);
    lv_point_precise_t center = {area.x1 + FLIGHT_UI_WIDTH / 2 + ui->shift_x,
                                 area.y1 + FLIGHT_UI_HEIGHT / 2 + ui->shift_y};
    lv_point_precise_t tips[SWEEP_TRAIL_SEGMENTS + 1];
    for (unsigned i = 0; i <= SWEEP_TRAIL_SEGMENTS; ++i) {
        tips[i] = (lv_point_precise_t){center.x + ui->sweep_tips[i].x, center.y + ui->sweep_tips[i].y};
    }

    lv_color_t color = lv_obj_get_style_border_color(ui->rings[0], LV_PART_MAIN);
    lv_draw_triangle_dsc_t trail;
    lv_draw_triangle_dsc_init(&trail);
    trail.color = color;
    trail.p[0] = center;
    for (unsigned i = SWEEP_TRAIL_SEGMENTS; i > 0; --i) {
        unsigned strength = SWEEP_TRAIL_SEGMENTS - i + 1;
        trail.opa = 100 * strength * strength / (SWEEP_TRAIL_SEGMENTS * SWEEP_TRAIL_SEGMENTS);
        if (trail.opa < LV_OPA_MIN) continue;
        trail.p[1] = tips[i - 1];
        trail.p[2] = tips[i];
        lv_draw_triangle(layer, &trail);
    }

    lv_draw_line_dsc_t beam;
    lv_draw_line_dsc_init(&beam);
    beam.color = color;
    beam.width = RING_WIDTH;
    beam.p1 = center;
    beam.p2 = tips[0];
    lv_draw_line(layer, &beam);
}

static void update_sweep(lv_timer_t *timer)
{
    flight_ui *ui = lv_timer_get_user_data(timer);
    ui->sweep_phase_ms = (ui->sweep_phase_ms + lv_tick_elaps(ui->sweep_tick)) % SWEEP_REVOLUTION_MS;
    ui->sweep_tick = lv_tick_get();
    int angle = 360 * ui->sweep_phase_ms / SWEEP_REVOLUTION_MS;
    lv_area_t area;
    lv_obj_get_coords(ui->sweep, &area);
    int center_x = area.x1 + FLIGHT_UI_WIDTH / 2 + ui->shift_x;
    int center_y = area.y1 + FLIGHT_UI_HEIGHT / 2 + ui->shift_y;
    lv_area_t dirty = {center_x, center_y, center_x, center_y};

    /* Redraw only the swept region, including the previous frame. */
    int radius = FLIGHT_UI_HEIGHT / 2 - RING_WIDTH;
    for (unsigned i = 0; i <= SWEEP_TRAIL_SEGMENTS; ++i) {
        int bearing = angle - (int)i * SWEEP_SEGMENT_DEGREES;
        lv_point_precise_t next = {
            radius * lv_trigo_sin(bearing) / LV_TRIGO_SIN_MAX,
            -radius * lv_trigo_sin(bearing + 90) / LV_TRIGO_SIN_MAX
        };
        lv_point_precise_t previous = ui->sweep_tips[i];
        dirty.x1 = LV_MIN(dirty.x1, center_x + LV_MIN(previous.x, next.x));
        dirty.y1 = LV_MIN(dirty.y1, center_y + LV_MIN(previous.y, next.y));
        dirty.x2 = LV_MAX(dirty.x2, center_x + LV_MAX(previous.x, next.x));
        dirty.y2 = LV_MAX(dirty.y2, center_y + LV_MAX(previous.y, next.y));
        ui->sweep_tips[i] = next;
    }
    lv_area_increase(&dirty, RING_WIDTH, RING_WIDTH);
    lv_obj_invalidate_area(ui->sweep, &dirty);
}


/* ---- Vector fallback basemap -------------------------------------------------
 * Used in photo mode when no aerial imagery can be shown (no cache, download pending, bad file).
 * Everything is drawn from the ring geometry, so the grid is scale-true: one square is one ring step. */
enum { BASEMAP_TICK_STEP = 5, BASEMAP_MAJOR_STEP = 30 };

static void basemap_draw(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    /* Also drawn under a shifted photo while following, so the strip the imagery
     * slides away from shows the scale-true grid instead of a blank panel. */
    const bool shifted = ui->shift_x || ui->shift_y;
    if (!ui->basemap && !shifted) return;
    lv_layer_t *layer = lv_event_get_layer(event);
    const int cx = FLIGHT_UI_WIDTH / 2 + ui->shift_x, cy = FLIGHT_UI_HEIGHT / 2 + ui->shift_y,
              step = FLIGHT_UI_HEIGHT / 6;
    const int span_x = FLIGHT_UI_WIDTH / step + 2, span_y = FLIGHT_UI_HEIGHT / step + 2;
    const lv_color_t ink = lv_color_hex(ui->theme ? 0xd9c3a5 : 0x9fc7d6);
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = ink;
    line.width = 1;
    line.opa = shifted && !ui->basemap ? 80 : 34;
    for (int k = -span_x; k <= span_x; ++k) {
        line.p1.x = line.p2.x = cx + k * step;
        line.p1.y = 0; line.p2.y = FLIGHT_UI_HEIGHT;
        lv_draw_line(layer, &line);
    }
    for (int k = -span_y; k <= span_y; ++k) {
        line.p1.x = 0; line.p2.x = FLIGHT_UI_WIDTH;
        line.p1.y = line.p2.y = cy + k * step;
        lv_draw_line(layer, &line);
    }
    line.opa = 70;
    line.p1.x = cx; line.p2.x = cx; line.p1.y = 0; line.p2.y = FLIGHT_UI_HEIGHT;
    lv_draw_line(layer, &line);
    line.p1.x = 0; line.p2.x = FLIGHT_UI_WIDTH; line.p1.y = cy; line.p2.y = cy;
    lv_draw_line(layer, &line);

    /* Bearing scale just inside the outer ring: 5 degree ticks, longer every 30. */
    const int radius = FLIGHT_UI_HEIGHT / 2 - RING_WIDTH - 2;
    line.opa = 150;
    for (int bearing = 0; bearing < 360; bearing += BASEMAP_TICK_STEP) {
        int length = bearing % BASEMAP_MAJOR_STEP == 0 ? 18 : 8;
        int32_t s = lv_trigo_sin(bearing), c = lv_trigo_sin(bearing + 90);
        line.p1.x = cx + (radius * s) / LV_TRIGO_SIN_MAX;
        line.p1.y = cy - (radius * c) / LV_TRIGO_SIN_MAX;
        line.p2.x = cx + ((radius - length) * s) / LV_TRIGO_SIN_MAX;
        line.p2.y = cy - ((radius - length) * c) / LV_TRIGO_SIN_MAX;
        lv_draw_line(layer, &line);
    }
    /* Cardinals and ring distances are real widgets (compass[], ring_labels[]) so every map
     * mode shows them exactly once; the vector basemap must not draw a second set. */
}

/* ---- Smooth night lights --------------------------------------------------------
 * The VIIRS layer is about 0.5 km per pixel and GIBS serves it already resampled, so a 256x150 asset
 * covers the 1024x600 view at 4x and shows hard 2x2..4x4 pixel blocks when stretched. Fetching more
 * pixels cannot add detail, so soften it instead: one [1 2 1] blur pass per axis (twice), then a
 * cubic B-spline upsample, once per asset into an ARGB8888 buffer (no per-frame transform). */
static int16_t spline_weight[256][4];

static void spline_weights_init(void)
{
    static bool ready;
    if (ready) return;
    for (int f = 0; f < 256; ++f) {
        float t = f / 256.0f, t2 = t * t, t3 = t2 * t, u = 1.0f - t;
        float w[4] = {u * u * u / 6, (3 * t3 - 6 * t2 + 4) / 6, (-3 * t3 + 3 * t2 + 3 * t + 1) / 6, t3 / 6};
        int sum = 0;
        for (int i = 0; i < 4; ++i) {
            spline_weight[f][i] = (int16_t)lroundf(w[i] * 256.0f);
            sum += spline_weight[f][i];
        }
        spline_weight[f][1] += (int16_t)(256 - sum);
    }
    ready = true;
}

static int clamp_index(int value, int limit)
{
    return value < 0 ? 0 : value >= limit ? limit - 1 : value;
}

/* [1 2 1] / 4 along one axis of a packed RGB image; line is scratch of at least max(w, h) * 3 bytes. */
static void blur_axis(uint8_t *rgb, int w, int h, bool horizontal, uint8_t *line)
{
    const int count = horizontal ? w : h, lines = horizontal ? h : w;
    const int stride = horizontal ? 3 : w * 3, advance = horizontal ? w * 3 : 3;
    for (int l = 0; l < lines; ++l) {
        uint8_t *base = rgb + (size_t)l * advance;
        for (int i = 0; i < count; ++i)
            for (int c = 0; c < 3; ++c) {
                int a = base[clamp_index(i - 1, count) * stride + c], b = base[i * stride + c];
                int d = base[clamp_index(i + 1, count) * stride + c];
                line[i * 3 + c] = (uint8_t)((a + 2 * b + d + 2) >> 2);
            }
        for (int i = 0; i < count; ++i)
            for (int c = 0; c < 3; ++c) base[i * stride + c] = line[i * 3 + c];
    }
}

static bool smooth_lights(flight_ui *ui, const char *path)
{
    lv_image_header_t header;
    if (lv_image_decoder_get_info(path, &header) != LV_RESULT_OK || header.w < 2 || header.h < 2 ||
        FLIGHT_UI_WIDTH % header.w || FLIGHT_UI_HEIGHT % header.h ||
        FLIGHT_UI_WIDTH / header.w != FLIGHT_UI_HEIGHT / header.h ||
        FLIGHT_UI_WIDTH == (int)header.w)
        return false;
    lv_image_decoder_dsc_t dsc;
    lv_image_decoder_args_t args;
    lv_memzero(&args, sizeof args);
    args.no_cache = true;
    if (lv_image_decoder_open(&dsc, path, &args) != LV_RESULT_OK) return false;
    const lv_draw_buf_t *source = dsc.decoded;
    const int w = (int)header.w, h = (int)header.h, factor = FLIGHT_UI_WIDTH / w;
    bool ok = source && source->data && source->header.w == header.w && source->header.h == header.h &&
              (source->header.cf == LV_COLOR_FORMAT_ARGB8888 || source->header.cf == LV_COLOR_FORMAT_XRGB8888);
    uint8_t *rgb = ok ? lv_malloc((size_t)w * h * 3) : NULL;
    uint8_t *line = rgb ? lv_malloc((size_t)(w > h ? w : h) * 3) : NULL;
    lv_draw_buf_t *out = line ? lv_draw_buf_create(FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT, LV_COLOR_FORMAT_ARGB8888, 0) : NULL;
    if (!out) {
        lv_free(rgb);
        lv_free(line);
        lv_image_decoder_close(&dsc);
        return false;
    }
    for (int y = 0; y < h; ++y) {
        const uint8_t *row = source->data + (size_t)y * source->header.stride;
        for (int x = 0; x < w; ++x)
            for (int c = 0; c < 3; ++c) rgb[((size_t)y * w + x) * 3 + c] = row[x * 4 + c];
    }
    lv_image_decoder_close(&dsc);
    for (int pass = 0; pass < 2; ++pass) {
        blur_axis(rgb, w, h, true, line);
        blur_axis(rgb, w, h, false, line);
    }
    spline_weights_init();
    for (int y = 0; y < FLIGHT_UI_HEIGHT; ++y) {
        int py = ((2 * y + 1) * 256) / (2 * factor) - 128;
        const int16_t *wy = spline_weight[py & 255];
        const uint8_t *rows[4];
        for (int j = 0; j < 4; ++j) rows[j] = rgb + (size_t)clamp_index((py >> 8) - 1 + j, h) * w * 3;
        uint8_t *dst = (uint8_t *)out->data + (size_t)y * out->header.stride;
        for (int x = 0; x < FLIGHT_UI_WIDTH; ++x, dst += 4) {
            int px = ((2 * x + 1) * 256) / (2 * factor) - 128;
            const int16_t *wx = spline_weight[px & 255];
            int column[4];
            for (int i = 0; i < 4; ++i) column[i] = clamp_index((px >> 8) - 1 + i, w) * 3;
            for (int c = 0; c < 3; ++c) {
                int accum = 0;
                for (int j = 0; j < 4; ++j) {
                    const uint8_t *r = rows[j];
                    accum += wy[j] * (wx[0] * r[column[0] + c] + wx[1] * r[column[1] + c] +
                                      wx[2] * r[column[2] + c] + wx[3] * r[column[3] + c]);
                }
                dst[c] = (uint8_t)((accum + 32768) >> 16);
            }
            dst[3] = 255;
        }
    }
    lv_free(rgb);
    lv_free(line);
    lv_image_set_src(ui->lights, NULL);
    ui->lights_buf = out;
    lv_image_set_src(ui->lights, out);
    lv_image_set_scale(ui->lights, LV_SCALE_NONE);
    lv_obj_align(ui->lights, LV_ALIGN_CENTER, 0, 0);
    snprintf(ui->lights_path, sizeof ui->lights_path, "%s", path);
    return true;
}

static void release_lights(flight_ui *ui)
{
    if (!ui->lights_buf) return;
    lv_image_set_src(ui->lights, NULL);
    lv_draw_buf_destroy(ui->lights_buf);
    ui->lights_buf = NULL;
    ui->lights_path[0] = 0;
}

static void update_source(lv_obj_t *image, const void *next, bool scale_to_map);

static void update_lights(flight_ui *ui, const void *next)
{
    const bool file = next && lv_image_src_get_type(next) == LV_IMAGE_SRC_FILE;
    if (ui->lights_buf) {
        if (file && !strcmp(ui->lights_path, next)) return;
        release_lights(ui);
    }
    if (file && strlen(next) < sizeof ui->lights_path) {
        const void *current = lv_image_get_src(ui->lights);
        /* A previous attempt fell back to the transformed path for this file; do not decode it every frame. */
        if (!(current && lv_image_src_get_type(current) == LV_IMAGE_SRC_FILE && !strcmp(current, next)) &&
            smooth_lights(ui, next))
            return;
    }
    update_source(ui->lights, next, true);
}


/* ---- Night composite ------------------------------------------------------------
 * The night view used to lay a black overlay (up to ~93 %) over the sharp 10 m/px Sentinel-2 photo and add
 * the ~500 m/px VIIRS lights, so terrain detail was crushed and only the blurry glow remained. Instead build
 * a night picture at runtime from the assets already stored: the day photo, mildly sharpened and partly
 * desaturated, darkened and tinted deep blue (roads, ridges and coast stay legible), with the smoothed
 * VIIRS glow added as a warm light layer. Twilight blends the day photo toward that night picture.
 * One 1024x600 XRGB8888 buffer (2.4 MB PSRAM) plus transient scratch, rebuilt only when the photo, lights
 * or lighting change. If anything fails (decode, allocation) the previous overlay + additive lights
 * rendering is kept. */
#define NIGHT_FULL_DARKNESS 237 /* (1 - 0.07) * 255: core_solar keeps day >= 0.07 */
#define NIGHT_GLOW_PERCENT 45

static uint8_t clamp_u8(int v) { return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }

/* 5-tap box mean along one axis of packed RGB; clamps at the edges. */
static void box_axis(const uint8_t *src, uint8_t *dst, int w, int h, bool horizontal)
{
    const int count = horizontal ? w : h, lines = horizontal ? h : w;
    const int stride = horizontal ? 3 : w * 3, advance = horizontal ? w * 3 : 3;
    for (int l = 0; l < lines; ++l) {
        const uint8_t *sb = src + (size_t)l * advance;
        uint8_t *db = dst + (size_t)l * advance;
        for (int i = 0; i < count; ++i)
            for (int c = 0; c < 3; ++c) {
                int sum = 0;
                for (int k = -2; k <= 2; ++k) sum += sb[clamp_index(i + k, count) * stride + c];
                db[i * stride + c] = (uint8_t)((sum + 2) / 5);
            }
    }
}

/* Copy a decoded RGB888/ARGB8888/XRGB8888 rectangle into packed B,G,R at (x1,y1). */
static bool copy_decoded_rect(const lv_draw_buf_t *d, const lv_area_t *area, uint8_t *rgb)
{
    if (!d || !d->data) return false;
    int bpp = d->header.cf == LV_COLOR_FORMAT_RGB888 ? 3 :
              (d->header.cf == LV_COLOR_FORMAT_ARGB8888 || d->header.cf == LV_COLOR_FORMAT_XRGB8888) ? 4 : 0;
    if (!bpp) return false;
    for (int y = area->y1; y <= area->y2; ++y) {
        if (y < 0 || y >= FLIGHT_UI_HEIGHT) continue;
        const uint8_t *row = d->data + (size_t)(y - area->y1) * d->header.stride;
        for (int x = area->x1; x <= area->x2; ++x) {
            if (x < 0 || x >= FLIGHT_UI_WIDTH) continue;
            memcpy(rgb + ((size_t)y * FLIGHT_UI_WIDTH + x) * 3, row + (x - area->x1) * bpp, 3);
        }
    }
    return true;
}

/* Decode a 1024x600 source into packed B,G,R. TJpgDec yields one MCU per lv_image_decoder_get_area call,
 * PNG decoders return the whole image from open. */
static bool decode_bgr(const void *src, uint8_t *rgb)
{
    lv_image_header_t header;
    if (lv_image_decoder_get_info(src, &header) != LV_RESULT_OK ||
        header.w != FLIGHT_UI_WIDTH || header.h != FLIGHT_UI_HEIGHT)
        return false;
    lv_image_decoder_dsc_t dsc;
    lv_image_decoder_args_t args;
    lv_memzero(&args, sizeof args);
    args.no_cache = true;
    if (lv_image_decoder_open(&dsc, src, &args) != LV_RESULT_OK) return false;
    bool ok;
    lv_area_t full = {0, 0, FLIGHT_UI_WIDTH - 1, FLIGHT_UI_HEIGHT - 1};
    memset(rgb, 0, (size_t)FLIGHT_UI_WIDTH * FLIGHT_UI_HEIGHT * 3);
    if (dsc.decoded && dsc.decoded->header.w == FLIGHT_UI_WIDTH && dsc.decoded->header.h == FLIGHT_UI_HEIGHT) {
        ok = copy_decoded_rect(dsc.decoded, &full, rgb);
    } else {
        /* TJpgDec ends the loop the same way on a normal end and on a mid-image error, so track which
           pixels were written and reject a partial decode (the caller falls back to the #64 path). */
        uint8_t *seen = lv_malloc((size_t)FLIGHT_UI_WIDTH * FLIGHT_UI_HEIGHT);
        lv_area_t part = {LV_COORD_MIN, LV_COORD_MIN, LV_COORD_MIN, LV_COORD_MIN};
        unsigned guard = 0;
        ok = seen != NULL;
        if (seen) memset(seen, 0, (size_t)FLIGHT_UI_WIDTH * FLIGHT_UI_HEIGHT);
        while (ok && lv_image_decoder_get_area(&dsc, &full, &part) == LV_RESULT_OK) {
            if (!copy_decoded_rect(dsc.decoded, &part, rgb) || ++guard > 200000u) { ok = false; break; }
            for (int y = part.y1 < 0 ? 0 : part.y1; y <= part.y2 && y < FLIGHT_UI_HEIGHT; ++y)
                for (int x = part.x1 < 0 ? 0 : part.x1; x <= part.x2 && x < FLIGHT_UI_WIDTH; ++x)
                    seen[(size_t)y * FLIGHT_UI_WIDTH + x] = 1;
        }
        if (ok) {
            ok = guard > 0;
            for (size_t i = 0; ok && i < (size_t)FLIGHT_UI_WIDTH * FLIGHT_UI_HEIGHT; ++i) ok = seen[i] != 0;
        }
        lv_free(seen);
    }
    lv_image_decoder_close(&dsc);
    return ok;
}

static unsigned night_mix(lv_opa_t darkness)
{
    double d = darkness > NIGHT_FULL_DARKNESS ? NIGHT_FULL_DARKNESS : darkness;
    return (unsigned)lround(sqrt(d / (double)NIGHT_FULL_DARKNESS) * 256.0);
}

static bool same_source(const void *a, const void *b)
{
    if (a == b) return true;
    if (!a || !b) return false;
    if (lv_image_src_get_type(a) == LV_IMAGE_SRC_FILE && lv_image_src_get_type(b) == LV_IMAGE_SRC_FILE)
        return strcmp(a, b) == 0;
    return false;
}

static void release_night(flight_ui *ui)
{
    if (ui->night_buf && lv_image_get_src(ui->photo) == (const void *)ui->night_buf)
        lv_image_set_src(ui->photo, NULL);
    if (ui->night_buf) lv_draw_buf_destroy(ui->night_buf);
    ui->night_buf = NULL;
    ui->night_active = false;
    ui->photo_src = NULL;
}

static bool build_night(flight_ui *ui, const void *photo, const flight_ui_view *view)
{
    const size_t pixels = (size_t)FLIGHT_UI_WIDTH * FLIGHT_UI_HEIGHT;
    uint8_t *day = lv_malloc(pixels * 3);
    uint8_t *tmp = day ? lv_malloc(pixels * 3) : NULL;
    uint8_t *blur = tmp ? lv_malloc(pixels * 3) : NULL;
    if (!blur) {
        lv_free(day);
        lv_free(tmp);
        return false;
    }
    bool ok = decode_bgr(photo, day);
    if (ok && !ui->night_buf) {
        ui->night_buf = lv_draw_buf_create(FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT, LV_COLOR_FORMAT_XRGB8888, 0);
        ok = ui->night_buf != NULL;
    }
    if (ok) {
        /* Mild unsharp mask (5x5 box mean, amount 1.0) keeps roads and ridges crisp after darkening. */
        box_axis(day, tmp, FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT, true);
        box_axis(tmp, blur, FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT, false);
        const unsigned t = night_mix(view->darkness);
        const unsigned glow = (unsigned)view->lights_opacity * NIGHT_GLOW_PERCENT / 100;
        const lv_draw_buf_t *lights = ui->lights_buf;
        const int tint[3] = {320, 220, 184}; /* stored order B,G,R: B 1.25, G 0.86, R 0.72 (x256) */
        const int lift[3] = {14, 5, 2};
        for (int y = 0; y < FLIGHT_UI_HEIGHT; ++y) {
            uint8_t *dst = (uint8_t *)ui->night_buf->data + (size_t)y * ui->night_buf->header.stride;
            const uint8_t *lrow = lights ? (const uint8_t *)lights->data + (size_t)y * lights->header.stride : NULL;
            for (int x = 0; x < FLIGHT_UI_WIDTH; ++x, dst += 4) {
                const size_t i = ((size_t)y * FLIGHT_UI_WIDTH + x) * 3;
                int sharp[3], luma = 0;
                static const int lw[3] = {29, 150, 77}; /* B, G, R */
                for (int c = 0; c < 3; ++c) {
                    sharp[c] = clamp_u8(2 * day[i + c] - blur[i + c]);
                    luma += lw[c] * sharp[c];
                }
                luma = (luma + 128) >> 8;
                for (int c = 0; c < 3; ++c) {
                    /* 55 % saturation, gain 0.40, night tint and lift. */
                    int desat = luma + ((sharp[c] - luma) * 141 >> 8);
                    int night = ((desat * 102 >> 8) * tint[c] >> 8) + lift[c];
                    int base = (sharp[c] * (int)(256 - t) + night * (int)t + 128) >> 8;
                    int lit = lrow ? lrow[x * 4 + c] * (int)glow / 255 : 0;
                    dst[c] = clamp_u8(base + lit);
                }
                dst[3] = 255;
            }
        }
    }
    lv_free(day);
    lv_free(tmp);
    lv_free(blur);
    return ok;
}

static const void *key_store(char *key, size_t size, const void *src)
{
    if (src && lv_image_src_get_type(src) == LV_IMAGE_SRC_FILE && strlen(src) < size) {
        snprintf(key, size, "%s", (const char *)src);
        return key;
    }
    return src;
}

static void remember_failure(flight_ui *ui, const void *photo, const flight_ui_view *view)
{
    ui->night_failed = true;
    ui->failed_photo = key_store(ui->failed_photo_key, sizeof ui->failed_photo_key, photo);
    ui->failed_lights = key_store(ui->failed_lights_key, sizeof ui->failed_lights_key, view->lights);
    ui->failed_darkness = view->darkness;
    ui->failed_glow = view->lights_opacity;
}

static bool failure_latched(const flight_ui *ui, const void *photo, const flight_ui_view *view)
{
    return ui->night_failed && same_source(ui->failed_photo, photo) && same_source(ui->failed_lights, view->lights) &&
           ui->failed_darkness == view->darkness && ui->failed_glow == view->lights_opacity;
}

/* Returns true when the composite is on screen. */
static bool update_night(flight_ui *ui, const flight_ui_view *view)
{
    const void *photo = view->photo;
    const bool usable = photo && view->darkness > 0 && lv_image_get_src(ui->photo) &&
                        (!view->lights || ui->lights_buf);
    if (!usable) {
        if (ui->night_active) {
            /* Back to day (or lights lost): show the plain photo again. */
            ui->night_active = false;
            lv_image_set_src(ui->photo, NULL);
            ui->photo_src = NULL;
            update_source(ui->photo, photo, false);
        }
        return false;
    }
    if (failure_latched(ui, photo, view)) return false;
    if (ui->night_active && ui->night_buf && same_source(ui->photo_src, photo) &&
        same_source(ui->night_lights, view->lights) && ui->night_darkness == view->darkness &&
        ui->night_glow == view->lights_opacity)
        return true;
    ui->night_builds++;
    if (!build_night(ui, photo, view)) {
        remember_failure(ui, photo, view);
        if (ui->night_active) {
            ui->night_active = false;
            lv_image_set_src(ui->photo, NULL);
            update_source(ui->photo, photo, false);
        }
        ui->photo_src = NULL;
        return false;
    }
    lv_image_set_src(ui->photo, ui->night_buf);
    lv_image_set_scale(ui->photo, LV_SCALE_NONE);
    lv_obj_align(ui->photo, LV_ALIGN_CENTER, 0, 0);
    ui->night_active = true;
    ui->night_failed = false;
    if (lv_image_src_get_type(photo) == LV_IMAGE_SRC_FILE && strlen(photo) < sizeof ui->photo_key) {
        snprintf(ui->photo_key, sizeof ui->photo_key, "%s", (const char *)photo);
        ui->photo_src = ui->photo_key;
    } else ui->photo_src = photo;
    ui->night_lights = view->lights;
    if (view->lights && lv_image_src_get_type(view->lights) == LV_IMAGE_SRC_FILE &&
        strlen(view->lights) < sizeof ui->lights_key) {
        snprintf(ui->lights_key, sizeof ui->lights_key, "%s", (const char *)view->lights);
        ui->night_lights = ui->lights_key;
    }
    ui->night_darkness = view->darkness;
    ui->night_glow = view->lights_opacity;
    return true;
}

static bool apply_mode(flight_ui *ui)
{
    bool showing_photo = ui->photo_mode && lv_image_get_src(ui->photo);
    visible(ui->photo, showing_photo);
    visible(ui->lights, showing_photo && lv_image_get_src(ui->lights));
    visible(ui->darkness, showing_photo);
    visible(ui->map_status, ui->photo_mode);
    bool basemap = ui->photo_mode && !showing_photo;
    if (basemap != ui->basemap) {
        ui->basemap = basemap;
        lv_obj_invalidate(ui->map);
    }
    return showing_photo;
}

static void range_clicked(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    /* The application may be waiting on foreground HTTPS. Do not leave
       precipitation for the previous radius under the new label. */
    visible(ui->rain, false);
    visible(ui->rain_status, false);
    ui->range_index = (ui->range_index + 1) % (sizeof ranges / sizeof *ranges);
    char text[24];
    format_range(text, sizeof text, ranges[ui->range_index]);
    lv_label_set_text(ui->range_label, text);
    update_range_text(ui);
    emit(ui, FLIGHT_UI_RANGE, ranges[ui->range_index], NULL);
}

static void mode_clicked(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    ui->photo_mode = !ui->photo_mode;
    lv_label_set_text(ui->mode_label, ui->photo_mode ? "Map: Photo" : "Map: Radar");
    apply_mode(ui);
    emit(ui, FLIGHT_UI_MODE, ui->photo_mode, NULL);
}

static void show_controls(flight_ui *ui, bool show)
{
    visible(ui->header, show);
    visible(ui->toolbar, show);
    visible(ui->weather_panel, show && !ui->selected_id[0]);
    visible(ui->detail_panel, ui->selected_id[0]);
    if (ui->layers_panel) visible(ui->layers_panel, show);

    if (!show) {
        visible(ui->keyboard, false);
        visible(ui->settings, false);
    }
    lv_obj_align(ui->map_status, show ? LV_ALIGN_TOP_LEFT : LV_ALIGN_BOTTOM_LEFT,
                 16, show ? 66 : -30);
    lv_label_set_text(lv_obj_get_child(ui->controls, 0), show ? "Done" : "Controls");
}

static void controls_clicked(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    show_controls(ui, lv_obj_has_flag(ui->toolbar, LV_OBJ_FLAG_HIDDEN));
}

/* Hide the LAYERS card immediately when an overlay opens, before the next render. */
static void hide_layers_for_overlay(flight_ui *ui)
{
    if (ui->layers_panel) visible(ui->layers_panel, false);
}

static void settings_clicked(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    visible(ui->keyboard, false);
    /* The legend is created after the settings card and would hide it. */
    if (ui->legend) visible(ui->legend, false);
    if (ui->find) visible(ui->find, false);
    visible(ui->settings, lv_obj_has_flag(ui->settings, LV_OBJ_FLAG_HIDDEN));
    if (!lv_obj_has_flag(ui->settings, LV_OBJ_FLAG_HIDDEN)) hide_layers_for_overlay(ui);
}

static void ring_color_clicked(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    lv_obj_t *selected = lv_event_get_current_target(event);
    for (unsigned color = 0; color < FLIGHT_RING_COLOR_COUNT; ++color) {
        if (selected == ui->ring_options[color]) {
            flight_ui_set_ring_color(ui, color);
            emit(ui, FLIGHT_UI_RING_COLOR, color, NULL);
            return;
        }
    }
}

static uint32_t picker_rgb(const flight_ui *ui)
{
    return flight_color_hsv_to_rgb((unsigned)lv_slider_get_value(ui->hue),
                                   (unsigned)lv_slider_get_value(ui->sat),
                                   (unsigned)lv_slider_get_value(ui->val));
}

static void picker_changed(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    lv_obj_set_style_bg_color(ui->preview, lv_color_hex(picker_rgb(ui)), 0);
}

static void picker_apply(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    const uint32_t rgb = picker_rgb(ui);
    flight_ui_set_ring_rgb(ui, rgb);
    emit(ui, FLIGHT_UI_RING_RGB, rgb, NULL);
}

static lv_obj_t *picker_slider(flight_ui *ui, lv_obj_t *card, int y, const char *name,
                               int32_t max, int32_t value)
{
    label(card, 20, y + 2, 40, name);
    lv_obj_t *slider = at(lv_slider_create(card), 64, y + 6, 290, 16);
    lv_slider_set_range(slider, 0, max);
    lv_slider_set_value(slider, value, LV_ANIM_OFF);
    lv_obj_add_event_cb(slider, picker_changed, LV_EVENT_VALUE_CHANGED, ui);
    return slider;
}

static void wifi_clicked(lv_event_t *event)
{
    emit(lv_event_get_user_data(event), FLIGHT_UI_WIFI, 0, NULL);
}

static void favorite_clicked(lv_event_t *event)
{
    emit(lv_event_get_user_data(event), FLIGHT_UI_FAVORITE, 0, NULL);
}

static void phone_clicked(lv_event_t *event)
{
    emit(lv_event_get_user_data(event), FLIGHT_UI_PHONE, 0, NULL);
}

static void theme_clicked(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    ui->theme ^= 1;
    lv_obj_set_style_bg_color(ui->map, lv_color_hex(ui->theme ? 0x241b14 : 0x0b1e24), 0);
    emit(ui, FLIGHT_UI_THEME, ui->theme, NULL);
}

static void weather_changed(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    unsigned id = lv_buttonmatrix_get_selected_button(lv_event_get_target(event));
    if (id < 5) emit(ui, FLIGHT_UI_WEATHER, id, NULL);
}

static void show_keyboard(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    visible(ui->keyboard, true);
    hide_layers_for_overlay(ui);
}

static void station_submit(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    const char *text = lv_textarea_get_text(ui->station);
    char station[5] = {0};
    if (lv_event_get_code(event) == LV_EVENT_CANCEL) {
        visible(ui->keyboard, false);
        return;
    }
    if (strlen(text) != 4) {
        lv_label_set_text(ui->weather, "Enter four ICAO letters");
        return;
    }
    for (size_t i = 0; i < 4; ++i)
        station[i] = text[i] >= 'a' && text[i] <= 'z' ? text[i] - 'a' + 'A' : text[i];
    visible(ui->keyboard, false);
    emit(ui, FLIGHT_UI_STATION, 0, station);
}

static void relocate_clicked(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    visible(ui->confirm, true);
}

static void cancel_relocate(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    visible(ui->confirm, false);
}

static void confirm_relocate(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    visible(ui->confirm, false);
    emit(ui, FLIGHT_UI_RELOCATE, 0, NULL);
}

static int16_t track_bearing(const flight_ui_track *track)
{
    float degrees = track->ground_track_deg;
    if (!track->ground_track_known || !(degrees >= 0 && degrees < 360)) {
        degrees = track->true_heading_deg;
        if (!track->true_heading_known || !(degrees >= 0 && degrees < 360))
            return BEARING_UNKNOWN;
    }
    return (int16_t)((int)(degrees + 0.5f) % 360);
}

static const lv_image_dsc_t aircraft_silhouette = {
    .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8,
               .w = AIRCRAFT_MASK_SIDE, .h = AIRCRAFT_MASK_SIDE, .stride = AIRCRAFT_MASK_SIDE},
    .data_size = sizeof aircraft_silhouette_bits, .data = aircraft_silhouette_bits,
};

static const lv_image_dsc_t aircraft_outline = {
    .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8,
               .w = AIRCRAFT_MASK_SIDE, .h = AIRCRAFT_MASK_SIDE, .stride = AIRCRAFT_MASK_SIDE},
    .data_size = sizeof aircraft_outline_bits, .data = aircraft_outline_bits,
};

static unsigned aircraft_span(unsigned range)
{
    unsigned pixels = (AIRCRAFT_REFERENCE_SPAN * AIRCRAFT_REFERENCE_RANGE + range / 2) / range;
    return LV_CLAMP(AIRCRAFT_MIN_SPAN, pixels, AIRCRAFT_MAX_SPAN);
}

static lv_point_precise_t rotate_point(float x, float y, float k, int bearing, int cx, int cy)
{
    const float r = bearing == BEARING_UNKNOWN ? 0.0f : bearing * 0.017453293f;
    const float c = cosf(r), s = sinf(r);
    return (lv_point_precise_t){cx + k * (x * c - y * s), cy + k * (x * s + y * c)};
}

static void glyph_line(lv_layer_t *layer, lv_point_precise_t a, lv_point_precise_t b, int width, lv_color_t color)
{
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.p1 = a;
    line.p2 = b;
    line.width = width;
    line.color = color;
    line.round_start = line.round_end = 1;
    lv_draw_line(layer, &line);
}

static void glyph_triangle(lv_layer_t *layer, lv_point_precise_t a, lv_point_precise_t b,
                           lv_point_precise_t c, lv_color_t color)
{
    lv_draw_triangle_dsc_t tri;
    lv_draw_triangle_dsc_init(&tri);
    tri.p[0] = a;
    tri.p[1] = b;
    tri.p[2] = c;
    tri.color = color;
    tri.opa = LV_OPA_COVER;
    lv_draw_triangle(layer, &tri);
}

static void glyph_circle(lv_layer_t *layer, int x, int y, int radius, int width, lv_color_t color)
{
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.center = (lv_point_t){x, y};
    arc.radius = (uint16_t)LV_MAX(radius, 1);
    arc.width = (int32_t)LV_MIN(width, arc.radius);
    arc.start_angle = 0;
    arc.end_angle = 360;
    arc.color = color;
    lv_draw_arc(layer, &arc);
}


/* Draw one category symbol centred on (cx, cy), nose toward bearing (clockwise
 * from north, the direction of travel). span is the symbol length in pixels. */
static void draw_symbol(lv_layer_t *layer, unsigned symbol, int cx, int cy, unsigned span,
                        int bearing, lv_color_t color)
{
    if (symbol == FLIGHT_SYMBOL_UNKNOWN || symbol == FLIGHT_SYMBOL_LARGE ||
        symbol == FLIGHT_SYMBOL_LIGHT || symbol == FLIGHT_SYMBOL_HEAVY) {
        if (symbol == FLIGHT_SYMBOL_LIGHT) span = LV_MAX(10u, span * 7 / 10);
        else if (symbol == FLIGHT_SYMBOL_HEAVY) span = span * 13 / 10;
        const int half = AIRCRAFT_MASK_SIDE / 2;
        const lv_area_t area = {cx - half, cy - half, cx - half + AIRCRAFT_MASK_SIDE - 1,
                                cy - half + AIRCRAFT_MASK_SIDE - 1};
        lv_draw_image_dsc_t icon;
        lv_draw_image_dsc_init(&icon);
        icon.pivot = (lv_point_t){half, half};
        icon.rotation = bearing == BEARING_UNKNOWN ? 0 : bearing * 10;
        icon.scale_x = icon.scale_y = LV_SCALE_NONE * span / AIRCRAFT_MASK_SPAN;
        icon.antialias = true;
        icon.recolor_opa = LV_OPA_COVER;
        icon.src = &aircraft_outline;
        icon.recolor = lv_color_black();
        lv_draw_image(layer, &icon, &area);
        icon.src = &aircraft_silhouette;
        icon.recolor = color;
        lv_draw_image(layer, &icon, &area);
        return;
    }
    const float base = span / 2.0f;
    const lv_color_t black = lv_color_black();
    for (int pass = 0; pass < 2; ++pass) {
        const lv_color_t c = pass ? color : black;
        const float k = pass ? base : base * 1.18f;
        const int w = pass ? 3 : 5;
#define RP(x, y) rotate_point((x), (y), k, bearing, cx, cy)
        switch (symbol) {
        case FLIGHT_SYMBOL_FIGHTER:
            glyph_triangle(layer, RP(0, -1), RP(-0.8f, 0.85f), RP(0.8f, 0.85f), c);
            break;
        case FLIGHT_SYMBOL_ROTOR:
            glyph_line(layer, RP(-0.9f, -0.9f), RP(0.9f, 0.9f), w - 1, c);
            glyph_line(layer, RP(0.9f, -0.9f), RP(-0.9f, 0.9f), w - 1, c);
            glyph_line(layer, RP(0, 0), RP(0, 1.0f), w, c);
            glyph_circle(layer, cx, cy, (int)(k * 0.38f), (int)(k * 0.38f), c);
            break;
        case FLIGHT_SYMBOL_GLIDER:
            glyph_line(layer, RP(-1, -0.2f), RP(1, -0.2f), w, c);
            glyph_line(layer, RP(0, -0.7f), RP(0, 0.9f), w, c);
            glyph_line(layer, RP(-0.32f, 0.85f), RP(0.32f, 0.85f), w, c);
            break;
        case FLIGHT_SYMBOL_UAV:
            glyph_line(layer, RP(-0.7f, -0.7f), RP(0.7f, 0.7f), w, c);
            glyph_line(layer, RP(0.7f, -0.7f), RP(-0.7f, 0.7f), w, c);
            for (int i = 0; i < 4; ++i) {
                lv_point_precise_t p = RP(i & 1 ? 0.7f : -0.7f, i & 2 ? 0.7f : -0.7f);
                glyph_circle(layer, (int)p.x, (int)p.y, (int)(k * 0.28f), pass ? 2 : 4, c);
            }
            glyph_triangle(layer, RP(0, -0.55f), RP(-0.25f, -0.1f), RP(0.25f, -0.1f), c);
            break;
        case FLIGHT_SYMBOL_GROUND:
            glyph_triangle(layer, RP(-0.55f, -0.7f), RP(0.55f, -0.7f), RP(0.55f, 0.8f), c);
            glyph_triangle(layer, RP(-0.55f, -0.7f), RP(0.55f, 0.8f), RP(-0.55f, 0.8f), c);
            glyph_triangle(layer, RP(0, -1.05f), RP(-0.45f, -0.7f), RP(0.45f, -0.7f), c);
            break;
        default: { /* obstruction / space: upright, not rotated */
            const lv_point_precise_t top = {cx, cy - k}, left = {cx - k * 0.8f, cy + k * 0.8f},
                                     right = {cx + k * 0.8f, cy + k * 0.8f};
            glyph_line(layer, top, left, w, c);
            glyph_line(layer, top, right, w, c);
            glyph_line(layer, left, right, w, c);
            glyph_line(layer, top, (lv_point_precise_t){cx, cy + k * 0.8f}, w - 1, c);
            break;
        }
        }
#undef RP
    }
}

static void draw_track_bearing(lv_event_t *event)
{
    const track_marker *marker = lv_event_get_user_data(event);
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t bounds;
    lv_obj_get_coords(marker->button, &bounds);
    const int half = AIRCRAFT_MASK_SIDE / 2;
    const int left = bounds.x1 + MARKER_WIDTH / 2 - half;
    const int top = bounds.y1 + MARKER_ANCHOR_Y - half;
    const lv_area_t area = {left, top, left + AIRCRAFT_MASK_SIDE - 1, top + AIRCRAFT_MASK_SIDE - 1};

    if (lv_obj_has_state(marker->button, LV_STATE_CHECKED)) {
        const int center_x = left + half;
        const int center_y = top + half;
        const int radius = (int)marker->span / 2 + 4;
        const lv_area_t outline = {center_x - radius, center_y - radius,
                                   center_x + radius, center_y + radius};
        lv_draw_rect_dsc_t halo;
        lv_draw_rect_dsc_init(&halo);
        halo.bg_opa = LV_OPA_TRANSP;
        halo.border_color = marker->color;
        halo.border_width = 2;
        halo.radius = LV_RADIUS_CIRCLE;
        lv_draw_rect(layer, &halo, &outline);
    }

    (void)area;
    draw_symbol(layer, marker->symbol, left + half, top + half, marker->span, marker->bearing,
                marker->emergency ? lv_color_hex(UI_RED) : marker->color);
}

static void close_detail(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    emit(ui, FLIGHT_UI_TRACK, 0, "");
}

static void stop_follow(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    emit(ui, FLIGHT_UI_FOLLOW_STOP, 0, "");
}

static void map_clicked(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    /* Keith's rule: tapping empty map closes the aircraft panel. */
    if (lv_event_get_target(event) == ui->map && ui->selected_id[0])
        emit(ui, FLIGHT_UI_TRACK, 0, "");
}

static void track_pressed(lv_event_t *event)
{
    track_marker *marker = lv_event_get_user_data(event);
    marker->pressed = true;
}

static void track_clicked(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    lv_obj_t *target = lv_event_get_target(event);
    for (size_t i = 0; i < FLIGHT_UI_TRACKS; ++i) {
        if (ui->track[i].button == target) {
            if (!ui->track[i].pressed) return;
            ui->track[i].pressed = false;
            visible(ui->keyboard, false);
            /* Owner rule: a plane tap shows ONLY the details panel, not the controls. */
            emit(ui, FLIGHT_UI_TRACK, 0, ui->track[i].id);
            return;
        }
    }
}

bool flight_ui_rain_enabled(const flight_ui *ui)
{
    return ui && ui->rain_level;
}

static void rain_apply(flight_ui *ui)
{
    if (ui->wx_toggle) {
        if (ui->rain_level) lv_obj_add_state(ui->wx_toggle, LV_STATE_CHECKED);
        else lv_obj_remove_state(ui->wx_toggle, LV_STATE_CHECKED);
    }
    lv_label_set_text(lv_obj_get_child(ui->rain_button, 0),
                      !ui->rain_level ? "Weather radar\nOff" : ui->rain_level == 1 ?
                      "Weather radar\nOn (45%)" : "Weather radar\nOn (75%)");
    lv_obj_set_style_image_opa(ui->rain, ui->rain_level == 1 ? 115 : 191, 0);
    if (!ui->rain_level) {
        /* The next idle disabled update can release the canvases. */
        lv_image_set_src(ui->rain, NULL);
        visible(ui->rain, false);
        visible(ui->rain_status, false);
    }
}

static void rain_clicked(lv_event_t *e)
{
    flight_ui *ui = lv_event_get_user_data(e);
    ui->rain_level = (ui->rain_level + 1) % 3;
    rain_apply(ui);
}

static void wx_clicked(lv_event_t *e)
{
    flight_ui *ui = lv_event_get_user_data(e);
    ui->rain_level = ui->rain_level ? 0 : 1;
    rain_apply(ui);
}

static void apply_alert_toggles(flight_ui *ui)
{
    lv_obj_t *const toggles[] = {ui->alert_toggle, ui->emrg_toggle};
    for (unsigned i = 0; i < 2; ++i) {
        if (ui->alerts & (1u << i)) lv_obj_add_state(toggles[i], LV_STATE_CHECKED);
        else lv_obj_remove_state(toggles[i], LV_STATE_CHECKED);
    }
}

static void alert_toggle_clicked(lv_event_t *e)
{
    flight_ui *ui = lv_event_get_user_data(e);
    ui->alerts ^= lv_event_get_target(e) == ui->alert_toggle ? FLIGHT_ALERTS_NEW : FLIGHT_ALERTS_EMERGENCY;
    apply_alert_toggles(ui);
    emit(ui, FLIGHT_UI_ALERTS, ui->alerts, NULL);
}

void flight_ui_set_alerts(flight_ui *ui, unsigned alerts)
{
    if (!ui) return;
    ui->alerts = alerts & FLIGHT_ALERTS_DEFAULT;
    apply_alert_toggles(ui);
}

static void legend_toggle(lv_event_t *e)
{
    flight_ui *ui = lv_event_get_user_data(e);
    const bool open = lv_obj_has_flag(ui->legend, LV_OBJ_FLAG_HIDDEN);
    if (open) {
        visible(ui->settings, false);
        visible(ui->keyboard, false);
        visible(ui->find, false);
    }
    visible(ui->legend, open);
}

static void legend_range_clicked(lv_event_t *e)
{
    flight_ui *ui = lv_event_get_user_data(e);
    unsigned index = (unsigned)lv_obj_get_index(lv_event_get_target(e));
    if (index >= sizeof ranges / sizeof *ranges) return;
    visible(ui->rain, false);
    visible(ui->rain_status, false);
    ui->range_index = index;
    char text[24];
    format_range(text, sizeof text, ranges[index]);
    lv_label_set_text(ui->range_label, text);
    update_range_text(ui);
    visible(ui->legend, false);
    emit(ui, FLIGHT_UI_RANGE, ranges[index], NULL);
}

static void mark_checked(lv_obj_t *row, unsigned index)
{
    for (uint32_t i = 0; i < lv_obj_get_child_count(row); ++i) {
        if (i == index) lv_obj_add_state(lv_obj_get_child(row, (int32_t)i), LV_STATE_CHECKED);
        else lv_obj_remove_state(lv_obj_get_child(row, (int32_t)i), LV_STATE_CHECKED);
    }
}

void flight_ui_set_alt_filter(flight_ui *ui, unsigned filter)
{
    if (!ui) return;
    ui->alt_filter = filter < FLIGHT_ALT_FILTER_COUNT ? filter : FLIGHT_ALT_ALL;
    mark_checked(ui->alt_buttons, ui->alt_filter);
    update_range_text(ui);
}

static void alt_filter_clicked(lv_event_t *e)
{
    flight_ui *ui = lv_event_get_user_data(e);
    unsigned index = (unsigned)lv_obj_get_index(lv_event_get_target(e));
    flight_ui_set_alt_filter(ui, index);
    visible(ui->legend, false);
    emit(ui, FLIGHT_UI_ALT_FILTER, ui->alt_filter, NULL);
}

static void find_toggle(lv_event_t *e)
{
    flight_ui *ui = lv_event_get_user_data(e);
    const bool show = lv_obj_has_flag(ui->find, LV_OBJ_FLAG_HIDDEN);
    if (show) {
        /* Full-screen overlays never stack: FIND sits above the legend and settings, so close them. */
        visible(ui->legend, false);
        visible(ui->settings, false);
        visible(ui->keyboard, false);
        lv_textarea_set_text(ui->find_text, "");
    }
    visible(ui->find, show);
}

static void find_submit(lv_event_t *e)
{
    flight_ui *ui = lv_event_get_user_data(e);
    const char *text = lv_textarea_get_text(ui->find_text);
    visible(ui->find, false);
    if (lv_event_get_code(e) == LV_EVENT_CANCEL || !text[0]) return;
    char query[9];
    if (flight_find_normalize(text, query)) emit(ui, FLIGHT_UI_FIND, 0, query);
}

static void trail_draw(lv_event_t *e)
{
    flight_ui *ui = lv_event_get_user_data(e);
    if (ui->trail_count < 2) return;
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target(e), &a);
    const float cx = a.x1 + FLIGHT_UI_WIDTH / 2.0f + ui->shift_x, cy = a.y1 + FLIGHT_UI_HEIGHT / 2.0f + ui->shift_y,
                k = FLIGHT_UI_HEIGHT / 2.0f;
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = lv_color_hex(UI_CYAN);
    line.width = 3;
    line.round_start = line.round_end = 1;
    /* The newest trail point is the latest report, but the followed aircraft is drawn
     * at its gliding (delayed) position. End the trail at that drawn position: find
     * where it lies on the trail and skip the part of the trail ahead of it. */
    size_t last = ui->trail_count; /* segments i < last are drawn fully */
    float cut_east = 0, cut_north = 0;
    bool cut = false;
    if (ui->following) {
        for (size_t k = 0; k < FLIGHT_UI_TRACKS; ++k) {
            const track_marker *m = &ui->track[k];
            if (!m->present || strcmp(m->id, ui->follow_id)) continue;
            float best = 1e9f;
            for (size_t i = ui->trail_count - 1; i >= 1; --i) {
                const float ax = ui->trail[i - 1][0], ay = ui->trail[i - 1][1];
                const float dx = ui->trail[i][0] - ax, dy = ui->trail[i][1] - ay;
                const float len2 = dx * dx + dy * dy;
                float t = len2 > 0 ? ((m->east - ax) * dx + (m->north - ay) * dy) / len2 : 0;
                if (t < 0) t = 0;
                if (t > 1) t = 1;
                const float d = hypotf(m->east - (ax + dx * t), m->north - (ay + dy * t));
                /* Prefer the newest matching segment (latest visit to this spot). */
                if (d < best - 1e-5f) { best = d; last = i; cut_east = ax + dx * t; cut_north = ay + dy * t; cut = true; }
            }
            break;
        }
    }
    for (size_t i = 1; i < last; ++i) {
        line.p1 = (lv_point_precise_t){cx + ui->trail[i - 1][0] * k, cy - ui->trail[i - 1][1] * k};
        line.p2 = (lv_point_precise_t){cx + ui->trail[i][0] * k, cy - ui->trail[i][1] * k};
        line.opa = (lv_opa_t)(80 + 175 * i / ui->trail_count); /* older segments fade */
        lv_draw_line(layer, &line);
    }
    if (cut && last >= 1 && last <= ui->trail_count) {
        line.p1 = (lv_point_precise_t){cx + ui->trail[last - 1][0] * k, cy - ui->trail[last - 1][1] * k};
        line.p2 = (lv_point_precise_t){cx + cut_east * k, cy - cut_north * k};
        line.opa = 255;
        lv_draw_line(layer, &line);
        /* Join the trimmed end to the drawn symbol: the trail may lag it when
         * production skips short moves, or sit beside it across a turn. */
        for (size_t k = 0; k < FLIGHT_UI_TRACKS; ++k) {
            const track_marker *m = &ui->track[k];
            if (!m->present || strcmp(m->id, ui->follow_id)) continue;
            line.p1 = line.p2;
            line.p2 = (lv_point_precise_t){cx + m->east * k, cy - m->north * k};
            lv_draw_line(layer, &line);
            break;
        }
    }
}

static void legend_symbol_draw(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    uintptr_t code = (uintptr_t)lv_event_get_user_data(e);
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    draw_symbol(lv_event_get_layer(e), (unsigned)(code & 0xff), (a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2,
                26, 45, lv_color_hex(code & 0x100 ? UI_RED : 0xffffff));
}

static void small_text(lv_obj_t *obj)
{
    lv_obj_set_style_text_color(obj, lv_color_hex(UI_TEXT), 0);
}

static lv_obj_t *toggle(flight_ui *ui, lv_obj_t *parent, int x, int w, const char *text, lv_event_cb_t cb)
{
    lv_obj_t *b = button(parent, x, 3, w, text, cb, ui);
    lv_obj_set_height(b, 24);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x0e7490), LV_STATE_CHECKED);
    lv_obj_set_style_text_color(b, lv_color_hex(0x5f7787), 0);
    lv_obj_set_style_text_color(b, lv_color_white(), LV_STATE_CHECKED);
    return b;
}

static void create_chrome(flight_ui *ui)
{
    /* Top bar */
    ui->topbar = panel(ui->root, 0, 0, FLIGHT_UI_WIDTH, 30);
    chrome(ui->topbar, LV_OPA_90);
    lv_obj_set_style_radius(ui->topbar, 0, 0);
    lv_obj_set_style_border_side(ui->topbar, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_t *title = label(ui->topbar, 12, 7, 260, "AIRSPACE PERSONAL");
    lv_obj_set_style_text_color(title, lv_color_hex(UI_CYAN), 0);
    lv_obj_set_style_text_letter_space(title, 2, 0);
    ui->alert_toggle = toggle(ui, ui->topbar, 536, 72, "ALERT", alert_toggle_clicked);
    ui->emrg_toggle = toggle(ui, ui->topbar, 614, 68, "EMRG", alert_toggle_clicked);
    ui->wx_toggle = toggle(ui, ui->topbar, 688, 52, "WX", wx_clicked);
    lv_obj_t *range = button(ui->topbar, 748, 3, 150, "25 NM", legend_toggle, ui);
    lv_obj_set_height(range, 24);
    ui->top_range = lv_obj_get_child(range, 0);
    lv_obj_t *settings = button(ui->topbar, 906, 3, 108, LV_SYMBOL_SETTINGS " SETTINGS", settings_clicked, ui);
    lv_obj_set_height(settings, 24);

    /* Bottom status bar: display only, taps pass through. */
    ui->bottom = panel(ui->root, 0, FLIGHT_UI_HEIGHT - 24, FLIGHT_UI_WIDTH, 24);
    chrome(ui->bottom, LV_OPA_90);
    lv_obj_set_style_radius(ui->bottom, 0, 0);
    lv_obj_set_style_border_side(ui->bottom, LV_BORDER_SIDE_TOP, 0);
    lv_obj_remove_flag(ui->bottom, LV_OBJ_FLAG_CLICKABLE);
    ui->bottom_wifi = label(ui->bottom, 12, 4, 330, "Wi-Fi --");
    ui->bottom_age = label(ui->bottom, 360, 4, 250, "Updated --");
    ui->bottom_clock = label(ui->bottom, 630, 4, 150, "--:--");
    ui->bottom_range = label(ui->bottom, 800, 4, 212, "RANGE 25 NM");
    lv_obj_set_style_text_align(ui->bottom_range, LV_TEXT_ALIGN_RIGHT, 0);

    /* Alert banner (red for emergencies). */
    ui->banner = label(ui->root, 212, 38, 600, "");
    lv_obj_set_style_text_align(ui->banner, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_all(ui->banner, 8, 0);
    lv_obj_set_style_radius(ui->banner, 4, 0);
    lv_obj_set_style_bg_opa(ui->banner, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ui->banner, 1, 0);
    lv_obj_set_style_text_color(ui->banner, lv_color_white(), 0);
    visible(ui->banner, false);

    /* Symbol legend, opened from the range control. */
    ui->legend = panel(ui->root, 0, 30, FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT - 54);
    chrome(ui->legend, 245);
    lv_obj_set_style_radius(ui->legend, 0, 0);
    lv_obj_t *head = label(ui->legend, 24, 16, 600, "SYMBOL LEGEND   (ADS-B emitter category)");
    lv_obj_set_style_text_color(head, lv_color_hex(UI_CYAN), 0);
    for (unsigned i = 0; i <= FLIGHT_SYMBOL_COUNT; ++i) {
        const int col = i % 2, row = i / 2;
        lv_obj_t *glyph = panel(ui->legend, 24 + col * 480, 48 + row * 52, 48, 48);
        lv_obj_set_style_bg_opa(glyph, LV_OPA_TRANSP, 0);
        lv_obj_remove_flag(glyph, LV_OBJ_FLAG_CLICKABLE);
        const uintptr_t code = i < FLIGHT_SYMBOL_COUNT ? i : (FLIGHT_SYMBOL_LARGE | 0x100);
        lv_obj_add_event_cb(glyph, legend_symbol_draw, LV_EVENT_DRAW_MAIN_END, (void *)code);
        small_text(label(ui->legend, 84 + col * 480, 64 + row * 52, 380,
                         i < FLIGHT_SYMBOL_COUNT ? flight_symbol_name((flight_symbol)i)
                                                 : "Emergency: squawk 7500 / 7600 / 7700 (red)"));
    }
    lv_obj_t *range_head = label(ui->legend, 24, 380, 400, "RANGE");
    lv_obj_set_style_text_color(range_head, lv_color_hex(UI_CYAN), 0);
    lv_obj_t *row = panel(ui->legend, 24, 406, 976, 46);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    for (size_t i = 0; i < sizeof ranges / sizeof *ranges; ++i) {
        char text[16];
        if (ranges[i] % 10) snprintf(text, sizeof text, "%u.%u NM", ranges[i] / 10, ranges[i] % 10);
        else snprintf(text, sizeof text, "%u NM", ranges[i] / 10);
        lv_obj_t *b = button(row, (int)i * 108, 2, 100, text, legend_range_clicked, ui);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x0e7490), LV_STATE_CHECKED);
    }
    ui->range_buttons = row;
    lv_obj_t *alt_head = label(ui->legend, 24, 462, 400, "ALTITUDE FILTER");
    lv_obj_set_style_text_color(alt_head, lv_color_hex(UI_CYAN), 0);
    lv_obj_t *alt_row = panel(ui->legend, 24, 486, 600, 46);
    lv_obj_set_style_bg_opa(alt_row, LV_OPA_TRANSP, 0);
    for (unsigned i = 0; i < FLIGHT_ALT_FILTER_COUNT; ++i) {
        lv_obj_t *b = button(alt_row, (int)i * 108, 2, 100, flight_alt_filter_label(i), alt_filter_clicked, ui);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x0e7490), LV_STATE_CHECKED);
    }
    ui->alt_buttons = alt_row;
    button(ui->legend, 880, 480, 120, "Close", legend_toggle, ui);
    visible(ui->legend, false);

    /* Find a flight (feature 3). */
    lv_obj_t *find_button = button(ui->topbar, 446, 3, 82, LV_SYMBOL_EYE_OPEN " FIND", find_toggle, ui);
    lv_obj_set_height(find_button, 24);
    ui->find = panel(ui->root, 0, 30, FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT - 54);
    chrome(ui->find, 245);
    lv_obj_set_style_radius(ui->find, 0, 0);
    lv_obj_t *find_head = label(ui->find, 24, 16, 700, "FIND AND FOLLOW A FLIGHT   (callsign, flight number or ICAO hex)");
    lv_obj_set_style_text_color(find_head, lv_color_hex(UI_CYAN), 0);
    ui->find_text = at(lv_textarea_create(ui->find), 24, 48, 420, 44);
    lv_textarea_set_one_line(ui->find_text, true);
    lv_textarea_set_max_length(ui->find_text, 8);
    lv_textarea_set_accepted_chars(ui->find_text, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789");
    lv_textarea_set_placeholder_text(ui->find_text, "e.g. SWA1423");
    lv_obj_set_style_bg_color(ui->find_text, lv_color_hex(UI_NAVY2), 0);
    lv_obj_set_style_border_color(ui->find_text, lv_color_hex(UI_CYAN), 0);
    button(ui->find, 460, 49, 120, "Find", find_submit, ui);
    button(ui->find, 596, 49, 120, "Cancel", find_toggle, ui);
    lv_obj_t *find_keys = at(lv_keyboard_create(ui->find), 24, 110, 976, 300);
    lv_keyboard_set_mode(find_keys, LV_KEYBOARD_MODE_TEXT_UPPER);
    lv_keyboard_set_textarea(find_keys, ui->find_text);
    lv_obj_set_style_bg_color(find_keys, lv_color_hex(UI_NAVY), 0);
    lv_obj_set_style_bg_color(find_keys, lv_color_hex(UI_NAVY2), LV_PART_ITEMS);
    lv_obj_set_style_text_color(find_keys, lv_color_hex(UI_TEXT), LV_PART_ITEMS);
    lv_obj_add_event_cb(find_keys, find_submit, LV_EVENT_READY, ui);
    lv_obj_add_event_cb(find_keys, find_submit, LV_EVENT_CANCEL, ui);
    small_text(label(ui->find, 24, 424, 960, "Following draws the last 128 reported positions. The panel may close while following. "
                     "Tap the Follow chip to stop."));
    visible(ui->find, false);
    ui->follow_chip = label(ui->root, 12, 36, LV_SIZE_CONTENT, "");
    lv_obj_set_style_bg_color(ui->follow_chip, lv_color_hex(0x0e7490), 0);
    lv_obj_set_style_bg_opa(ui->follow_chip, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(ui->follow_chip, lv_color_white(), 0);
    lv_obj_set_style_pad_all(ui->follow_chip, 4, 0);
    lv_obj_set_style_radius(ui->follow_chip, 4, 0);
    lv_obj_add_flag(ui->follow_chip, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui->follow_chip, stop_follow, LV_EVENT_CLICKED, ui);
    visible(ui->follow_chip, false);
    ui->alerts = FLIGHT_ALERTS_DEFAULT;
    apply_alert_toggles(ui);
}

static void update_range_text(flight_ui *ui)
{
    if (!ui->topbar) return;
    const unsigned r = ranges[ui->range_index];
    char text[32];
    if (r % 10) snprintf(text, sizeof text, "%u.%u NM  " LV_SYMBOL_LIST, r / 10, r % 10);
    else snprintf(text, sizeof text, "%u NM  " LV_SYMBOL_LIST, r / 10);
    lv_label_set_text(ui->top_range, text);
    char alt[24] = "";
    if (ui->alt_filter) snprintf(alt, sizeof alt, "  |  ALT %s", flight_alt_filter_label(ui->alt_filter));
    if (r % 10) lv_label_set_text_fmt(ui->bottom_range, "RANGE %u.%u NM%s", r / 10, r % 10, alt);
    else lv_label_set_text_fmt(ui->bottom_range, "RANGE %u NM%s", r / 10, alt);
    if (ui->range_buttons) mark_checked(ui->range_buttons, ui->range_index);
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned t = r * (i + 1); /* tenths x 3 */
        if (t % 30 == 0) lv_label_set_text_fmt(ui->ring_labels[i], "%u", t / 30);
        else lv_label_set_text_fmt(ui->ring_labels[i], "%u.%u", t / 30, (t % 30) / 3);
    }
}

static void view_anim_cb(lv_timer_t *timer);
static void motion_drawn(flight_ui *ui, const char *id, float *east, float *north);


/* ---- FC-23 extra weather layers and FC-25 sectional (2026-12-17) -------------- */
#define WX_VECTOR_MASK (FLIGHT_WX_LAYER_WIND | FLIGHT_WX_LAYER_CLOUD | FLIGHT_WX_LAYER_PRECIP | \
                        FLIGHT_WX_LAYER_TEMP | FLIGHT_WX_LAYER_CATEGORY)

static void wx_text(lv_layer_t *layer, const char *text, float cx, float cy, lv_color_t color)
{
    lv_point_t size;
    lv_text_get_size(&size, text, LV_FONT_DEFAULT, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.text = text;
    d.font = LV_FONT_DEFAULT;
    const int x = (int)lroundf(cx - size.x / 2.0f), y = (int)lroundf(cy - size.y / 2.0f);
    /* Dark halo so labels stay readable over photo, night composite and sectional. */
    d.color = lv_color_black();
    static const int off[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (unsigned i = 0; i < 4; ++i) {
        lv_area_t a = {x + off[i][0], y + off[i][1], x + off[i][0] + size.x, y + off[i][1] + size.y};
        lv_draw_label(layer, &d, &a);
    }
    d.color = color;
    lv_area_t a = {x, y, x + size.x, y + size.y};
    lv_draw_label(layer, &d, &a);
}

static void wx_dot(lv_layer_t *layer, float cx, float cy, int r, lv_color_t color, lv_opa_t opa)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = LV_RADIUS_CIRCLE;
    d.bg_color = color;
    d.bg_opa = opa;
    d.border_color = lv_color_black();
    d.border_opa = LV_OPA_60;
    d.border_width = 1;
    lv_area_t a = {(int)lroundf(cx) - r, (int)lroundf(cy) - r, (int)lroundf(cx) + r, (int)lroundf(cy) + r};
    lv_draw_rect(layer, &d, &a);
}

static bool wx_on_screen(float x, float y, float margin)
{
    return x >= -margin && x <= FLIGHT_UI_WIDTH + margin && y >= -margin && y <= FLIGHT_UI_HEIGHT + margin;
}

static void wx_layer_draw(lv_event_t *e)
{
    flight_ui *ui = lv_event_get_user_data(e);
    const unsigned on = ui->wx_layers;
    if (!(on & WX_VECTOR_MASK)) return;
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target(e), &a);
    char text[16];
    for (size_t i = 0; i < ui->wx_cell_count; ++i) {
        const flight_ui_wx_cell *c = &ui->wx_cells[i];
        float px, py;
        /* Shared follow-view projection: same centre as the basemap, rings and markers. */
        flight_view_project(c->east, c->north, ui->view_east, ui->view_north, &px, &py);
        px += a.x1;
        py += a.y1;
        if (!wx_on_screen(px, py, 40)) continue;
        if ((on & FLIGHT_WX_LAYER_CLOUD) && c->cloud_valid && c->cloud_pct >= 10) {
            const int r = 16 + (int)(c->cloud_pct * 0.14f);
            wx_dot(layer, px, py, r, lv_color_hex(0xdfe8ee), (lv_opa_t)(40 + c->cloud_pct * 1.1f));
        }
        if ((on & FLIGHT_WX_LAYER_PRECIP) && c->precip_valid && c->precip_mm >= 0.05f) {
            const float mm = c->precip_mm > 10 ? 10 : c->precip_mm;
            wx_dot(layer, px, py, 5 + (int)(mm * 1.2f), lv_color_hex(mm > 2.5f ? 0x3b82f6 : 0x38bdf8), 190);
        }
        if ((on & FLIGHT_WX_LAYER_WIND) && c->wind_valid) {
            /* Arrow points where the wind blows TO (from-direction + 180). */
            const float th = (c->wind_from_deg + 180.0f) * 0.017453292f;
            const float ux = sinf(th), uy = -cosf(th);
            const float len = 22.0f + (c->wind_kt > 40 ? 40 : c->wind_kt) * 0.4f;
            const float x0 = px - ux * len / 2, y0 = py - uy * len / 2;
            const float x1 = px + ux * len / 2, y1 = py + uy * len / 2;
            lv_draw_line_dsc_t l;
            lv_draw_line_dsc_init(&l);
            l.color = lv_color_hex(0xfff3b0);
            l.width = 2;
            l.round_start = l.round_end = 1;
            l.p1 = (lv_point_precise_t){x0, y0};
            l.p2 = (lv_point_precise_t){x1, y1};
            lv_draw_line(layer, &l);
            const float hx = -uy, hy = ux;
            l.p1 = (lv_point_precise_t){x1, y1};
            l.p2 = (lv_point_precise_t){x1 - ux * 8 + hx * 5, y1 - uy * 8 + hy * 5};
            lv_draw_line(layer, &l);
            l.p2 = (lv_point_precise_t){x1 - ux * 8 - hx * 5, y1 - uy * 8 - hy * 5};
            lv_draw_line(layer, &l);
            if (c->wind_kt < 1.0f) wx_dot(layer, px, py, 4, lv_color_hex(0xfff3b0), LV_OPA_COVER);
            snprintf(text, sizeof text, "%d", (int)lroundf(c->wind_kt));
            /* Speed label beside the tail, perpendicular to the shaft, clear of the temperature. */
            wx_text(layer, text, x0 - ux * 4 - uy * 11, y0 - uy * 4 + ux * 11, lv_color_hex(0xfff3b0));
        }
        if ((on & FLIGHT_WX_LAYER_TEMP) && c->temp_valid) {
            const float t = c->temp_f;
            lv_color_t col = t <= 32 ? lv_color_hex(0x93c5fd) : t >= 95 ? lv_color_hex(0xfca5a5)
                                                                        : lv_color_white();
            snprintf(text, sizeof text, "%d\xc2\xb0", (int)lroundf(t));
            wx_text(layer, text, px, py + 22, col);
        }
    }
    if (on & FLIGHT_WX_LAYER_CATEGORY) {
        for (size_t i = 0; i < ui->wx_airport_count; ++i) {
            const flight_ui_wx_airport *p = &ui->wx_airports[i];
            float px, py;
            flight_view_project(p->east, p->north, ui->view_east, ui->view_north, &px, &py);
            px += a.x1;
            py += a.y1;
            if (!wx_on_screen(px, py, 30)) continue;
            lv_color_t col;
            switch (p->category) {
            case 1: col = lv_color_hex(0x22c55e); break; /* VFR green */
            case 2: col = lv_color_hex(0x3b82f6); break; /* MVFR blue */
            case 3: col = lv_color_hex(0xef4444); break; /* IFR red */
            case 4: col = lv_color_hex(0xd946ef); break; /* LIFR magenta */
            default: col = lv_color_hex(0x9ca3af); break;
            }
            lv_draw_rect_dsc_t d;
            lv_draw_rect_dsc_init(&d);
            d.radius = LV_RADIUS_CIRCLE;
            d.bg_opa = LV_OPA_TRANSP;
            d.border_color = col;
            d.border_width = 3;
            lv_area_t box = {(int)lroundf(px) - 9, (int)lroundf(py) - 9, (int)lroundf(px) + 9,
                             (int)lroundf(py) + 9};
            lv_draw_rect(layer, &d, &box);
            wx_dot(layer, px, py, 3, col, LV_OPA_COVER);
            wx_text(layer, p->id, px, py - 19, col);
        }
    }
}

static const char *const layer_names[6] = {"Wind", "Cloud", "Precip", "Temp", "Airports", "Sectional"};

static void apply_view_shift(flight_ui *ui);

static void wx_apply(flight_ui *ui)
{
    for (unsigned i = 0; i < 6; ++i) {
        if (!ui->layer_buttons[i]) continue;
        if (ui->wx_layers & (1u << i)) lv_obj_add_state(ui->layer_buttons[i], LV_STATE_CHECKED);
        else lv_obj_remove_state(ui->layer_buttons[i], LV_STATE_CHECKED);
    }
    const bool sectional = (ui->wx_layers & FLIGHT_WX_LAYER_SECTIONAL) && ui->sectional_src;
    if (ui->sectional) {
        if (lv_image_get_src(ui->sectional) != (sectional ? ui->sectional_src : NULL))
            lv_image_set_src(ui->sectional, sectional ? ui->sectional_src : NULL);
        visible(ui->sectional, sectional);
    }
    if (ui->wx_layer) {
        visible(ui->wx_layer, ui->wx_layers & WX_VECTOR_MASK);
        lv_obj_invalidate(ui->wx_layer);
    }
    if (ui->wx_status)
        visible(ui->wx_status, (ui->wx_layers & (WX_VECTOR_MASK | FLIGHT_WX_LAYER_SECTIONAL)) &&
                                   lv_label_get_text(ui->wx_status)[0]);
}

static void layer_clicked(lv_event_t *e)
{
    flight_ui *ui = lv_event_get_user_data(e);
    lv_obj_t *target = lv_event_get_target(e);
    for (unsigned i = 0; i < 6; ++i)
        if (ui->layer_buttons[i] == target) ui->wx_layers ^= 1u << i;
    wx_apply(ui);
}

static void create_layers(flight_ui *ui)
{
    ui->wx_layer = lv_label_create(ui->map);
    lv_label_set_text(ui->wx_layer, "");
    at(ui->wx_layer, 0, 0, FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT);
    lv_obj_remove_flag(ui->wx_layer, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui->wx_layer, wx_layer_draw, LV_EVENT_DRAW_MAIN_END, ui);
    visible(ui->wx_layer, false);

    ui->wx_status = label(ui->root, 16, 108, 570, "");
    lv_obj_set_style_bg_color(ui->wx_status, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(ui->wx_status, LV_OPA_80, 0);
    lv_obj_set_style_text_color(ui->wx_status, lv_color_white(), 0);
    lv_obj_set_style_pad_all(ui->wx_status, 3, 0);
    visible(ui->wx_status, false);

    /* Layer toggles live in the Controls view, on a navy/cyan card above the toolbar. */
    /* Root child created before the chrome, so the chrome stays the last root children.
       (A child of the toolbar would be clipped: LVGL overflow only extends by ext-draw size.) */
    ui->layers_panel = panel(ui->root, 16, 482, 600, 44);
    chrome(ui->layers_panel, LV_OPA_90);
    lv_obj_t *title = label(ui->layers_panel, 10, 13, 70, "LAYERS");
    lv_obj_set_style_text_color(title, lv_color_hex(UI_CYAN), 0);
    lv_obj_set_style_text_letter_space(title, 1, 0);
    for (unsigned i = 0; i < 6; ++i) {
        lv_obj_t *b = button(ui->layers_panel, 76 + (int)i * 87, 5, 82, layer_names[i], layer_clicked, ui);
        lv_obj_set_height(b, 34);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x0e7490), LV_STATE_CHECKED);
        lv_obj_set_style_text_color(b, lv_color_hex(UI_TEXT), 0);
        lv_obj_set_style_text_color(b, lv_color_white(), LV_STATE_CHECKED);
        ui->layer_buttons[i] = b;
    }
    visible(ui->layers_panel, false);
}

void flight_ui_set_wx_grid(flight_ui *ui, const flight_ui_wx_cell *cells, size_t count)
{
    if (!ui) return;
    if (!cells) count = 0;
    if (count > FLIGHT_UI_WX_CELLS) count = FLIGHT_UI_WX_CELLS;
    if (count) memcpy(ui->wx_cells, cells, count * sizeof *cells);
    ui->wx_cell_count = count;
    if (ui->wx_layer) lv_obj_invalidate(ui->wx_layer);
}

void flight_ui_set_wx_airports(flight_ui *ui, const flight_ui_wx_airport *airports, size_t count)
{
    if (!ui) return;
    if (!airports) count = 0;
    if (count > FLIGHT_UI_WX_AIRPORTS) count = FLIGHT_UI_WX_AIRPORTS;
    for (size_t i = 0; i < count; ++i) {
        ui->wx_airports[i] = airports[i];
        ui->wx_airports[i].id[sizeof ui->wx_airports[i].id - 1] = 0;
    }
    ui->wx_airport_count = count;
    if (ui->wx_layer) lv_obj_invalidate(ui->wx_layer);
}

void flight_ui_set_wx_status(flight_ui *ui, const char *status)
{
    if (!ui || !ui->wx_status) return;
    lv_label_set_text(ui->wx_status, status ? status : "");
    wx_apply(ui);
}

unsigned flight_ui_wx_layers(const flight_ui *ui)
{
    return ui ? ui->wx_layers : 0;
}

void flight_ui_set_wx_layers(flight_ui *ui, unsigned layers)
{
    if (!ui) return;
    ui->wx_layers = layers & 0x3fu;
    wx_apply(ui);
}

void flight_ui_set_sectional(flight_ui *ui, const void *image, float anchor_east,
                             float anchor_north)
{
    if (!ui) return;
    ui->sectional_src = image;
    if (!isfinite(anchor_east) || !isfinite(anchor_north)) anchor_east = anchor_north = 0;
    if (anchor_east != ui->sectional_anchor_east || anchor_north != ui->sectional_anchor_north) {
        ui->sectional_anchor_east = anchor_east;
        ui->sectional_anchor_north = anchor_north;
        ui->shift_valid = false;
    }
    wx_apply(ui);
    apply_view_shift(ui);
}

flight_ui *flight_ui_create(lv_obj_t *screen, flight_ui_dispatch dispatch, void *context)
{
    static const char *tab_map[] = {"METAR", "TAF", "ATIS", "ASOS", "AWOS", ""};
    flight_ui *ui = lv_malloc_zeroed(sizeof *ui);
    if (!ui) return NULL;
    ui->dispatch = dispatch;
    ui->context = context;
    ui->range_index = 4;
    ui->motion_range = 4;
    ui->root = panel(screen, 0, 0, FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT);
    lv_obj_set_style_bg_color(ui->root, lv_color_hex(0xe8eef0), 0);

    ui->map = panel(ui->root, 0, 0, FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT);
    lv_obj_set_style_radius(ui->map, 0, 0);
    lv_obj_set_style_bg_color(ui->map, lv_color_hex(0x0b1e24), 0);
    lv_obj_add_event_cb(ui->map, basemap_draw, LV_EVENT_DRAW_MAIN_END, ui);
    lv_obj_add_event_cb(ui->map, map_clicked, LV_EVENT_CLICKED, ui);
    ui->photo = lv_image_create(ui->map);
    ui->lights = lv_image_create(ui->map);
    /* The VIIRS mosaic is opaque. Add its light without replacing the base photo. */
    lv_image_set_blend_mode(ui->lights, LV_BLEND_MODE_ADDITIVE);
    ui->darkness = panel(ui->map, 0, 0, FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT);
    lv_obj_set_style_radius(ui->darkness, 0, 0);
    lv_obj_set_style_bg_color(ui->darkness, lv_color_black(), 0);
    lv_obj_remove_flag(ui->darkness, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_move_foreground(ui->lights);
    /* FC-25 sectional sits below the rain raster so radar colours stay visible. */
    ui->sectional = lv_image_create(ui->map);
    lv_obj_align(ui->sectional, LV_ALIGN_CENTER, 0, 0);
    lv_obj_remove_flag(ui->sectional, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_image_opa(ui->sectional, 200, 0);
    visible(ui->sectional, false);
    ui->rain = lv_image_create(ui->map);
    lv_obj_align(ui->rain, LV_ALIGN_CENTER, 0, 0);
    lv_obj_remove_flag(ui->rain, LV_OBJ_FLAG_CLICKABLE);
    visible(ui->rain, false);
    for (size_t i = 0; i < sizeof ui->rings / sizeof *ui->rings; ++i) {
        int diameter = FLIGHT_UI_HEIGHT * (i + 1) / 3;
        ui->rings[i] = panel(ui->map, (FLIGHT_UI_WIDTH - diameter) / 2,
                             (FLIGHT_UI_HEIGHT - diameter) / 2,
                             diameter, diameter);
        lv_obj_set_style_bg_opa(ui->rings[i], LV_OPA_TRANSP, 0);
        lv_obj_set_style_radius(ui->rings[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(ui->rings[i], RING_WIDTH, 0);
        lv_obj_set_style_outline_width(ui->rings[i], 1, 0);
        lv_obj_set_style_outline_color(ui->rings[i], lv_color_black(), 0);
        lv_obj_remove_flag(ui->rings[i], LV_OBJ_FLAG_CLICKABLE);
    }
    static const char *const compass[] = {"N", "E", "S", "W"};
    static const int compass_xy[4][2] = {{506, 34}, {790, 290}, {506, 552}, {222, 290}};
    for (unsigned i = 0; i < 4; ++i) {
        ui->compass[i] = label(ui->map, compass_xy[i][0], compass_xy[i][1], LV_SIZE_CONTENT, compass[i]);
        lv_obj_set_style_text_color(ui->compass[i], lv_color_hex(UI_CYAN), 0);
        lv_obj_set_style_bg_color(ui->compass[i], lv_color_hex(UI_NAVY), 0);
        lv_obj_set_style_bg_opa(ui->compass[i], LV_OPA_70, 0);
        lv_obj_set_style_pad_hor(ui->compass[i], 3, 0);
    }
    for (unsigned i = 0; i < 3; ++i) {
        const int r = FLIGHT_UI_HEIGHT * (int)(i + 1) / 6;
        ui->ring_labels[i] = label(ui->map, FLIGHT_UI_WIDTH / 2 + r * 707 / 1000 + 4,
                                   FLIGHT_UI_HEIGHT / 2 - r * 707 / 1000 - 18, LV_SIZE_CONTENT, "");
        lv_obj_set_style_text_color(ui->ring_labels[i], lv_color_hex(UI_TEXT), 0);
        lv_obj_set_style_bg_color(ui->ring_labels[i], lv_color_hex(UI_NAVY), 0);
        lv_obj_set_style_bg_opa(ui->ring_labels[i], LV_OPA_70, 0);
        lv_obj_set_style_pad_hor(ui->ring_labels[i], 3, 0);
    }
    ui->trail_layer = lv_label_create(ui->map); /* label class keeps the sweep the last plain object */
    lv_label_set_text(ui->trail_layer, "");
    at(ui->trail_layer, 0, 0, FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT);
    lv_obj_remove_flag(ui->trail_layer, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui->trail_layer, trail_draw, LV_EVENT_DRAW_MAIN_END, ui);
    /* First-boot setup instructions (label class: keeps the sweep the last plain object). */
    ui->setup_card = label(ui->map, 202, 150, 620, "");
    lv_obj_set_style_bg_color(ui->setup_card, lv_color_hex(UI_NAVY), 0);
    lv_obj_set_style_bg_opa(ui->setup_card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(ui->setup_card, lv_color_hex(UI_CYAN), 0);
    lv_obj_set_style_border_width(ui->setup_card, 1, 0);
    lv_obj_set_style_radius(ui->setup_card, 6, 0);
    lv_obj_set_style_pad_all(ui->setup_card, 20, 0);
    lv_obj_set_style_text_line_space(ui->setup_card, 8, 0);
    lv_obj_set_style_text_color(ui->setup_card, lv_color_hex(UI_TEXT), 0);
    lv_obj_remove_flag(ui->setup_card, LV_OBJ_FLAG_CLICKABLE);
    visible(ui->setup_card, false);
    ui->sweep = panel(ui->map, 0, 0, FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT);
    lv_obj_set_style_bg_opa(ui->sweep, LV_OPA_TRANSP, 0);
    lv_obj_remove_flag(ui->sweep, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui->sweep, draw_sweep, LV_EVENT_DRAW_MAIN, ui);
    {
        ui->view_timer = lv_timer_create(view_anim_cb, 33, ui);
    }
    lv_obj_t *header = panel(ui->root, 8, 33, 604, 30);
    ui->header = header;
    chrome(header, LV_OPA_90);
    ui->location = label(header, 10, 6, 270, "Home location required");
    ui->status = label(header, 290, 6, 306, "Starting");
    lv_label_set_long_mode(ui->status, LV_LABEL_LONG_DOT);
    lv_obj_set_height(ui->status, 18);
    ui->map_status = label(ui->root, 16, 66, LV_SIZE_CONTENT, "Photo unavailable");
    lv_obj_set_style_pad_all(ui->map_status, 1, 0);
    lv_obj_set_style_radius(ui->map_status, 6, 0);
    lv_obj_set_style_bg_color(ui->map_status, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(ui->map_status, LV_OPA_80, 0);
    lv_obj_set_style_text_color(ui->map_status, lv_color_white(), 0);
    lv_obj_t *toolbar = panel(ui->root, 16, 530, 702, 44);
    ui->toolbar = toolbar;
    lv_obj_set_style_bg_opa(toolbar, LV_OPA_TRANSP, 0);
    lv_obj_t *range = button(toolbar, 0, 1, 136, "25 NM radius", range_clicked, ui);
    lv_obj_t *mode = button(toolbar, 146, 1, 96, "Map: Radar", mode_clicked, ui);
    ui->range_label = lv_obj_get_child(range, 0);
    ui->mode_label = lv_obj_get_child(mode, 0);
    button(toolbar, 252, 1, 90, "Theme", theme_clicked, ui);
    button(toolbar, 352, 1, 80, "Wi-Fi", wifi_clicked, ui);
    button(toolbar, 442, 1, 150, "Set home location", relocate_clicked, ui);

    button(toolbar, 602, 1, 100, "Settings", settings_clicked, ui);

    lv_obj_t *sidebar = panel(ui->root, 620, 52, 388, 484);
    ui->weather_panel = sidebar;
    chrome(sidebar, LV_OPA_90);
    ui->traffic = label(sidebar, 12, 14, 260, "Traffic unavailable");
    label(sidebar, 12, 82, 220, "Airport weather");
    button(sidebar, 278, 15, 98, "Phone", phone_clicked, ui);
    button(sidebar, 248, 61, 128, "Saved airports", favorite_clicked, ui);
    ui->station = at(lv_textarea_create(sidebar), 12, 108, 218, 42);
    lv_obj_set_style_bg_color(ui->station, lv_color_hex(UI_NAVY2), 0);
    lv_obj_set_style_border_color(ui->station, lv_color_hex(UI_CYAN), 0);
    lv_obj_set_style_border_width(ui->station, 1, 0);
    lv_textarea_set_one_line(ui->station, true);
    lv_textarea_set_max_length(ui->station, 4);
    lv_textarea_set_accepted_chars(ui->station, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz");
    lv_textarea_set_placeholder_text(ui->station, "Airport ICAO");
    lv_obj_add_event_cb(ui->station, show_keyboard, LV_EVENT_CLICKED, ui);
    button(sidebar, 242, 108, 134, "Lookup", station_submit, ui);
    lv_obj_t *tabs = at(lv_buttonmatrix_create(sidebar), 12, 160, 364, 46);
    lv_obj_set_style_pad_all(tabs, 4, 0);
    lv_obj_set_style_pad_column(tabs, 4, 0);
    lv_buttonmatrix_set_map(tabs, tab_map);
    lv_obj_set_style_bg_opa(tabs, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(tabs, 0, 0);
    lv_obj_set_style_bg_color(tabs, lv_color_hex(UI_NAVY2), LV_PART_ITEMS);
    lv_obj_set_style_text_color(tabs, lv_color_hex(UI_TEXT), LV_PART_ITEMS);
    lv_obj_set_style_border_color(tabs, lv_color_hex(UI_CYAN), LV_PART_ITEMS);
    lv_obj_set_style_border_width(tabs, 1, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(tabs, lv_color_hex(0x0e7490), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_buttonmatrix_set_button_ctrl_all(tabs, LV_BUTTONMATRIX_CTRL_CHECKABLE);
    lv_buttonmatrix_set_one_checked(tabs, true);
    lv_buttonmatrix_set_button_ctrl(tabs, 0, LV_BUTTONMATRIX_CTRL_CHECKED);
    lv_obj_add_event_cb(tabs, weather_changed, LV_EVENT_VALUE_CHANGED, ui);
    lv_obj_t *report = panel(sidebar, 12, 222, 364, 250);
    lv_obj_set_style_bg_opa(report, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(report, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(report, LV_OBJ_FLAG_SCROLL_MOMENTUM | LV_OBJ_FLAG_SCROLL_ELASTIC);
    ui->weather = label(report, 0, 0, 350, "Weather unavailable");

    ui->detail_panel = panel(ui->root, 620, 112, 388, 416);
    lv_obj_t *card = ui->detail_panel;
    chrome(card, LV_OPA_COVER);
    ui->detail_title = label(card, 18, 25, 250, "");
    lv_obj_set_style_text_letter_space(ui->detail_title, 2, 0);
    lv_obj_t *close = button(card, 278, 12, 96, "Close", close_detail, ui);
    ui->detail_close = close;


    lv_obj_t *body = panel(card, 12, 68, 364, 242);
    lv_obj_set_style_bg_color(body, lv_color_hex(0x07101d), 0);
    lv_obj_add_flag(body, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(body, LV_OBJ_FLAG_SCROLL_MOMENTUM | LV_OBJ_FLAG_SCROLL_ELASTIC);
    ui->detail = label(body, 14, 12, 332, "");
    lv_obj_set_style_text_color(ui->detail, lv_color_white(), 0);
    lv_obj_set_style_text_line_space(ui->detail, 8, 0);
    ui->detail_source = label(card, 18, 324, 352, "");
    lv_obj_set_style_text_color(ui->detail_source, lv_color_hex(0x8fb3c4), 0);

    ui->controls = button(ui->root, 892, 531, 116, "Controls", controls_clicked, ui);
    lv_obj_set_style_bg_opa(ui->controls, LV_OPA_90, 0);
    ui->rain_button = button(ui->root, 732, 531, 146, "Weather radar\nOff", rain_clicked, ui);
    lv_obj_set_style_text_align(lv_obj_get_child(ui->rain_button, 0), LV_TEXT_ALIGN_CENTER, 0);
    ui->rain_status = label(ui->root, 16, 86, 570, "");
    lv_obj_set_style_bg_color(ui->rain_status, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(ui->rain_status, LV_OPA_90, 0);
    lv_obj_set_style_text_color(ui->rain_status, lv_color_white(), 0);
    lv_obj_set_style_pad_all(ui->rain_status, 3, 0);
    visible(ui->rain_status, false);
    ui->keyboard = at(lv_keyboard_create(ui->root), 408, 353, 600, 223);
    lv_obj_set_style_bg_color(ui->keyboard, lv_color_hex(UI_NAVY), 0);
    lv_obj_set_style_bg_color(ui->keyboard, lv_color_hex(UI_NAVY2), LV_PART_ITEMS);
    lv_obj_set_style_text_color(ui->keyboard, lv_color_hex(UI_TEXT), LV_PART_ITEMS);
    lv_keyboard_set_mode(ui->keyboard, LV_KEYBOARD_MODE_TEXT_UPPER);
    lv_keyboard_set_textarea(ui->keyboard, ui->station);
    lv_obj_add_event_cb(ui->keyboard, station_submit, LV_EVENT_READY, ui);
    lv_obj_add_event_cb(ui->keyboard, station_submit, LV_EVENT_CANCEL, ui);
    visible(ui->keyboard, false);

    ui->confirm = panel(ui->root, 272, 213, 480, 174);
    chrome(ui->confirm, LV_OPA_COVER);
    label(ui->confirm, 24, 24, 432, "Open home location setup? Your current home stays active until you confirm new coordinates.");
    button(ui->confirm, 24, 108, 138, "Cancel", cancel_relocate, ui);
    button(ui->confirm, 290, 108, 166, "Continue", confirm_relocate, ui);
    visible(ui->confirm, false);
    ui->settings = panel(ui->root, 0, 0, FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT);
    lv_obj_set_style_bg_opa(ui->settings, LV_OPA_TRANSP, 0);
    /* Presets and Close keep their original positions; the picker extends below. */
    lv_obj_t *settings_card = panel(ui->settings, 272, 200, 480, 364);
    chrome(settings_card, LV_OPA_COVER);
    label(settings_card, 20, 20, 220, "Radar and aircraft color");
    for (unsigned color = 0; color < FLIGHT_RING_COLOR_COUNT; ++color) {
        lv_obj_t *option = button(settings_card, 20 + 112 * color, 58, 102,
                                  ring_colors[color].name, ring_color_clicked, ui);
        ui->ring_options[color] = option;
        lv_color_t swatch = lv_color_hex(ring_colors[color].rgb);
        lv_obj_set_style_bg_color(option, swatch, LV_STATE_DEFAULT);
        lv_obj_set_style_bg_color(option, swatch, LV_STATE_CHECKED);
        lv_obj_set_style_bg_color(option, swatch, LV_STATE_PRESSED);
        lv_obj_set_style_bg_color(option, swatch, LV_STATE_CHECKED | LV_STATE_PRESSED);
        lv_obj_set_style_text_color(lv_obj_get_child(option, 0), lv_color_black(), 0);
        lv_obj_set_style_border_color(option, lv_color_black(), LV_STATE_CHECKED);
        lv_obj_set_style_border_width(option, 3, LV_STATE_CHECKED);
    }
    button(settings_card, 350, 108, 98, "Close", settings_clicked, ui);
    label(settings_card, 20, 164, 300, "Custom color");
    ui->hue = picker_slider(ui, settings_card, 196, "Hue", 359, 0);
    ui->sat = picker_slider(ui, settings_card, 234, "Sat", 100, 0);
    ui->val = picker_slider(ui, settings_card, 272, "Bri", 100, 100);
    ui->preview = panel(settings_card, 376, 164, 84, 128);
    lv_obj_set_style_border_width(ui->preview, 2, 0);
    lv_obj_set_style_bg_opa(ui->preview, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(ui->preview, lv_color_white(), 0);
    button(settings_card, 20, 308, 140, "Use custom", picker_apply, ui);
    ui->custom_rgb = -1;
    lv_obj_set_style_text_color(ui->root, lv_color_hex(UI_TEXT), 0);
    create_layers(ui); /* before the chrome so the chrome stays the last root children */
    create_chrome(ui);
    flight_ui_set_alt_filter(ui, FLIGHT_ALT_ALL);
    flight_ui_set_ring_color(ui, FLIGHT_RING_WHITE);
    show_controls(ui, false);
    apply_mode(ui);
    ui->sweep_tick = lv_tick_get();
    ui->sweep_timer = lv_timer_create(update_sweep, SWEEP_FRAME_MS, ui);
    if (!ui->sweep_timer) {
        flight_ui_destroy(ui);
        return NULL;
    }
    lv_timer_ready(ui->sweep_timer);
    return ui;
}

static void update_source(lv_obj_t *image, const void *next, bool scale_to_map)
{
    const void *current = lv_image_get_src(image);
    if (current == next) return;
    if (lv_image_src_get_type(current) == LV_IMAGE_SRC_FILE &&
        lv_image_src_get_type(next) == LV_IMAGE_SRC_FILE && strcmp(current, next) == 0)
        return;
    lv_image_set_src(image, NULL);
    if (!next) return;

    lv_image_header_t header;
    if (lv_image_decoder_get_info(next, &header) != LV_RESULT_OK || !header.w || !header.h)
        return;
    if (scale_to_map) {
        if (FLIGHT_UI_WIDTH % header.w || FLIGHT_UI_HEIGHT % header.h ||
            FLIGHT_UI_WIDTH / header.w != FLIGHT_UI_HEIGHT / header.h)
            return;
    } else if (header.w != FLIGHT_UI_WIDTH || header.h != FLIGHT_UI_HEIGHT) {
        return;
    }

    lv_image_set_src(image, next);
    if (scale_to_map) {
        lv_image_set_pivot(image, header.w / 2, header.h / 2);
        lv_image_set_antialias(image, true);
        lv_image_set_scale(image, LV_SCALE_NONE * FLIGHT_UI_WIDTH / header.w);
    }
    lv_obj_align(image, LV_ALIGN_CENTER, 0, 0);
}

static void render_detail(flight_ui *ui, const flight_ui_view *view,
                          const flight_ui_track *selected, bool follow)
{
    if (selected) {
        bool changed = strcmp(ui->selected_id, selected->id) != 0;
        if (changed)
            memcpy(ui->selected_id, selected->id, sizeof ui->selected_id);
        const char *name = selected->label && *selected->label ? selected->label : selected->id;
        const char prefix[] = "AIRCRAFT  /  ";
        const char *title = lv_label_get_text(ui->detail_title);
        if (strncmp(title, prefix, sizeof prefix - 1) ||
            strcmp(title + sizeof prefix - 1, name))
            lv_label_set_text_fmt(ui->detail_title, "%s%s", prefix, name);

        /* Match the actual marker rectangle, including the callsign below the
         * symbol. Preserve a small horizontal return margin to avoid jitter. */
        const int x = (FLIGHT_UI_WIDTH - MARKER_WIDTH) / 2 +
                      (int)(selected->east * FLIGHT_UI_HEIGHT / 2) + ui->shift_x;
        const int y = FLIGHT_UI_HEIGHT / 2 - MARKER_ANCHOR_Y -
                      (int)(selected->north * FLIGHT_UI_HEIGHT / 2) + ui->shift_y;
        const bool rows = y + MARKER_HEIGHT > 112 && y < 528;
        const bool columns = x + MARKER_WIDTH > 620 && x < 1008;
        bool left = rows && (columns ||
                    (!changed && ui->detail_left && x + MARKER_WIDTH > 604 && x < 1008));
        /* Follow mode: the camera eases the followed marker back to the screen
         * centre after every feed update, so its instantaneous x swings into the
         * panel's column for a few frames each tick. Choosing the side from that
         * transient flipped the panel left/right every second (PR #75 video).
         * The followed marker settles at the centre, clear of either panel, so
         * lock the side for the whole follow: keep the current side, and a newly
         * followed selection takes the right-hand (default) side. */
        if (follow) left = changed ? false : ui->detail_left;
        if (left != ui->detail_left && !lv_obj_has_state(ui->detail_close, LV_STATE_PRESSED)) {
            ui->detail_left = left;
            lv_obj_set_x(ui->detail_panel, left ? 16 : 620);
        }
        if (changed || strcmp(lv_label_get_text(ui->detail), view->detail)) {
            lv_label_set_text(ui->detail, view->detail);
            lv_obj_t *body = lv_obj_get_parent(ui->detail);
            lv_obj_update_layout(body);
            if (changed) lv_obj_scroll_to_y(body, 0, LV_ANIM_OFF);
            else lv_obj_readjust_scroll(body, LV_ANIM_OFF);
        }
        const char *source = lv_label_get_text(ui->traffic);
        if (strcmp(lv_label_get_text(ui->detail_source), source))
            lv_label_set_text(ui->detail_source, source);
    } else if (ui->selected_id[0]) {
        ui->selected_id[0] = 0;
        lv_label_set_text(ui->detail, "");
    } else {
        return;
    }
    bool controls = !lv_obj_has_flag(ui->toolbar, LV_OBJ_FLAG_HIDDEN);
    visible(ui->weather_panel, controls && !selected);
    visible(ui->detail_panel, selected);
}


/* ---- Follow view -------------------------------------------------------------
 * While the follow chip is shown, the view centre eases toward the followed
 * (selected) aircraft so it stays centred; when follow ends the centre eases back
 * to home. Every map layer is placed through flight_view_project()/
 * flight_view_layer_shift() with this centre. */
enum { VIEW_ANIM_MS = 33, VIEW_SETTLE_PX = 1, FOLLOW_ACQUIRE_MS = 900 };
#define VIEW_EASE 0.16f


static void apply_view_shift(flight_ui *ui)
{
    int dx, dy;
    flight_view_layer_shift(ui->view_east, ui->view_north, &dx, &dy);
    if (ui->shift_valid && dx == ui->shift_x && dy == ui->shift_y) return;
    ui->shift_x = dx;
    ui->shift_y = dy;
    ui->shift_valid = true;
    lv_obj_align(ui->photo, LV_ALIGN_CENTER, dx, dy);
    lv_obj_align(ui->lights, LV_ALIGN_CENTER, dx, dy);
    int lx, ly;
    flight_view_anchored_shift(ui->view_east, ui->view_north, ui->rain_anchor_east,
                               ui->rain_anchor_north, &lx, &ly);
    lv_obj_align(ui->rain, LV_ALIGN_CENTER, lx, ly);
    lv_obj_set_pos(ui->darkness, dx, dy);
    for (size_t i = 0; i < sizeof ui->rings / sizeof *ui->rings; ++i) {
        int diameter = FLIGHT_UI_HEIGHT * (int)(i + 1) / 3;
        lv_obj_set_pos(ui->rings[i], (FLIGHT_UI_WIDTH - diameter) / 2 + dx,
                       (FLIGHT_UI_HEIGHT - diameter) / 2 + dy);
    }
    static const int compass_xy[4][2] = {{506, 34}, {790, 290}, {506, 552}, {222, 290}};
    for (unsigned i = 0; i < 4; ++i)
        lv_obj_set_pos(ui->compass[i], compass_xy[i][0] + dx, compass_xy[i][1] + dy);
    for (unsigned i = 0; i < 3; ++i) {
        const int r = FLIGHT_UI_HEIGHT * (int)(i + 1) / 6;
        lv_obj_set_pos(ui->ring_labels[i], FLIGHT_UI_WIDTH / 2 + r * 707 / 1000 + 4 + dx,
                       FLIGHT_UI_HEIGHT / 2 - r * 707 / 1000 - 18 + dy);
    }
    lv_obj_invalidate(ui->map);
    lv_obj_invalidate(ui->trail_layer);
    lv_obj_invalidate(ui->sweep);
    if (ui->sectional) {
        flight_view_anchored_shift(ui->view_east, ui->view_north, ui->sectional_anchor_east,
                                   ui->sectional_anchor_north, &lx, &ly);
        lv_obj_align(ui->sectional, LV_ALIGN_CENTER, lx, ly);
    }
    if (ui->wx_layer) lv_obj_invalidate(ui->wx_layer);
}

static void place_markers(flight_ui *ui);

static bool view_settled(const flight_ui *ui)
{
    int cx, cy, tx, ty;
    flight_view_layer_shift(ui->view_east, ui->view_north, &cx, &cy);
    flight_view_layer_shift(ui->target_east, ui->target_north, &tx, &ty);
    return abs(cx - tx) < VIEW_SETTLE_PX && abs(cy - ty) < VIEW_SETTLE_PX;
}

static void view_anim_cb(lv_timer_t *timer);
static void view_anim_cb(lv_timer_t *timer)
{
    flight_ui *ui = lv_timer_get_user_data(timer);
    /* Glide every aircraft between data renders, following or not. */
    bool gliding = false;
    for (size_t i = 0; i < FLIGHT_UI_TRACKS; ++i) {
        track_marker *marker = &ui->track[i];
        if (!marker->present) continue;
        const float e = marker->east, n = marker->north;
        motion_drawn(ui, marker->id, &marker->east, &marker->north);
        if (e != marker->east || n != marker->north) gliding = true;
    }
    if (ui->following) {
        if (!ui->follow_waiting)
            motion_drawn(ui, ui->follow_id, &ui->target_east, &ui->target_north);
        if (!ui->follow_locked) {
            /* Time-based acquisition from the centre at follow start to the gliding
             * aircraft: it reaches a moving target exactly, unlike an ease. */
            const uint32_t el = lv_tick_get() - ui->acquire_ms;
            if (el >= FOLLOW_ACQUIRE_MS || view_settled(ui)) {
                ui->follow_locked = true;
            } else {
                const float u = (float)el / (float)FOLLOW_ACQUIRE_MS;
                const float s = u * u * (3.0f - 2.0f * u); /* smoothstep */
                ui->view_east = ui->acquire_east + (ui->target_east - ui->acquire_east) * s;
                ui->view_north = ui->acquire_north + (ui->target_north - ui->acquire_north) * s;
                ui->shift_valid = false;
                apply_view_shift(ui);
                place_markers(ui);
                lv_obj_invalidate(ui->trail_layer);
                return;
            }
        }
        if (ui->follow_locked) {
            if (!gliding && ui->view_east == ui->target_east && ui->view_north == ui->target_north) return;
            ui->view_east = ui->target_east;
            ui->view_north = ui->target_north;
            ui->shift_valid = false;
            apply_view_shift(ui);
            place_markers(ui);
            lv_obj_invalidate(ui->trail_layer);
            return;
        }
    }
    if (view_settled(ui)) {
        if (!gliding && ui->view_east == ui->target_east && ui->view_north == ui->target_north) return;
        ui->view_east = ui->target_east;
        ui->view_north = ui->target_north;
    } else {
        ui->view_east += (ui->target_east - ui->view_east) * VIEW_EASE;
        ui->view_north += (ui->target_north - ui->view_north) * VIEW_EASE;
    }
    apply_view_shift(ui);
    place_markers(ui);
    if (gliding) lv_obj_invalidate(ui->trail_layer);
}

/* Markers move with the view between data renders, and appear or disappear as the
 * panned viewport uncovers or leaves them. */
static void place_markers(flight_ui *ui)
{
    for (size_t i = 0; i < FLIGHT_UI_TRACKS; ++i) {
        track_marker *marker = &ui->track[i];
        if (!marker->button || !marker->present) continue;
        const bool in = flight_ui_in_view(marker->east - ui->view_east, marker->north - ui->view_north, ui->view_photo);
        if (!in) {
            if (marker->shown) { marker->shown = false; visible(marker->button, false); }
            continue;
        }
        lv_obj_set_pos(marker->button,
                       (FLIGHT_UI_WIDTH - MARKER_WIDTH) / 2 + (int)(marker->east * FLIGHT_UI_HEIGHT / 2) + ui->shift_x,
                       FLIGHT_UI_HEIGHT / 2 - MARKER_ANCHOR_Y - (int)(marker->north * FLIGHT_UI_HEIGHT / 2) + ui->shift_y);
        if (!marker->shown) { marker->shown = true; visible(marker->button, true); }
    }
}


/* ---- Smooth motion between feed updates ---- */
enum { MOTION_DEFAULT_MS = 1000, MOTION_MIN_MS = 250, MOTION_MAX_MS = 5000, MOTION_FORGET_MS = 30000 };
#define MOTION_SNAP_RADII 0.5f

static void motion_eval(track_motion *m, uint32_t now)
{
    const uint32_t span = m->interval_ms ? m->interval_ms : MOTION_DEFAULT_MS;
    float u = (float)(uint32_t)(now - m->rep_ms) / (float)span;
    if (u > 1.0f) u = 1.0f;
    /* Delayed playback: glide to the latest report, arriving about when the next
     * report is due. The drawn position stays continuous and never runs ahead of
     * a reported position (nor past it when the feed is late). */
    const float end_e = m->rep_east;
    const float end_n = m->rep_north;
    m->east = m->from_east + (end_e - m->from_east) * u;
    m->north = m->from_north + (end_n - m->from_north) * u;
}

static void motion_snap(track_motion *m, float east, float north, uint32_t now)
{
    m->rep_east = m->prev_east = m->from_east = m->east = east;
    m->rep_north = m->prev_north = m->from_north = m->north = north;
    m->vel_east = m->vel_north = 0;
    m->have_prev = false;
    m->rep_ms = m->prev_ms = now;
    m->interval_ms = MOTION_DEFAULT_MS;
}

static track_motion *motion_find(flight_ui *ui, const char *id)
{
    for (size_t i = 0; i < FLIGHT_UI_TRACKS; ++i)
        if (ui->motion[i].used && !strcmp(ui->motion[i].id, id)) return &ui->motion[i];
    return NULL;
}

/* Record this render's reported position of one aircraft. */
static void motion_report(flight_ui *ui, const char *id, float east, float north, uint32_t now)
{
    track_motion *m = motion_find(ui, id);
    if (!m) {
        track_motion *oldest = NULL;
        for (size_t i = 0; i < FLIGHT_UI_TRACKS; ++i) {
            track_motion *c = &ui->motion[i];
            if (!c->used) { oldest = c; break; }
            if (c->current) continue; /* never evict an aircraft in the current snapshot */
            if (!oldest || (int32_t)(c->seen_ms - oldest->seen_ms) < 0) oldest = c;
        }
        if (!oldest) return; /* table full of current aircraft: draw the report directly */
        m = oldest;
        memset(m, 0, sizeof *m);
        m->used = true;
        m->current = true;
        memcpy(m->id, id, sizeof m->id);
        m->id[6] = 0;
        motion_snap(m, east, north, now);
        m->seen_ms = now;
        return;
    }
    m->seen_ms = now;
    if (east == m->rep_east && north == m->rep_north) return;
    motion_eval(m, now);
    const float jump = hypotf(east - m->rep_east, north - m->rep_north);
    if (jump > MOTION_SNAP_RADII) { /* repositioned, not flown: do not glide across the map */
        motion_snap(m, east, north, now);
        return;
    }
    const uint32_t dt = now - m->rep_ms;
    m->from_east = m->east;
    m->from_north = m->north;
    if (dt >= 50) {
        m->vel_east = (east - m->rep_east) / (float)dt;
        m->vel_north = (north - m->rep_north) / (float)dt;
        m->interval_ms = dt < MOTION_MIN_MS ? MOTION_MIN_MS : dt > MOTION_MAX_MS ? MOTION_MAX_MS : dt;
    }
    m->prev_east = m->rep_east;
    m->prev_north = m->rep_north;
    m->prev_ms = m->rep_ms;
    m->have_prev = true;
    m->rep_east = east;
    m->rep_north = north;
    m->rep_ms = now;
}

/* Drawn position of an aircraft: its glide position, or the report if untracked. */
static void motion_drawn(flight_ui *ui, const char *id, float *east, float *north)
{
    track_motion *m = id ? motion_find(ui, id) : NULL;
    if (!m) return;
    motion_eval(m, lv_tick_get());
    *east = m->east;
    *north = m->north;
}

/* Home-relative Mercator coordinates are bounded to valid terrestrial values;
   the 300 px/radius translation fits LVGL's signed coordinate range. The
   former 16-radius limit silently lost long follows at narrow zoom levels. */
static bool valid_follow_position(float east, float north)
{
    return isfinite(east) && isfinite(north) &&
           fabsf(east) <= 50000 && fabsf(north) <= 50000;
}

static bool view_set_target(flight_ui *ui, const flight_ui_view *view)
{
    if (view->follow && *view->follow && view->follow_id && strlen(view->follow_id) == 6) {
        const bool changed = !ui->following || strcmp(ui->follow_id, view->follow_id);
        if (changed) {
            ui->follow_locked = false;
            ui->acquire_ms = lv_tick_get();
            ui->acquire_east = ui->view_east;
            ui->acquire_north = ui->view_north;
            memcpy(ui->follow_id, view->follow_id, sizeof ui->follow_id);
        }
        ui->following = true;
        if (!view->follow_waiting && view->tracks) {
            for (size_t i = 0; i < LV_MIN(view->track_count, (size_t)FLIGHT_UI_TRACKS); ++i) {
                const flight_ui_track *t = &view->tracks[i];
                if (t->id && !strcmp(t->id, ui->follow_id) &&
                    valid_follow_position(t->east, t->north)) {
                    ui->target_east = t->east;
                    ui->target_north = t->north;
                    motion_drawn(ui, t->id, &ui->target_east, &ui->target_north);
                    ui->follow_waiting = false;
                    return true;
                }
            }
        }
        /* Missing report isn't Stop. Anchor the last reported position
           (reprojected by the controller after a range change), or the
           current camera if this is an initial acquisition without a fix. */
        if (view->follow_last_valid &&
            valid_follow_position(view->follow_last_east, view->follow_last_north)) {
            ui->target_east = view->follow_last_east;
            ui->target_north = view->follow_last_north;
        } else if (changed || !ui->follow_waiting) {
            ui->target_east = ui->view_east;
            ui->target_north = ui->view_north;
        }
        ui->follow_waiting = true;
        ui->follow_locked = true;
        ui->view_east = ui->target_east;
        ui->view_north = ui->target_north;
        return true;
    }
    /* Only an explicit end of intent returns the camera to Home. */
    ui->following = false;
    ui->follow_waiting = false;
    ui->follow_locked = false;
    ui->follow_id[0] = 0;
    ui->target_east = ui->target_north = 0;
    return false;
}

bool flight_ui_in_view(float east, float north, bool photo)
{
    return isfinite(east) && isfinite(north) &&
           fabsf(east) <= (float)FLIGHT_UI_WIDTH / FLIGHT_UI_HEIGHT && fabsf(north) <= 1.0f &&
           (photo || east * east + north * north <= 1.0f);
}

bool flight_ui_render(flight_ui *ui, const flight_ui_view *view)
{
    const uint32_t now_ms = lv_tick_get();
    /* Positions are in units of the selected radius: a range change rescales them all. */
    if (ui->motion_range != ui->range_index) {
        memset(ui->motion, 0, sizeof ui->motion);
        ui->motion_range = ui->range_index;
        if (ui->following && ui->follow_locked == false) {
            ui->acquire_ms = lv_tick_get();
            ui->acquire_east = ui->view_east;
            ui->acquire_north = ui->view_north;
        }
        ui->follow_locked = false;
    }
    /* Pass 1: mark every aircraft in this snapshot so allocation never evicts one. */
    for (size_t i = 0; i < FLIGHT_UI_TRACKS; ++i) ui->motion[i].current = false;
    for (size_t i = 0; view->tracks && i < LV_MIN(view->track_count, (size_t)FLIGHT_UI_TRACKS); ++i) {
        const flight_ui_track *t = &view->tracks[i];
        if (t->id && strlen(t->id) == 6) {
            track_motion *m = motion_find(ui, t->id);
            if (m) m->current = true;
        }
    }
    for (size_t i = 0; view->tracks && i < LV_MIN(view->track_count, (size_t)FLIGHT_UI_TRACKS); ++i) {
        const flight_ui_track *t = &view->tracks[i];
        if (t->id && strlen(t->id) == 6 && isfinite(t->east) && isfinite(t->north))
            motion_report(ui, t->id, t->east, t->north, now_ms);
    }
    const bool follow = view_set_target(ui, view);
    apply_view_shift(ui);
    lv_label_set_text(ui->status, view->status ? view->status : "Offline");
    lv_label_set_text(ui->location, view->location ? view->location : "Home location required");
    lv_label_set_text(ui->traffic, view->traffic ? view->traffic : "Traffic unavailable");
    lv_label_set_text(ui->bottom_wifi, view->wifi ? view->wifi : "Wi-Fi --");
    lv_label_set_text(ui->bottom_age, view->updated ? view->updated : "Updated --");
    lv_label_set_text(ui->bottom_clock, view->clock ? view->clock : "--:--");
    const bool banner = view->alert && view->alert[0] &&
                        (ui->alerts & (view->alert_emergency ? FLIGHT_ALERTS_EMERGENCY : FLIGHT_ALERTS_NEW));
    if (banner) {
        if (strcmp(lv_label_get_text(ui->banner), view->alert)) lv_label_set_text(ui->banner, view->alert);
        lv_obj_set_style_bg_color(ui->banner, lv_color_hex(view->alert_emergency ? UI_RED : UI_NAVY), 0);
        lv_obj_set_style_border_color(ui->banner, lv_color_hex(view->alert_emergency ? 0xffffff : UI_CYAN), 0);
    }
    visible(ui->banner, banner);
    if (follow) {
        char chip[72];
        snprintf(chip, sizeof chip, "%.48s  |  STOP", view->follow);
        if (strcmp(lv_label_get_text(ui->follow_chip), chip))
            lv_label_set_text(ui->follow_chip, chip);
        lv_obj_set_style_bg_color(ui->follow_chip,
                                  lv_color_hex(ui->follow_waiting ? 0x92400e : 0x0e7490), 0);
    }
    visible(ui->follow_chip, follow);
    const bool setup = view->setup && view->setup[0];
    if (setup && strcmp(lv_label_get_text(ui->setup_card), view->setup)) lv_label_set_text(ui->setup_card, view->setup);
    visible(ui->setup_card, setup);
    if (setup) lv_obj_move_foreground(ui->setup_card); /* above markers; first boot only */
    size_t points = view->trail ? LV_MIN(view->trail_points, (size_t)FLIGHT_UI_TRAIL_POINTS) : 0;
    if (points != ui->trail_count || (points && memcmp(ui->trail, view->trail, points * 2 * sizeof(float)))) {
        if (points) memcpy(ui->trail, view->trail, points * 2 * sizeof(float));
        ui->trail_count = points;
        lv_obj_invalidate(ui->trail_layer);
    }
    const char *report = view->weather ? view->weather : "Weather unavailable";
    if (strcmp(lv_label_get_text(ui->weather), report) != 0) {
        lv_label_set_text(ui->weather, report);
        lv_obj_update_layout(ui->weather);
        lv_obj_readjust_scroll(lv_obj_get_parent(ui->weather), LV_ANIM_OFF);
    }
    bool rain = ui->rain_level && view->rain && view->rain_status;
    if (rain && lv_image_get_src(ui->rain) != view->rain)
        lv_image_set_src(ui->rain, view->rain);
    if (rain && isfinite(view->rain_anchor_east) && isfinite(view->rain_anchor_north)) {
        ui->rain_anchor_east = view->rain_anchor_east;
        ui->rain_anchor_north = view->rain_anchor_north;
    } else {
        ui->rain_anchor_east = ui->rain_anchor_north = 0;
    }
    visible(ui->rain, rain);
    visible(ui->rain_status, ui->rain_level != 0);
    if (ui->rain_level)
        lv_label_set_text(ui->rain_status, view->rain_status ? view->rain_status : "Precipitation unavailable");
    if (!(ui->night_active && same_source(ui->photo_src, view->photo)))
        update_source(ui->photo, view->photo, false);
    const char *map_status = view->map_status ? view->map_status : "Photo unavailable";
    if (view->photo && !lv_image_get_src(ui->photo)) map_status = "Full-resolution photo unavailable";
    /* Never credit imagery that is not on screen. */
    else if (!lv_image_get_src(ui->photo) && strstr(map_status, "Sentinel")) map_status = "Aerial imagery unavailable";
    lv_label_set_text(ui->map_status, map_status);
    update_lights(ui, view->lights);
    bool night = update_night(ui, view);
    lv_obj_set_style_bg_opa(ui->darkness, night ? LV_OPA_TRANSP : view->darkness, 0);
    lv_obj_set_style_image_opa(ui->lights, view->lights_opacity, 0);
    bool showing_photo = apply_mode(ui);
    if (night) visible(ui->lights, false); /* the glow is already in the composite */
    const flight_ui_track *selected = NULL;
    const unsigned span = aircraft_span(ranges[ui->range_index]);
    const lv_color_t color = lv_obj_get_style_border_color(ui->rings[0], LV_PART_MAIN);
    for (size_t i = 0; i < FLIGHT_UI_TRACKS; ++i) {
        track_marker *marker = &ui->track[i];
        const flight_ui_track *track = view->tracks && i < view->track_count ? &view->tracks[i] : NULL;
        const bool valid = track && track->id && strlen(track->id) == 6 &&
                           isfinite(track->east) && isfinite(track->north);
        float drawn_east = valid ? track->east : 0, drawn_north = valid ? track->north : 0;
        if (valid) motion_drawn(ui, track->id, &drawn_east, &drawn_north);
        const bool in = valid && flight_ui_in_view(drawn_east - ui->view_east,
                                                  drawn_north - ui->view_north, showing_photo);
        const bool moving = follow || !view_settled(ui);
        /* Populate every candidate's identity and label before the animation may reveal it.
         * At rest keep legacy clipping; never resurrect an offscreen stale slot. */
        marker->present = valid && (in || moving);
        if (valid) {
            marker->east = track->east;
            marker->north = track->north;
            motion_drawn(ui, track->id, &marker->east, &marker->north);
        }
        if (!marker->present) {
            marker->pressed = false;
            marker->shown = false;
            if (marker->button) {
                lv_obj_remove_state(marker->button, LV_STATE_CHECKED);
                visible(marker->button, false);
            }
            continue;
        }
        if (!marker->button) {
            marker->button = button(ui->map, 0, 0, MARKER_WIDTH, "", track_clicked, ui);
            lv_obj_set_height(marker->button, MARKER_HEIGHT);
            lv_obj_set_style_bg_opa(marker->button, LV_OPA_TRANSP, LV_PART_MAIN);
            lv_obj_set_style_shadow_width(marker->button, 0, LV_PART_MAIN);
            lv_obj_set_style_border_width(marker->button, 0, LV_PART_MAIN);
            lv_obj_set_style_border_width(marker->button, 0, LV_STATE_CHECKED);
            lv_obj_set_style_pad_all(marker->button, 0, LV_PART_MAIN);
            lv_obj_set_style_bg_opa(marker->button, LV_OPA_TRANSP, LV_STATE_CHECKED);
            lv_obj_add_event_cb(marker->button, track_pressed, LV_EVENT_PRESSED, marker);
            lv_obj_add_event_cb(marker->button, draw_track_bearing, LV_EVENT_DRAW_POST, marker);
            marker->label = lv_obj_get_child(marker->button, 0);
            lv_obj_set_style_bg_color(marker->label, lv_color_hex(0x101b24), 0);
            lv_obj_set_style_bg_opa(marker->label, LV_OPA_90, 0);
            lv_obj_set_style_radius(marker->label, 3, 0);
            lv_obj_set_style_pad_hor(marker->label, 3, 0);
            lv_obj_align(marker->label, LV_ALIGN_BOTTOM_MID, 0, 0);
        }
        /* A click must not select a new occupant of a sorted marker slot. */
        if (marker->pressed && strcmp(marker->id, track->id)) marker->pressed = false;
        memcpy(marker->id, track->id, sizeof marker->id);
        int16_t bearing = track_bearing(track);
        char caption[24];
        snprintf(caption, sizeof caption, "%.16s%s", track->label ? track->label : track->id,
                 bearing == BEARING_UNKNOWN ? " ?" : "");
        if (strcmp(lv_label_get_text(marker->label), caption)) lv_label_set_text(marker->label, caption);
        const uint8_t symbol = (uint8_t)flight_symbol_for_category(track->category);
        if (marker->bearing != bearing || marker->span != span || !lv_color_eq(marker->color, color) ||
            marker->symbol != symbol || marker->emergency != track->emergency) {
            marker->symbol = symbol;
            marker->emergency = track->emergency;
            marker->bearing = bearing;
            marker->span = span;
            marker->color = color;
            lv_obj_invalidate(marker->button);
        }
        bool selected_track = view->selected_id && view->detail && *view->detail &&
                              !strcmp(view->selected_id, track->id);
        if (selected_track && (in || (follow && !strcmp(ui->follow_id, track->id))))
            selected = track;
        if (selected_track != lv_obj_has_state(marker->button, LV_STATE_CHECKED)) {
            if (selected_track) lv_obj_add_state(marker->button, LV_STATE_CHECKED);
            else lv_obj_remove_state(marker->button, LV_STATE_CHECKED);
            lv_obj_invalidate(marker->button);
        }
        lv_obj_set_pos(marker->button, (FLIGHT_UI_WIDTH - MARKER_WIDTH) / 2 + (int)(marker->east * FLIGHT_UI_HEIGHT / 2) + ui->shift_x,
                       FLIGHT_UI_HEIGHT / 2 - MARKER_ANCHOR_Y - (int)(marker->north * FLIGHT_UI_HEIGHT / 2) + ui->shift_y);
        marker->shown = in;
        if (!in) marker->pressed = false;
        visible(marker->button, in);
    }
    ui->view_photo = showing_photo;
    ui->shift_valid = false; /* image sources above may have re-centred a layer */
    apply_view_shift(ui);
    place_markers(ui);
    render_detail(ui, view, selected, follow);
    /* The LAYERS card sits above the settings page and station keyboard in z-order;
     * hide it while either overlay is open so it cannot cover or intercept them. */
    if (ui->layers_panel) {
        const bool controls = !lv_obj_has_flag(ui->toolbar, LV_OBJ_FLAG_HIDDEN);
        const bool overlay = !lv_obj_has_flag(ui->settings, LV_OBJ_FLAG_HIDDEN) ||
                             !lv_obj_has_flag(ui->keyboard, LV_OBJ_FLAG_HIDDEN);
        visible(ui->layers_panel, controls && !overlay);
    }
    return selected != NULL;
}

void flight_ui_restore(flight_ui *ui, unsigned range_tenths_nm, bool photo_mode, unsigned theme)
{
    for (size_t i = 0; i < sizeof ranges / sizeof *ranges; ++i) {
        if (ranges[i] == range_tenths_nm) ui->range_index = i;
    }
    ui->photo_mode = photo_mode;
    ui->theme = !!theme;
    char text[24];
    format_range(text, sizeof text, ranges[ui->range_index]);
    lv_label_set_text(ui->range_label, text);
    lv_label_set_text(ui->mode_label, photo_mode ? "Map: Photo" : "Map: Radar");
    update_range_text(ui);
    lv_obj_set_style_bg_color(ui->map, lv_color_hex(ui->theme ? 0x241b14 : 0x0b1e24), 0);
    apply_mode(ui);
}

static void apply_accent(flight_ui *ui, lv_color_t accent)
{
    lv_obj_set_style_text_color(ui->detail_title, accent, 0);
    for (size_t i = 0; i < FLIGHT_UI_TRACKS; ++i) {
        track_marker *marker = &ui->track[i];
        if (marker->button) {
            marker->color = accent;
            lv_obj_invalidate(marker->button);
        }
    }
    for (size_t i = 0; i < sizeof ui->rings / sizeof *ui->rings; ++i)
        lv_obj_set_style_border_color(ui->rings[i], accent, 0);
}

void flight_ui_set_ring_color(flight_ui *ui, unsigned color)
{
    if (color >= FLIGHT_RING_COLOR_COUNT) color = FLIGHT_RING_WHITE;
    if (ui->custom_rgb < 0 && lv_obj_has_state(ui->ring_options[color], LV_STATE_CHECKED)) return;
    ui->custom_rgb = -1;
    apply_accent(ui, lv_color_hex(ring_colors[color].rgb));
    for (unsigned i = 0; i < FLIGHT_RING_COLOR_COUNT; ++i) {
        if (i == color) lv_obj_add_state(ui->ring_options[i], LV_STATE_CHECKED);
        else lv_obj_remove_state(ui->ring_options[i], LV_STATE_CHECKED);
    }
}

void flight_ui_set_ring_rgb(flight_ui *ui, uint32_t rgb)
{
    rgb &= FLIGHT_COLOR_RGB_MASK;
    if (ui->custom_rgb == (int32_t)rgb) return;
    ui->custom_rgb = (int32_t)rgb;
    apply_accent(ui, lv_color_hex(rgb));
    for (unsigned i = 0; i < FLIGHT_RING_COLOR_COUNT; ++i)
        lv_obj_remove_state(ui->ring_options[i], LV_STATE_CHECKED);
    unsigned h, s, v;
    flight_color_rgb_to_hsv(rgb, &h, &s, &v);
    lv_slider_set_value(ui->hue, (int32_t)h, LV_ANIM_OFF);
    lv_slider_set_value(ui->sat, (int32_t)s, LV_ANIM_OFF);
    lv_slider_set_value(ui->val, (int32_t)v, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(ui->preview, lv_color_hex(rgb), 0);
}

void flight_ui_destroy(flight_ui *ui)
{
    if (!ui) return;
    if (ui->sweep_timer) lv_timer_delete(ui->sweep_timer);
    if (ui->view_timer) lv_timer_delete(ui->view_timer);
    /* Detach and free the composite while the photo object is still alive. */
    release_night(ui);
    lv_obj_delete(ui->root);
    if (ui->lights_buf) lv_draw_buf_destroy(ui->lights_buf);
    lv_free(ui);
}

/* Host-test hook (not in the public header): number of night composite build attempts. */
unsigned flight_ui_test_night_builds(const flight_ui *ui)
{
    return ui ? ui->night_builds : 0;
}

void flight_ui_get_view(const flight_ui *ui, float *east, float *north)
{
    if (east) *east = ui ? ui->view_east : 0;
    if (north) *north = ui ? ui->view_north : 0;
}

void flight_ui_get_view_target(const flight_ui *ui, float *east, float *north)
{
    if (east) *east = ui ? ui->target_east : 0;
    if (north) *north = ui ? ui->target_north : 0;
}
