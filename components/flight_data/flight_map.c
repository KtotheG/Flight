#include "flight_map.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define RAD 0.017453292519943295
#define WORLD_RADIUS 6378137.0
#define MERCATOR_LIMIT 20037508.342789244
#define ASPECT ((double)FLIGHT_MAP_WIDTH / FLIGHT_MAP_HEIGHT)

static double mercator_y(double latitude)
{
    return WORLD_RADIUS * asinh(tan(latitude * RAD));
}

bool flight_map_init(flight_map *map, int32_t latitude_e6, int32_t longitude_e6,
                     unsigned radius_tenths_nm)
{
    if (!map || latitude_e6 < -85051128 || latitude_e6 > 85051128 ||
        longitude_e6 < -180000000 || longitude_e6 > 180000000 ||
        radius_tenths_nm < 10 || radius_tenths_nm > 1000) return false;
    double lat = latitude_e6 / 1e6;
    *map = (flight_map){
        .latitude_e6 = latitude_e6, .longitude_e6 = longitude_e6,
        .radius_tenths_nm = radius_tenths_nm,
        .center_x = WORLD_RADIUS * RAD * (longitude_e6 / 1e6), .center_y = mercator_y(lat),
        .half_height = (radius_tenths_nm / 10.0) * 1852.0 / cos(lat * RAD)
    };
    return true;
}

bool flight_map_project(const flight_map *map, double lat, double lon,
                        float *east, float *north)
{
    if (!map || !east || !north || !isfinite(lat) || !isfinite(lon) ||
        fabs(lat) > 85.051128 || fabs(lon) > 180 || map->half_height <= 0)
        return false;
    double delta = remainder(lon - map->longitude_e6 / 1e6, 360);
    *east = (float)(WORLD_RADIUS * RAD * delta / map->half_height);
    *north = (float)((mercator_y(lat) - map->center_y) / map->half_height);
    return true;
}

unsigned flight_map_traffic_radius_nm(const flight_map *map)
{
    if (!map || !isfinite(map->center_y) || !isfinite(map->half_height) ||
        map->half_height <= 0) return 0;
    double latitude = map->latitude_e6 * RAD / 1e6;
    double south = atan(sinh((map->center_y - map->half_height) / WORLD_RADIUS));
    double north = atan(sinh((map->center_y + map->half_height) / WORLD_RADIUS));
    double half_longitude = ASPECT * map->half_height / WORLD_RADIUS;
    double half_latitude = fmax(latitude - south, north - latitude) / 2;
    double nearest_equator = fmax(south, fmin(0.0, north));

    /* Bound each haversine term over the viewport independently. */
    double sin_latitude = sin(half_latitude);
    double sin_longitude = sin(half_longitude / 2);
    double haversine = sin_latitude * sin_latitude +
                       cos(latitude) * cos(nearest_equator) * sin_longitude * sin_longitude;
    return (unsigned)ceil(2 * WORLD_RADIUS * asin(sqrt(fmin(1.0, haversine))) / 1852.0);
}

bool flight_map_url(const flight_map *map, flight_map_layer layer, char *out, size_t size)
{
    if (!map || !out || !size || map->half_height <= 0) return false;
    double west = map->center_x - ASPECT * map->half_height;
    double east = map->center_x + ASPECT * map->half_height;
    double south = map->center_y - map->half_height;
    double north = map->center_y + map->half_height;
    /* Neither service request can represent a wrapped rectangle. */
    if (west < -MERCATOR_LIMIT || east > MERCATOR_LIMIT ||
        south < -MERCATOR_LIMIT || north > MERCATOR_LIMIT) return false;
    int n;
    if (layer == FLIGHT_AERIAL) {
        n = snprintf(out, size,
            "https://tiles.maps.eox.at/wms?SERVICE=WMS&VERSION=1.1.1&REQUEST=GetMap"
            "&LAYERS=s2cloudless-2024_3857&STYLES=&SRS=EPSG:3857"
            "&WIDTH=%d&HEIGHT=%d&FORMAT=image/jpeg&BBOX=%.3f,%.3f,%.3f,%.3f",
            FLIGHT_MAP_WIDTH, FLIGHT_MAP_HEIGHT, west, south, east, north);
    } else if (layer == FLIGHT_NIGHT_LIGHTS) {
        /* Sample the coarse lights nearer their native resolution at close ranges. */
        unsigned divisor = map->radius_tenths_nm <= 100 ? 8 :
                           map->radius_tenths_nm <= 250 ? 4 :
                           map->radius_tenths_nm <= 500 ? 2 : 1;
        n = snprintf(out, size,
            "https://gibs.earthdata.nasa.gov/wms/epsg3857/best/wms.cgi?"
            "SERVICE=WMS&VERSION=1.1.1&REQUEST=GetMap&LAYERS=VIIRS_CityLights_2012"
            "&STYLES=&SRS=EPSG:3857&BBOX=%.3f,%.3f,%.3f,%.3f"
            "&WIDTH=%u&HEIGHT=%u&FORMAT=image/png",
            west, south, east, north, FLIGHT_MAP_WIDTH / divisor, FLIGHT_MAP_HEIGHT / divisor);
    } else return false;
    return n >= 0 && (size_t)n < size;
}

