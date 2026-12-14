#include "flight_ui.h"
#include "aircraft_mask.h"
#include "src/draw/lv_image_decoder_private.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "flight_color.h"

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
} track_marker;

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
    lv_obj_set_style_bg_color(result, lv_color_hex(0x14587c), 0);
    lv_obj_center(label(result, 0, 0, LV_SIZE_CONTENT, text));
    lv_obj_add_event_cb(result, callback, LV_EVENT_CLICKED, ui);
    return result;
}

static void emit(flight_ui *ui, flight_ui_action action, unsigned value, const char *text)
{
    if (ui->dispatch) ui->dispatch(action, value, text, ui->context);
}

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
    lv_point_precise_t center = {area.x1 + FLIGHT_UI_WIDTH / 2, area.y1 + FLIGHT_UI_HEIGHT / 2};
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
    int center_x = area.x1 + FLIGHT_UI_WIDTH / 2;
    int center_y = area.y1 + FLIGHT_UI_HEIGHT / 2;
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
    if (!ui->basemap) return;
    lv_layer_t *layer = lv_event_get_layer(event);
    const int cx = FLIGHT_UI_WIDTH / 2, cy = FLIGHT_UI_HEIGHT / 2, step = FLIGHT_UI_HEIGHT / 6;
    const lv_color_t ink = lv_color_hex(ui->theme ? 0xd9c3a5 : 0x9fc7d6);
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = ink;
    line.width = 1;
    line.opa = 34;
    for (int k = -5; k <= 5; ++k) {
        line.p1.x = line.p2.x = cx + k * step;
        line.p1.y = 0; line.p2.y = FLIGHT_UI_HEIGHT;
        lv_draw_line(layer, &line);
        if (k >= -3 && k <= 3) {
            line.p1.x = 0; line.p2.x = FLIGHT_UI_WIDTH;
            line.p1.y = line.p2.y = cy + k * step;
            lv_draw_line(layer, &line);
        }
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

    lv_draw_label_dsc_t text;
    lv_draw_label_dsc_init(&text);
    text.color = ink;
    text.opa = 200;
    text.font = lv_font_get_default();
    text.align = LV_TEXT_ALIGN_CENTER;
    text.text_local = 1;
    static const char *const cardinals[4] = {"N", "E", "S", "W"};
    for (int i = 0; i < 4; ++i) {
        int32_t s = lv_trigo_sin(i * 90), c = lv_trigo_sin(i * 90 + 90);
        int tx = cx + ((radius - 36) * s) / LV_TRIGO_SIN_MAX, ty = cy - ((radius - 36) * c) / LV_TRIGO_SIN_MAX;
        lv_area_t at_area = {tx - 14, ty - 10, tx + 14, ty + 10};
        text.text = cardinals[i];
        lv_draw_label(layer, &text, &at_area);
    }
    /* Distance of each ring from the home position, along the east axis. */
    const unsigned tenths = ranges[ui->range_index];
    for (unsigned ring = 1; ring <= 3; ++ring) {
        unsigned value = (tenths * ring * 2 + 3) / 6;
        char label_text[16];
        if (value % 10) snprintf(label_text, sizeof label_text, "%u.%u NM", value / 10, value % 10);
        else snprintf(label_text, sizeof label_text, "%u NM", value / 10);
        int tx = cx + (int)ring * step + 6;
        lv_area_t at_area = {tx, cy + 4, tx + 70, cy + 24};
        text.align = LV_TEXT_ALIGN_LEFT;
        text.text = label_text;
        lv_draw_label(layer, &text, &at_area);
    }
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
    visible(ui->detail_panel, show && ui->selected_id[0]);
    if (!show) {
        visible(ui->keyboard, false);
        visible(ui->settings, false);
    }
    lv_obj_align(ui->map_status, show ? LV_ALIGN_TOP_LEFT : LV_ALIGN_BOTTOM_LEFT,
                 16, show ? 47 : -14);
    lv_label_set_text(lv_obj_get_child(ui->controls, 0), show ? "Done" : "Controls");
}

