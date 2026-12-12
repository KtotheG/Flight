#include "flight_map.h"

#include <math.h>
#include <stdio.h>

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
