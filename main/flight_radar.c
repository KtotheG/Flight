#include "flight_radar.h"
#include "network.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "src/libs/lodepng/lodepng.h"
#include "cJSON.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FLIGHT_RAIN_PATH 75
#define FLIGHT_RADAR_CANVAS_BYTES (4U * FLIGHT_MAP_WIDTH * FLIGHT_MAP_HEIGHT)
#define FLIGHT_RADAR_RGBA_BYTES (4U * 256U * 256U)
#define FLIGHT_RADAR_TILE_CAP 12
#define MANIFEST "https://api.rainviewer.com/public/weather-maps.json"

#define RAIN_HOST "https://tilecache.rainviewer.com"
#define RAIN_PATH "/v2/radar/%" PRId64

/* cJSON accepts control bytes as whitespace, embedded NUL escapes in strings
 * and some non-JSON decimal formats. Bound recursion before allocating a tree. */
static bool sane_json(const char *s, size_t n)
{
    unsigned depth = 0, separators = 0;
    bool quoted = false;
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c < 32 && (quoted || (c != '\t' && c != '\r' && c != '\n'))) return false;
        if (c == '"') quoted = !quoted;
        else if (quoted) {
            if (c != '\\') continue;
            if (++i >= n || (unsigned char)s[i] < 32) return false;
            if (n - i >= 5 && memcmp(s + i, "u0000", 5) == 0) return false;
        } else if (c == '[' || c == '{') {
            if (++depth > 8) return false;
        } else if (c == ']' || c == '}') {
            if (!depth) return false;
            --depth;
        } else if (c == ',') {
            if (++separators > 256) return false;
        } else if (c == '-' || (c >= '0' && c <= '9')) {
            /* Metadata numbers are non-negative integers (Unix seconds). */
            if (c == '-') return false;
            size_t start = i;
            while (i + 1 < n && s[i + 1] >= '0' && s[i + 1] <= '9') ++i;
            if (i != start && c == '0') return false;
            if (i + 1 < n && strchr(".eE", s[i + 1])) return false;
        }
    }
    return !quoted && depth == 0;
}

/* Reject ambiguous duplicate keys instead of taking the first value. */
static const cJSON *unique(const cJSON *object, const char *name)
{
    if (!cJSON_IsObject(object)) return NULL;
    const cJSON *found = NULL;
    const cJSON *field;
    cJSON_ArrayForEach(field, object) {
        if (strcmp(field->string, name)) continue;
        if (found) return NULL;
        found = field;
    }
    return found;
}

#define PREFIX "/v2/radar/"

/* Preserve the strict timestamp check for numeric names. The provider
 * path also accepts only a single URL-safe opaque identifier. */