static void controls_clicked(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    show_controls(ui, lv_obj_has_flag(ui->toolbar, LV_OBJ_FLAG_HIDDEN));
}

static void settings_clicked(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
    visible(ui->keyboard, false);
    visible(ui->settings, lv_obj_has_flag(ui->settings, LV_OBJ_FLAG_HIDDEN));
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

    lv_draw_image_dsc_t icon;
    lv_draw_image_dsc_init(&icon);
    icon.pivot = (lv_point_t){half, half};
    icon.rotation = marker->bearing == BEARING_UNKNOWN ? 0 : marker->bearing * 10;
    icon.scale_x = icon.scale_y = LV_SCALE_NONE * marker->span / AIRCRAFT_MASK_SPAN;
    icon.antialias = true;
    icon.recolor_opa = LV_OPA_COVER;
    icon.src = &aircraft_outline;
    icon.recolor = lv_color_black();
    lv_draw_image(layer, &icon, &area);
    icon.src = &aircraft_silhouette;
    icon.recolor = marker->color;
    lv_draw_image(layer, &icon, &area);
}

static void close_detail(lv_event_t *event)
{
    flight_ui *ui = lv_event_get_user_data(event);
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
            show_controls(ui, true);
            emit(ui, FLIGHT_UI_TRACK, 0, ui->track[i].id);
            return;
        }
    }
}

bool flight_ui_rain_enabled(const flight_ui *ui)
{
    return ui && ui->rain_level;
}