bool flight_map_key(const flight_map *map, flight_map_layer layer, char *out, size_t size)
{
    if (!map || !out || !size || (layer != FLIGHT_AERIAL && layer != FLIGHT_NIGHT_LIGHTS))
        return false;
    int n = snprintf(out, size, "v4_%ld_%ld_%u.%s", (long)map->latitude_e6,
                     (long)map->longitude_e6, map->radius_tenths_nm,
                     layer == FLIGHT_AERIAL ? "jpg" : "png");
    return n >= 0 && (size_t)n < size;
}

/* ---- Follow view ---------------------------------------------------------- */

#define VIEW_HALF_PX (FLIGHT_MAP_HEIGHT / 2.0f)

void flight_view_project(float east, float north, float view_east, float view_north,
                         float *x, float *y)
{
    if (x) *x = FLIGHT_MAP_WIDTH / 2.0f + (east - view_east) * VIEW_HALF_PX;
    if (y) *y = FLIGHT_MAP_HEIGHT / 2.0f - (north - view_north) * VIEW_HALF_PX;
}

void flight_view_unproject(float x, float y, float view_east, float view_north,
                           float *east, float *north)
{
    if (east) *east = view_east + (x - FLIGHT_MAP_WIDTH / 2.0f) / VIEW_HALF_PX;
    if (north) *north = view_north - (y - FLIGHT_MAP_HEIGHT / 2.0f) / VIEW_HALF_PX;
}

void flight_view_layer_shift(float view_east, float view_north, int *dx, int *dy)
{
    if (!isfinite(view_east)) view_east = 0;
    if (!isfinite(view_north)) view_north = 0;
    if (dx) *dx = (int)lroundf(-view_east * VIEW_HALF_PX);
    if (dy) *dy = (int)lroundf(view_north * VIEW_HALF_PX);
}

void flight_view_clamp(float *east, float *north, float limit_radii,
                       unsigned radius_tenths_nm, unsigned fetch_nm)
{
    if (!east || !north) return;
    if (!isfinite(*east) || !isfinite(*north)) { *east = *north = 0; return; }
    float limit = isfinite(limit_radii) && limit_radii > 0 ? limit_radii : 0;
    if (radius_tenths_nm) {
        /* Keep home inside the fetched traffic disc: centre distance + screen corner <= fetch. */
        float radius_nm = radius_tenths_nm / 10.0f;
        float aspect = (float)FLIGHT_MAP_WIDTH / FLIGHT_MAP_HEIGHT;
        float corner = sqrtf(aspect * aspect + 1.0f);
        float by_fetch = fetch_nm > 0 ? (float)fetch_nm / radius_nm - corner : 0;
        if (by_fetch < limit) limit = by_fetch;
    }
    if (limit < 0) limit = 0;
    float d = sqrtf(*east * *east + *north * *north);
    if (d > limit) {
        *east *= limit / d;
        *north *= limit / d;
    }
}

bool flight_map_anchor_of(const flight_map *home, const flight_map *layer,
                          float *anchor_east, float *anchor_north)
{
    if (!home || !layer || !anchor_east || !anchor_north || !(home->half_height > 0) ||
        !isfinite(home->center_y) || !isfinite(layer->center_y) ||
        layer->radius_tenths_nm != home->radius_tenths_nm ||
        fabs(layer->half_height - home->half_height) > 1e-6 * home->half_height)
        return false;
    double delta = remainder((layer->longitude_e6 - home->longitude_e6) / 1e6, 360);
    double east = WORLD_RADIUS * RAD * delta / home->half_height;
    double north = (layer->center_y - home->center_y) / home->half_height;
    if (!isfinite(east) || !isfinite(north)) return false;
    *anchor_east = (float)east;
    *anchor_north = (float)north;
    return true;
}

