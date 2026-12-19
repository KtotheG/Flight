#include "flight_wxlayer.h"
#include "cJSON.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RAD 0.017453292519943295
#define WORLD_RADIUS 6378137.0
#define ASPECT ((double)FLIGHT_MAP_WIDTH / FLIGHT_MAP_HEIGHT)
/* One extra screen width/height of margin around the home viewport. */
#define MARGIN_E (3.0 * ASPECT)
#define MARGIN_N 3.0
#define MAX_BODY (256U * 1024U)

static bool map_ok(const flight_map *map)
{
    return map && isfinite(map->center_x) && isfinite(map->center_y) &&
           isfinite(map->half_height) && map->half_height > 0;
}

bool flight_map_unproject(const flight_map *map, double east, double north, double *lat, double *lon)
{
    if (!map_ok(map) || !lat || !lon || !isfinite(east) || !isfinite(north)) return false;
    double la = atan(sinh((map->center_y + north * map->half_height) / WORLD_RADIUS)) / RAD;
    double lo = map->longitude_e6 / 1e6 + east * map->half_height / (WORLD_RADIUS * RAD);
    lo = remainder(lo, 360.0);
    if (!isfinite(la) || !isfinite(lo) || fabs(la) > 85.051128) return false;
    *lat = la;
    *lon = lo;
    return true;
}

/* Like flight_map_unproject, but a margin beyond the Mercator latitude limit is
 * clipped to that limit instead of rejecting the whole request. */
static bool unproject_clipped(const flight_map *map, double east, double north, double *lat, double *lon)
{
    if (flight_map_unproject(map, east, north, lat, lon)) return true;
    if (!map_ok(map) || !isfinite(east) || !isfinite(north)) return false;
    double la = atan(sinh((map->center_y + north * map->half_height) / WORLD_RADIUS)) / RAD;
    double lo = remainder(map->longitude_e6 / 1e6 + east * map->half_height / (WORLD_RADIUS * RAD), 360.0);
    if (!isfinite(la) || !isfinite(lo)) return false;
    *lat = fmax(-85.051128, fmin(85.051128, la));
    *lon = lo;
    return true;
}

bool flight_wx_grid_points(const flight_map *map, double *lat, double *lon, size_t capacity,
                           size_t *count)
{
    if (!map_ok(map) || !lat || !lon || !count || capacity < FLIGHT_WX_GRID_POINTS) return false;
    size_t n = 0;
    for (int row = 0; row < FLIGHT_WX_GRID_ROWS; ++row) {
        /* North to south. */
        double north = MARGIN_N - 2.0 * MARGIN_N * row / (FLIGHT_WX_GRID_ROWS - 1);
        for (int col = 0; col < FLIGHT_WX_GRID_COLS; ++col) {
            double east = -MARGIN_E + 2.0 * MARGIN_E * col / (FLIGHT_WX_GRID_COLS - 1);
            if (!unproject_clipped(map, east, north, &lat[n], &lon[n])) return false;
            ++n;
        }
    }
    *count = n;
    return true;
}

bool flight_wx_grid_url(const flight_map *map, char *out, size_t size)
{
    double lat[FLIGHT_WX_GRID_POINTS], lon[FLIGHT_WX_GRID_POINTS];
    size_t count = 0;
    if (!out || !size || !flight_wx_grid_points(map, lat, lon, FLIGHT_WX_GRID_POINTS, &count))
        return false;
    size_t used = (size_t)snprintf(out, size, "https://api.open-meteo.com/v1/forecast?latitude=");
    if (used >= size) return false;
    for (size_t i = 0; i < count; ++i) {
        int n = snprintf(out + used, size - used, "%s%.4f", i ? "," : "", lat[i]);
        if (n < 0 || (size_t)n >= size - used) return false;
        used += (size_t)n;
    }
    int n = snprintf(out + used, size - used, "&longitude=");
    if (n < 0 || (size_t)n >= size - used) return false;
    used += (size_t)n;
    for (size_t i = 0; i < count; ++i) {
        n = snprintf(out + used, size - used, "%s%.4f", i ? "," : "", lon[i]);
        if (n < 0 || (size_t)n >= size - used) return false;
        used += (size_t)n;
    }
    n = snprintf(out + used, size - used,
                 "&current=temperature_2m,wind_speed_10m,wind_direction_10m,cloud_cover,precipitation"
                 "&temperature_unit=fahrenheit&wind_speed_unit=kn");
    return n > 0 && (size_t)n < size - used;
}