static void rain_clicked(lv_event_t *e)
{
    flight_ui *ui = lv_event_get_user_data(e);
    ui->rain_level = (ui->rain_level + 1) % 3;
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

flight_ui *flight_ui_create(lv_obj_t *screen, flight_ui_dispatch dispatch, void *context)
{
    static const char *tab_map[] = {"METAR", "TAF", "ATIS", "ASOS", "AWOS", ""};
    flight_ui *ui = lv_malloc_zeroed(sizeof *ui);
    if (!ui) return NULL;
    ui->dispatch = dispatch;
    ui->context = context;
    ui->range_index = 4;
    ui->root = panel(screen, 0, 0, FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT);
    lv_obj_set_style_bg_color(ui->root, lv_color_hex(0xe8eef0), 0);

    ui->map = panel(ui->root, 0, 0, FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT);
    lv_obj_set_style_radius(ui->map, 0, 0);
    lv_obj_set_style_bg_color(ui->map, lv_color_hex(0x0b1e24), 0);
    lv_obj_add_event_cb(ui->map, basemap_draw, LV_EVENT_DRAW_MAIN_END, ui);
    ui->photo = lv_image_create(ui->map);
    ui->lights = lv_image_create(ui->map);
    /* The VIIRS mosaic is opaque. Add its light without replacing the base photo. */
    lv_image_set_blend_mode(ui->lights, LV_BLEND_MODE_ADDITIVE);
    ui->darkness = panel(ui->map, 0, 0, FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT);
    lv_obj_set_style_radius(ui->darkness, 0, 0);
    lv_obj_set_style_bg_color(ui->darkness, lv_color_black(), 0);
    lv_obj_move_foreground(ui->lights);
    ui->rain = lv_image_create(ui->map);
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
    ui->sweep = panel(ui->map, 0, 0, FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT);
    lv_obj_set_style_bg_opa(ui->sweep, LV_OPA_TRANSP, 0);
    lv_obj_remove_flag(ui->sweep, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui->sweep, draw_sweep, LV_EVENT_DRAW_MAIN, ui);
    lv_obj_t *header = panel(ui->root, 0, 0, FLIGHT_UI_WIDTH, 46);
    ui->header = header;
    lv_obj_set_style_radius(header, 0, 0);
    lv_obj_set_style_bg_color(header, lv_color_hex(0x112934), 0);
    lv_obj_set_style_text_color(header, lv_color_white(), 0);
    label(header, 16, 16, 180, "AIRSPACE PERSONAL");
    ui->location = label(header, 215, 16, 400, "Home location required");
    ui->status = label(header, 648, 8, 360, "Starting");
    ui->map_status = label(ui->root, 16, 47, LV_SIZE_CONTENT, "Photo unavailable");
    lv_obj_set_style_pad_all(ui->map_status, 1, 0);
    lv_obj_set_style_radius(ui->map_status, 6, 0);
    lv_obj_set_style_bg_color(ui->map_status, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(ui->map_status, LV_OPA_80, 0);
    lv_obj_set_style_text_color(ui->map_status, lv_color_white(), 0);
    lv_obj_t *toolbar = panel(ui->root, 16, 548, 702, 44);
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
    lv_obj_set_style_bg_opa(sidebar, LV_OPA_80, 0);
    ui->traffic = label(sidebar, 12, 14, 260, "Traffic unavailable");
    label(sidebar, 12, 82, 220, "Airport weather");
    button(sidebar, 278, 15, 98, "Phone", phone_clicked, ui);
    button(sidebar, 248, 61, 128, "Saved airports", favorite_clicked, ui);
    ui->station = at(lv_textarea_create(sidebar), 12, 108, 218, 42);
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
    lv_obj_set_style_bg_color(card, lv_color_hex(0x112934), 0);
    lv_obj_set_style_text_color(card, lv_color_white(), 0);
    ui->detail_title = label(card, 18, 25, 250, "");
    lv_obj_set_style_text_letter_space(ui->detail_title, 2, 0);
    lv_obj_t *close = button(card, 278, 12, 96, "Close", close_detail, ui);
    ui->detail_close = close;
    lv_obj_set_style_bg_color(close, lv_color_hex(0x305366), 0);

    lv_obj_t *body = panel(card, 12, 68, 364, 242);
    lv_obj_set_style_bg_color(body, lv_color_hex(0x081b24), 0);
    lv_obj_add_flag(body, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(body, LV_OBJ_FLAG_SCROLL_MOMENTUM | LV_OBJ_FLAG_SCROLL_ELASTIC);
    ui->detail = label(body, 14, 12, 332, "");
    lv_obj_set_style_text_color(ui->detail, lv_color_white(), 0);
    lv_obj_set_style_text_line_space(ui->detail, 8, 0);
    ui->detail_source = label(card, 18, 324, 352, "");
    lv_obj_set_style_text_color(ui->detail_source, lv_color_hex(0xbcd4df), 0);

    ui->controls = button(ui->root, 892, 549, 116, "Controls", controls_clicked, ui);
    lv_obj_set_style_bg_color(ui->controls, lv_color_hex(0x305366), 0);
    lv_obj_set_style_bg_opa(ui->controls, LV_OPA_90, 0);
    ui->rain_button = button(ui->root, 732, 549, 146, "Weather radar\nOff", rain_clicked, ui);
    lv_obj_set_style_text_align(lv_obj_get_child(ui->rain_button, 0), LV_TEXT_ALIGN_CENTER, 0);
    ui->rain_status = label(ui->root, 16, 86, 570, "");
    lv_obj_set_style_bg_color(ui->rain_status, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(ui->rain_status, LV_OPA_90, 0);
    lv_obj_set_style_text_color(ui->rain_status, lv_color_white(), 0);
    lv_obj_set_style_pad_all(ui->rain_status, 3, 0);
    visible(ui->rain_status, false);
    ui->keyboard = at(lv_keyboard_create(ui->root), 408, 353, 600, 223);
    lv_keyboard_set_mode(ui->keyboard, LV_KEYBOARD_MODE_TEXT_UPPER);
    lv_keyboard_set_textarea(ui->keyboard, ui->station);
    lv_obj_add_event_cb(ui->keyboard, station_submit, LV_EVENT_READY, ui);
    lv_obj_add_event_cb(ui->keyboard, station_submit, LV_EVENT_CANCEL, ui);
    visible(ui->keyboard, false);

    ui->confirm = panel(ui->root, 272, 213, 480, 174);
    lv_obj_set_style_border_width(ui->confirm, 2, 0);
    label(ui->confirm, 24, 24, 432, "Open home location setup? Your current home stays active until you confirm new coordinates.");
    button(ui->confirm, 24, 108, 138, "Cancel", cancel_relocate, ui);
    button(ui->confirm, 290, 108, 166, "Continue", confirm_relocate, ui);
    visible(ui->confirm, false);
    ui->settings = panel(ui->root, 0, 0, FLIGHT_UI_WIDTH, FLIGHT_UI_HEIGHT);
    lv_obj_set_style_bg_opa(ui->settings, LV_OPA_TRANSP, 0);
    /* Presets and Close keep their original positions; the picker extends below. */
    lv_obj_t *settings_card = panel(ui->settings, 272, 216, 480, 364);
    lv_obj_set_style_border_width(settings_card, 2, 0);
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
                          const flight_ui_track *selected)
{
    if (selected) {
        bool changed = strcmp(ui->selected_id, selected->id) != 0;
        if (changed) {
            memcpy(ui->selected_id, selected->id, sizeof ui->selected_id);
            lv_label_set_text_fmt(ui->detail_title, "AIRCRAFT  /  %s", selected->id);
        }
        /* Either side clears the 94 px marker by at least 7 px within
         * +/-54 px of center. Keep Close still while a track jitters here. */
        bool left = selected->east > 0.18f ||
                    (!changed && ui->detail_left && selected->east >= -0.18f);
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
    visible(ui->detail_panel, controls && selected);
}

bool flight_ui_in_view(float east, float north, bool photo)
{
    return isfinite(east) && isfinite(north) &&
           fabsf(east) <= (float)FLIGHT_UI_WIDTH / FLIGHT_UI_HEIGHT && fabsf(north) <= 1.0f &&
           (photo || east * east + north * north <= 1.0f);
}

bool flight_ui_render(flight_ui *ui, const flight_ui_view *view)
{
    lv_label_set_text(ui->status, view->status ? view->status : "Offline");
    lv_label_set_text(ui->location, view->location ? view->location : "Home location required");
    lv_label_set_text(ui->traffic, view->traffic ? view->traffic : "Traffic unavailable");
    const char *report = view->weather ? view->weather : "Weather unavailable";
    if (strcmp(lv_label_get_text(ui->weather), report) != 0) {
        lv_label_set_text(ui->weather, report);
        lv_obj_update_layout(ui->weather);
        lv_obj_readjust_scroll(lv_obj_get_parent(ui->weather), LV_ANIM_OFF);
    }
    bool rain = ui->rain_level && view->rain && view->rain_status;
    if (rain && lv_image_get_src(ui->rain) != view->rain)
        lv_image_set_src(ui->rain, view->rain);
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
        if (!track || !track->id || strlen(track->id) != 6 ||
            !flight_ui_in_view(track->east, track->north, showing_photo)) {
            marker->pressed = false;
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
        if (marker->bearing != bearing || marker->span != span || !lv_color_eq(marker->color, color)) {
            marker->bearing = bearing;
            marker->span = span;
            marker->color = color;
            lv_obj_invalidate(marker->button);
        }
        bool selected_track = view->selected_id && view->detail && *view->detail &&
                              !strcmp(view->selected_id, track->id);
        if (selected_track) selected = track;
        if (selected_track != lv_obj_has_state(marker->button, LV_STATE_CHECKED)) {
            if (selected_track) lv_obj_add_state(marker->button, LV_STATE_CHECKED);
            else lv_obj_remove_state(marker->button, LV_STATE_CHECKED);
            lv_obj_invalidate(marker->button);
        }
        lv_obj_set_pos(marker->button, (FLIGHT_UI_WIDTH - MARKER_WIDTH) / 2 + (int)(track->east * FLIGHT_UI_HEIGHT / 2),
                       FLIGHT_UI_HEIGHT / 2 - MARKER_ANCHOR_Y - (int)(track->north * FLIGHT_UI_HEIGHT / 2));
        visible(marker->button, true);
    }
    render_detail(ui, view, selected);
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
