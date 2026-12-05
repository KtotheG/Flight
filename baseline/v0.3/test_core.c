#include "airspace_core.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
int main(void){Bounds b;Geo g={32.4,-111.2};assert(air_bounds(g,50,&b));assert(fabs(air_distance_nm(g,(Geo){b.north,g.lon})-25)<.01);assert(fabs(air_distance_nm(g,(Geo){g.lat,b.east})-25)<.01);Geo a=air_pixel_geo(b,359.5,359.5,720,720);assert(fabs(a.lat-g.lat)<1e-9&&fabs(a.lon-g.lon)<1e-9);assert(!air_bounds((Geo){0,179.99},50,&b));assert(!air_bounds(g,0,&b));assert(!air_bounds((Geo){90,0},50,&b));assert(!air_bounds((Geo){NAN,0},50,&b));
int64_t noon=1774008000;double d=air_solar_elevation((Geo){0,0},noon),n=air_solar_elevation((Geo){0,0},noon-43200);printf("Equinox noon %.3f deg; midnight %.3f deg\n",d,n);assert(d>85&&n<-85);assert(air_solar_elevation((Geo){0,180},noon)<-85);assert(air_lighting(20).day==1&&air_lighting(20).lights==0);assert(air_lighting(-20).day<.1&&air_lighting(-20).lights==1);assert(air_lighting(0).day>air_lighting(-6).day);assert(air_composite565(0xffff,0xffff,air_lighting(20))==0xffff);assert(air_composite565(0,0xffff,air_lighting(-20))==0xffff);char code[5];assert(air_icao("ktus",code)&&!strcmp(code,"KTUS"));assert(!air_icao("K1US",code));assert(!air_icao("KAV",code));assert(air_report_age(noon-1800,noon)==0);assert(air_report_age(noon-5000,noon)==1);assert(air_report_age(noon-9000,noon)==2);assert(air_report_age(0,noon)==3);assert(isnan(air_pixel_geo(b,0,0,0,600).lat));
assert(isnan(air_pixel_geo(b,0,0,1024,0).lon));
assert(isnan(air_pixel_geo(b,-1,0,1024,600).lat));
assert(isnan(air_pixel_geo(b,1024,0,1024,600).lat));
assert(isnan(air_pixel_geo(b,NAN,0,1024,600).lat));
assert(isnan(air_pixel_geo((Bounds){0,0,0,0},0,0,1024,600).lat));
assert(air_bounds(g,200,&b));assert(!air_bounds(g,200.001,&b));
assert(air_report_age(INT64_MAX,INT64_MAX)==0);
assert(air_report_age(INT64_MAX,INT64_MAX-121)==3);
assert(air_report_age(INT64_MAX,INT64_MAX-120)==0);
assert(air_report_age(1,INT64_MAX)==2);
assert(air_report_age(1,INT64_MIN)==3);
assert(air_composite565(0xffff,0,(Lighting){NAN,0})==0xffff);
assert(air_composite565(0xffff,0xffff,(Lighting){-1,2})==0xffff);
assert(air_composite565(0xffff,0xffff,(Lighting){-1,-1})==0);
puts("All core assertions passed, including adversarial projection, timestamp and lighting inputs.");}
