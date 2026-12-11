#ifndef FLIGHT_MAP_H
#define FLIGHT_MAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FLIGHT_MAP_WIDTH 1024
#define FLIGHT_MAP_HEIGHT 600

typedef struct {
    int32_t latitude_e6;
    int32_t longitude_e6;
    unsigned radius_nm;
    double center_x;
    double center_y;
    double half_height;
} flight_map;

typedef enum { FLIGHT_AERIAL, FLIGHT_NIGHT_LIGHTS } flight_map_layer;

bool flight_map_init(flight_map *map, int32_t latitude_e6, int32_t longitude_e6,
                     unsigned radius_nm);
bool flight_map_project(const flight_map *map, double lat, double lon,
                        float *east, float *north);
/* Whole nautical miles that cover every point in the initialized viewport.
   This is the provider query radius. It is not the raw UI selection, which
   other branches store in tenths of a mile. */
unsigned flight_map_traffic_radius_nm(const flight_map *map);
bool flight_map_url(const flight_map *map, flight_map_layer layer, char *out, size_t size);
bool flight_map_key(const flight_map *map, flight_map_layer layer, char *out, size_t size);
#endif