bool flight_map_offset(const flight_map *home, float east, float north, flight_map *out,
                       float *anchor_east, float *anchor_north)
{
    if (!home || !out || !anchor_east || !anchor_north || !(home->half_height > 0) ||
        !isfinite(home->center_y) || !isfinite(east) || !isfinite(north) ||
        fabsf(east) > 16 || fabsf(north) > 16)
        return false;
    if (east == 0 && north == 0) {
        *out = *home;
        *anchor_east = *anchor_north = 0;
        return true;
    }
    double center_y = home->center_y + north * home->half_height;
    if (fabs(center_y) + home->half_height > MERCATOR_LIMIT) return false;
    double latitude = atan(sinh(center_y / WORLD_RADIUS)) / RAD;
    double longitude = remainder(home->longitude_e6 / 1e6 +
                                 east * home->half_height / (WORLD_RADIUS * RAD), 360);
    long lat_e6 = lround(latitude * 1e6), lon_e6 = lround(longitude * 1e6);
    if (lat_e6 < -85051128 || lat_e6 > 85051128) return false;
    if (lon_e6 > 180000000) lon_e6 -= 360000000;
    if (lon_e6 < -180000000) lon_e6 += 360000000;
    flight_map map = *home; /* same radius and, deliberately, the same home scale */
    map.latitude_e6 = (int32_t)lat_e6;
    map.longitude_e6 = (int32_t)lon_e6;
    map.center_x = WORLD_RADIUS * RAD * (lon_e6 / 1e6);
    map.center_y = center_y;
    if (fabs(map.center_x) + ASPECT * map.half_height > MERCATOR_LIMIT) return false;
    if (!flight_map_anchor_of(home, &map, anchor_east, anchor_north)) return false;
    *out = map;
    return true;
}

bool flight_layer_anchor_update(bool following, float view_east, float view_north,
                                float threshold, bool exact, float *anchor_east,
                                float *anchor_north)
{
    if (!anchor_east || !anchor_north) return false;
    float east = *anchor_east, north = *anchor_north;
    if (!isfinite(east) || !isfinite(north)) east = north = 0;
    if (!following || !isfinite(view_east) || !isfinite(view_north)) {
        east = north = 0;
    } else {
        if (!isfinite(threshold) || threshold < 0) threshold = 0;
        const float pixel = 0.5f / VIEW_HALF_PX;
        if (fabsf(view_east - east) > threshold || fabsf(view_north - north) > threshold ||
            (exact && (fabsf(view_east - east) >= pixel || fabsf(view_north - north) >= pixel))) {
            /* Whole screen pixels: the fetch key stays stable for a settled view. */
            east = roundf(view_east * VIEW_HALF_PX) / VIEW_HALF_PX;
            north = roundf(view_north * VIEW_HALF_PX) / VIEW_HALF_PX;
            /* Back within the threshold of home: reuse the home composite. An exact
             * recentre keeps the precise anchor so a settled near-home view clears. */
            if (!exact && fabsf(east) <= threshold && fabsf(north) <= threshold) east = north = 0;
        }
    }
    bool changed = east != *anchor_east || north != *anchor_north;
    *anchor_east = east;
    *anchor_north = north;
    return changed;
}

void flight_view_anchored_shift(float view_east, float view_north, float anchor_east,
                                float anchor_north, int *dx, int *dy)
{
    int vx, vy, ax, ay;
    flight_view_layer_shift(view_east, view_north, &vx, &vy);
    flight_view_layer_shift(anchor_east, anchor_north, &ax, &ay);
    if (dx) *dx = vx - ax;
    if (dy) *dy = vy - ay;
}

unsigned flight_view_anchor_gap(float view_east, float view_north, float anchor_east,
                                float anchor_north)
{
    int dx, dy;
    flight_view_anchored_shift(view_east, view_north, anchor_east, anchor_north, &dx, &dy);
    unsigned gx = (unsigned)abs(dx), gy = (unsigned)abs(dy);
    if (gx >= FLIGHT_MAP_WIDTH || gy >= FLIGHT_MAP_HEIGHT) return FLIGHT_MAP_WIDTH * FLIGHT_MAP_HEIGHT;
    return gx * FLIGHT_MAP_HEIGHT + gy * FLIGHT_MAP_WIDTH - gx * gy;
}