static bool allowed(const char *path, int64_t stamp)
{
    char expected[32];
    snprintf(expected, sizeof expected, RAIN_PATH, stamp);
    if (!strcmp(path, expected)) return true;
    if (strncmp(path, PREFIX, sizeof PREFIX - 1)) return false;
    const char *id = path + sizeof PREFIX - 1;
    size_t n = strlen(id);
    if (n < 12 || n > 64 || strspn(id, "0123456789") == n) return false;
    if (strspn(id, "0123456789") == 10 && strncmp(path, expected, strlen(expected))) return false;
    return strspn(id, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == n;
}

static int64_t latest(const char *body, size_t len, int64_t now, char selected[FLIGHT_RAIN_PATH])
{
    if (!body || !len || len > 8192 || now <= 0 || !sane_json(body, len)) return 0;
    const char *end = NULL;
    cJSON *root = cJSON_ParseWithLengthOpts(body, len, &end, false);
    if (!root) return 0;
    int64_t best = 0;
    while (end < body + len && strchr(" \t\r\n", *end)) ++end;
    const cJSON *host = unique(root, "host");
    const cJSON *past = unique(unique(root, "radar"), "past");
    if (end != body + len || !cJSON_IsString(host) ||
        strcmp(host->valuestring, RAIN_HOST) || !cJSON_IsArray(past)) goto done;

    const cJSON *item;
    cJSON_ArrayForEach(item, past) {
        const cJSON *stamp = unique(item, "time");
        const cJSON *path = unique(item, "path");
        if (!cJSON_IsNumber(stamp) || !cJSON_IsString(path) ||
            !(stamp->valuedouble >= 1 && stamp->valuedouble <= 9999999999.0)) goto done;
        int64_t t = (int64_t)stamp->valuedouble;
        if (!allowed(path->valuestring, t)) goto done;
        if (t > now || now - t >= 1800) continue;
        /* Earlier entries have already passed validation. Check every
         * eligible timestamp even when a newer frame appeared first.
         * The manifest size and separator limits bound this scan. */
        for (const cJSON *prior = past->child; prior != item; prior = prior->next) {
            if (unique(prior, "time")->valuedouble == stamp->valuedouble &&
                strcmp(unique(prior, "path")->valuestring, path->valuestring))
                goto done;
        }
        if (t > best) {
            best = t;
            strcpy(selected, path->valuestring);
        }
    }
    cJSON_Delete(root);
    return best;
done:
    cJSON_Delete(root);
    return 0;
}

typedef struct {
    unsigned x, y;          /* XYZ address, north-origin, 256 px EPSG:3857 */
    double left, top;       /* Unclipped tile origin in display pixels */
} flight_radar_tile;

typedef struct {
    unsigned zoom, count;
    double side;            /* Tile side in display pixels */
    flight_radar_tile tiles[FLIGHT_RADAR_TILE_CAP];
} flight_radar_plan;

#define WORLD 40075016.685578488

static bool flight_radar_plan_tiles(const flight_map *map, unsigned min_zoom,
                                    unsigned max_zoom, unsigned budget, flight_radar_plan *out)
{
    if (!out) return false;
    *out = (flight_radar_plan){0};
    if (!map || !budget || budget > FLIGHT_RADAR_TILE_CAP ||
        min_zoom > max_zoom || max_zoom > 20 ||
        !isfinite(map->center_x) || fabs(map->center_x) > WORLD / 2 ||
        !isfinite(map->center_y) || !isfinite(map->half_height) ||
        map->half_height < 1 || fabs(map->center_y) + map->half_height > WORLD / 2)
        return false;

    double meters = 2 * map->half_height / FLIGHT_MAP_HEIGHT;
    double west = WORLD / 2 + map->center_x - meters * FLIGHT_MAP_WIDTH / 2;
    double north = WORLD / 2 - map->center_y - map->half_height;
    for (int z = (int)max_zoom; z >= (int)min_zoom; --z) {
        int n = 1 << z;
        double span = WORLD / n;
        double side = span / meters;
        if (side < 256) continue;
        /* Half-open viewport. Retain unwrapped columns for placement,
         * wrapping only the provider address at the antimeridian. */
        int x0 = (int)floor(west / span);
        int x1 = (int)ceil((west + meters * FLIGHT_MAP_WIDTH) / span);
        int y0 = (int)floor(north / span);
        int y1 = (int)ceil((north + meters * FLIGHT_MAP_HEIGHT) / span);
        if (x1 - x0 > n || y0 < 0 || y1 > n || x1 <= x0 || y1 <= y0 ||
            (unsigned)((x1 - x0) * (y1 - y0)) > budget) continue;
        out->zoom = (unsigned)z;
        out->side = side;
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                out->tiles[out->count++] = (flight_radar_tile){
                    .x = (unsigned)((x % n + n) % n), .y = (unsigned)y,
                    .left = (x * span - west) / meters,
                    .top = (y * span - north) / meters
                };
            }
        }
        return true;
    }
    return false;
}

/* The tile owns pixel centers in [start,end). Clip before converting to
 * integers, including for low zoom tiles far larger than the display. */
static int clipped_edge(double edge, int limit)
{
    if (edge <= 0.5) return 0;
    if (edge >= limit + 0.5) return limit;
    return (int)ceil(edge - 0.5);
}

static unsigned nearest(int pixel, double origin, double scale)
{
    double coordinate = (pixel + 0.5 - origin) * scale;
    if (coordinate <= 0) return 0;
    if (coordinate >= 256) return 255;
    return (unsigned)coordinate;
}

