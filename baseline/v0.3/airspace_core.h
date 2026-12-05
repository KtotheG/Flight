#ifndef AIRSPACE_CORE_H
#define AIRSPACE_CORE_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
typedef struct {double lat,lon;} Geo;
typedef struct {double west,south,east,north;} Bounds;
typedef struct {double day,lights;} Lighting;
bool air_bounds(Geo center,double diameter_nm,Bounds *out);
Geo air_pixel_geo(Bounds b,double x,double y,unsigned width,unsigned height);
double air_distance_nm(Geo a,Geo b);
double air_solar_elevation(Geo g,int64_t utc_seconds);
Lighting air_lighting(double solar_elev);
uint16_t air_composite565(uint16_t day,uint16_t night,Lighting light);
bool air_icao(const char *input,char out[5]);
int air_report_age(int64_t observation,int64_t now);
#endif