static const cJSON *field(const cJSON *object, const char *name)
{
    return cJSON_IsObject(object) ? cJSON_GetObjectItemCaseSensitive(object, name) : NULL;
}

static bool number(const cJSON *object, const char *name, double lo, double hi, float *out)
{
    const cJSON *v = field(object, name);
    if (!cJSON_IsNumber(v) || !isfinite(v->valuedouble) || v->valuedouble < lo || v->valuedouble > hi)
        return false;
    *out = (float)v->valuedouble;
    return true;
}

static cJSON *parse(const char *body, size_t length)
{
    if (!body || !length || length > MAX_BODY || memchr(body, '\0', length)) return NULL;
    const char *end = NULL;
    cJSON *root = cJSON_ParseWithLengthOpts(body, length, &end, false);
    if (!root) return NULL;
    while (end < body + length && strchr(" \t\r\n", *end)) ++end;
    if (end != body + length) {
        cJSON_Delete(root);
        return NULL;
    }
    return root;
}

bool flight_wx_parse_grid(const flight_map *map, const char *body, size_t length, int64_t now,
                          flight_wx_grid *out)
{
    double lat[FLIGHT_WX_GRID_POINTS], lon[FLIGHT_WX_GRID_POINTS];
    size_t count = 0;
    if (!out) return false;
    if (!flight_wx_grid_points(map, lat, lon, FLIGHT_WX_GRID_POINTS, &count)) return false;
    cJSON *root = parse(body, length);
    if (!root) return false;
    bool ok = false;
    flight_wx_grid tmp = {0};
    /* A single requested point returns an object; we always request 25. */
    if (!cJSON_IsArray(root) || (size_t)cJSON_GetArraySize(root) != count) goto done;
    for (size_t i = 0; i < count; ++i) {
        const cJSON *item = cJSON_GetArrayItem(root, (int)i);
        const cJSON *current = field(item, "current");
        flight_wx_cell *cell = &tmp.cells[i];
        if (!cJSON_IsObject(item) || !cJSON_IsObject(current)) goto done;
        if (!flight_map_project(map, lat[i], lon[i], &cell->east, &cell->north)) goto done;
        cell->temp_valid = number(current, "temperature_2m", -150, 160, &cell->temp_f);
        float dir = 0;
        cell->wind_valid = number(current, "wind_speed_10m", 0, 400, &cell->wind_kt) &&
                           number(current, "wind_direction_10m", 0, 360, &dir);
        cell->wind_from_deg = dir >= 360 ? 0 : dir;
        cell->cloud_valid = number(current, "cloud_cover", 0, 100, &cell->cloud_pct);
        cell->precip_valid = number(current, "precipitation", 0, 500, &cell->precip_mm);
    }
    tmp.cell_count = count;
    tmp.fetched = now;
    *out = tmp;
    ok = true;
done:
    cJSON_Delete(root);
    return ok;
}

/* Viewport plus margin, as a lat/lon box. */
static bool coverage_box(const flight_map *map, double *south, double *west, double *north,
                         double *east)
{
    double la, lo;
    if (!unproject_clipped(map, -MARGIN_E, -MARGIN_N, &la, &lo)) return false;
    *south = la;
    if (!unproject_clipped(map, -MARGIN_E, MARGIN_N, &la, &lo)) return false;
    *north = la;
    *west = lo;
    if (!flight_map_unproject(map, MARGIN_E, 0, &la, &lo)) return false;
    *east = lo;
    return *north > *south;
}