static bool flight_radar_paint(uint8_t *canvas, const flight_radar_plan *plan,
                        unsigned i, const uint8_t *rgba)
{
    if (!canvas || !plan || !rgba || plan->count > FLIGHT_RADAR_TILE_CAP ||
        i >= plan->count || !isfinite(plan->side) || plan->side < 256)
        return false;
    const flight_radar_tile *tile = &plan->tiles[i];
    double left = tile->left, top = tile->top;
    double right = left + plan->side, bottom = top + plan->side;
    if (!isfinite(left) || !isfinite(top) || !isfinite(right) || !isfinite(bottom) ||
        right <= 0 || bottom <= 0 || left >= FLIGHT_MAP_WIDTH || top >= FLIGHT_MAP_HEIGHT)
        return false;

    /* Use the same floating-point edge on both sides of a shared seam.
     * Independent sums can straddle a pixel center by a single ULP. */
    for (unsigned j = 0; j < plan->count; ++j) {
        const flight_radar_tile *other = &plan->tiles[j];
        if (other->top == top && fabs(other->left - right) < 0.0001) right = other->left;
        if (other->left == left && fabs(other->top - bottom) < 0.0001) bottom = other->top;
    }
    int x0 = clipped_edge(left, FLIGHT_MAP_WIDTH);
    int x1 = clipped_edge(right, FLIGHT_MAP_WIDTH);
    int y0 = clipped_edge(top, FLIGHT_MAP_HEIGHT);
    int y1 = clipped_edge(bottom, FLIGHT_MAP_HEIGHT);
    /* A visible geometric sliver may contain no destination pixel centers. */
    if (x0 >= x1 || y0 >= y1) return true;

    double scale = 256.0 / plan->side;
    uint8_t columns[FLIGHT_MAP_WIDTH];
    for (int x = x0; x < x1; ++x)
        columns[x] = (uint8_t)nearest(x, left, scale);

    for (int y = y0; y < y1; ++y) {
        const uint8_t *row = rgba + 1024U * nearest(y, top, scale);
        uint8_t *dest = canvas + 4 * (y * FLIGHT_MAP_WIDTH + x0);
        for (int x = x0; x < x1; ++x, dest += 4) {
            const uint8_t *source = row + 4 * columns[x];
            dest[0] = source[2];
            dest[1] = source[1];
            dest[2] = source[0];
            dest[3] = source[3];
        }
    }
    return true;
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

/* All state belongs to the polling task. Only publish exchanges ownership
 * of the front and back canvases. A failed attempt never touches the front. */
typedef struct {
    flight_map map;
    int64_t stamp;
    char path[FLIGHT_RAIN_PATH];
    uint8_t *pixels;
} image;

static image front, back;
static flight_radar_plan plan;
static unsigned tile;
static int64_t next_us, refresh_us;
static bool failed, ready, reuse;
static flight_map failed_map, requested_map;

static bool same_map(const flight_map *a, const flight_map *b)
{
    return a && b && a->latitude_e6 == b->latitude_e6 &&
           a->longitude_e6 == b->longitude_e6 && a->radius_tenths_nm == b->radius_tenths_nm &&
           a->center_x == b->center_x && a->center_y == b->center_y &&
           a->half_height == b->half_height;
}

static bool fresh(int64_t stamp, int64_t now)
{
    return stamp > 0 && now >= stamp && now - stamp < 1800;
}

static bool decode_tile(const unsigned char *data, size_t size)
{
    if (!rain_tile_header(data, size) || !bsp_display_lock(100)) return false;
    LodePNGState decoder;
    lodepng_state_init(&decoder);
    decoder.decoder.zlibsettings.max_output_size = FLIGHT_RADAR_RGBA_BYTES + 512;
#ifdef LODEPNG_COMPILE_ANCILLARY_CHUNKS
    decoder.decoder.read_text_chunks = 0;
    decoder.decoder.max_icc_size = 32768;
#endif
    unsigned char *raw = NULL;
    unsigned w = 0, h = 0;
    unsigned error = lodepng_decode(&raw, &w, &h, &decoder, data, size);
    lodepng_state_cleanup(&decoder);
    bsp_display_unlock();

    /* LVGL 9.3's bundled decoder returns a private draw buffer, not bytes.
     * Paint without the UI lock. Reacquire it only for LVGL destruction. */
    lv_draw_buf_t *buf = (lv_draw_buf_t *)raw;
    if (!buf) return false;
    bool ok = !error && w == 256 && h == 256 && buf->data &&
              buf->header.stride == 1024 && buf->data_size >= FLIGHT_RADAR_RGBA_BYTES &&
              flight_radar_paint(back.pixels, &plan, tile, buf->data);
    while (!bsp_display_lock(100)) { /* Wait for UI. */ }
    lv_draw_buf_destroy(buf);
    bsp_display_unlock();
    return ok;
}

bool flight_radar_release_idle(void)
{
    /* Cancel even an unpublished complete frame. Keep the last published
     * image through its normal refresh window so quick toggles don't
     * trigger new downloads. Never shorten provider cooldowns. */
    free(back.pixels);
    back = (image){0};
    ready = reuse = false;
    if (front.pixels && esp_timer_get_time() < refresh_us) return false;
    free(front.pixels);
    front = (image){0};
    return true;
}

static bool reject(int64_t seconds)
{
    failed_map = requested_map;
    failed = true;
    back.stamp = 0;
    ready = false;
    next_us = esp_timer_get_time() + seconds * INT64_C(1000000);
    return false;
}

bool flight_radar_refresh(const flight_map *map, int64_t now)
{
    if (!map || now <= 0) return false;
    requested_map = *map;
    if (back.stamp && (!same_map(map, &back.map) || !fresh(back.stamp, now))) {
        back.stamp = 0;
        ready = false;
    }
    if (ready) return true;
    if (!back.stamp && same_map(map, &front.map) && fresh(front.stamp, now) &&
        esp_timer_get_time() < refresh_us) return false;
    if (esp_timer_get_time() < next_us || !flight_wifi_online()) return false;

    char url[160];
    const char *request = MANIFEST;
    if (!back.stamp) {
        if (!flight_radar_plan_tiles(map, 0, 7, 8, &plan))
            return reject(60);
        back.map = *map;
        tile = 0;
    } else {
        int n = snprintf(url, sizeof url, RAIN_HOST "%s/256/%u/%u/%u/2/1_1.png",
                         back.path, plan.zoom, plan.tiles[tile].x, plan.tiles[tile].y);
        if (n <= 0 || (size_t)n >= sizeof url) return reject(300);
        request = url;
    }

    char *data = NULL;
    size_t size = 0;
    flight_http_result info = {.retry_after_s = -1};
    int status = flight_https_exchange(request, NULL, 7000, &data, &size, &info);
    if (status != 200) {
        free(data);
        int cooldown = status == 429 || status == 403 ? 3600 : 300;
        return reject(info.retry_after_s > cooldown ? info.retry_after_s : cooldown);
    }
    if (!back.stamp) {
        back.stamp = latest(data, size, now, back.path);
        free(data);
        if (!back.stamp || (fresh(front.stamp, now) && back.stamp < front.stamp))
            return reject(300);
        reuse = same_map(map, &front.map) && front.stamp == back.stamp &&
                !strcmp(front.path, back.path);
        if (!reuse) {
            if (!back.pixels)
                back.pixels = heap_caps_malloc(FLIGHT_RADAR_CANVAS_BYTES,
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!back.pixels) return reject(300);
        }
        ready = reuse;
    } else {
        bool ok = decode_tile((const unsigned char *)data, size);
        free(data);
        if (!ok) return reject(300);
        /* Half-open tiles cover every destination pixel exactly once. */
        ready = ++tile == plan.count;
    }
    /* One second between requests even across location/range changes.
     * Apply the ordinary five-minute delay only to this viewport. */
    next_us = esp_timer_get_time() + INT64_C(1000000);
    return ready;
}

bool flight_radar_building(flight_map *map)
{
    const bool building = back.stamp && !ready;
    if (building && map) *map = back.map;
    return building;
}

bool flight_radar_failed(void)
{
    return failed && !ready && same_map(&failed_map, &requested_map);
}

const uint8_t *flight_radar_publish(const flight_map *map, int64_t *observed)
{
    if (!ready || !observed || !same_map(map, &back.map)) return NULL;
    if (!reuse) {
        image old = front;
        front = back;
        back = old;
    }
    ready = failed = false;
    refresh_us = esp_timer_get_time() + INT64_C(300000000);
    back.stamp = 0;
    *observed = front.stamp;
    return front.pixels;
}