bool flight_wx_metar_url(const flight_map *map, char *out, size_t size)
{
    double south, west, north, east;
    if (!out || !size || !coverage_box(map, &south, &west, &north, &east)) return false;
    /* Clamp to valid ranges; a box crossing the antimeridian widens to the whole span. */
    if (south < -85) south = -85;
    if (north > 85) north = 85;
    if (east < west) { west = -180; east = 180; }
    if (west < -180) west = -180;
    if (east > 180) east = 180;
    int n = snprintf(out, size,
                     "https://aviationweather.gov/api/data/metar?bbox=%.3f,%.3f,%.3f,%.3f&format=json",
                     south, west, north, east);
    return n > 0 && (size_t)n < size;
}

static flight_wx_category category(const cJSON *item)
{
    const cJSON *v = field(item, "fltCat");
    if (!cJSON_IsString(v)) return FLIGHT_WX_CAT_UNKNOWN;
    if (!strcmp(v->valuestring, "VFR")) return FLIGHT_WX_CAT_VFR;
    if (!strcmp(v->valuestring, "MVFR")) return FLIGHT_WX_CAT_MVFR;
    if (!strcmp(v->valuestring, "IFR")) return FLIGHT_WX_CAT_IFR;
    if (!strcmp(v->valuestring, "LIFR")) return FLIGHT_WX_CAT_LIFR;
    return FLIGHT_WX_CAT_UNKNOWN;
}

bool flight_wx_parse_metar(const flight_map *map, const char *body, size_t length, int64_t now,
                           flight_wx_stations *out)
{
    if (!out || !map_ok(map)) return false;
    /* aviationweather returns 204 with an empty body when nothing matches. */
    if (!length) {
        *out = (flight_wx_stations){.fetched = now};
        return true;
    }
    cJSON *root = parse(body, length);
    if (!root) return false;
    bool ok = false;
    flight_wx_stations tmp = {0};
    if (!cJSON_IsArray(root)) goto done;
    const cJSON *item;
    cJSON_ArrayForEach(item, root) {
        if (!cJSON_IsObject(item)) goto done;
        const cJSON *id = field(item, "icaoId");
        const cJSON *lat = field(item, "lat");
        const cJSON *lon = field(item, "lon");
        if (!cJSON_IsNumber(lat) || !cJSON_IsNumber(lon)) continue;
        if (!cJSON_IsString(id) || strlen(id->valuestring) < 3 || strlen(id->valuestring) > 4) continue;
        flight_wx_airport a = {0};
        if (!flight_map_project(map, lat->valuedouble, lon->valuedouble, &a.east, &a.north)) continue;
        /* Drop stations outside the coverage box (plus a little slack). */
        if (fabsf(a.east) > MARGIN_E + 0.5 || fabsf(a.north) > MARGIN_N + 0.5) continue;
        strcpy(a.id, id->valuestring);
        a.category = category(item);
        const cJSON *obs = field(item, "obsTime");
        if (cJSON_IsNumber(obs) && obs->valuedouble > 0 && obs->valuedouble < 1e11)
            a.observed = (int64_t)obs->valuedouble;
        /* Drop reports older than 90 minutes: an old observation is not current weather. */
        if (a.observed > 0 && now > a.observed && now - a.observed > 5400) continue;
        /* Keep the newest report per station; replace an older duplicate. */
        size_t slot = tmp.count;
        for (size_t i = 0; i < tmp.count; ++i)
            if (!strcmp(tmp.airports[i].id, a.id)) { slot = i; break; }
        if (slot < tmp.count) {
            if (tmp.airports[slot].observed >= a.observed) continue;
            tmp.airports[slot] = a;
            continue;
        }
        if (tmp.count == FLIGHT_WX_AIRPORTS) {
            /* Full: keep the stations nearest home. */
            size_t far = 0;
            float far_d = -1;
            for (size_t i = 0; i < tmp.count; ++i) {
                float d = tmp.airports[i].east * tmp.airports[i].east +
                          tmp.airports[i].north * tmp.airports[i].north;
                if (d > far_d) { far_d = d; far = i; }
            }
            float d = a.east * a.east + a.north * a.north;
            if (d < far_d) tmp.airports[far] = a;
            continue;
        }
        tmp.airports[tmp.count++] = a;
    }
    tmp.fetched = now;
    *out = tmp;
    ok = true;
done:
    cJSON_Delete(root);
    return ok;
}
