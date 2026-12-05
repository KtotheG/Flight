#ifndef AIR_LOCATION_H
#define AIR_LOCATION_H
#include "airspace_core.h"
typedef struct { Geo home; bool confirmed; unsigned generation; } AirLocation;
bool air_location_confirm(AirLocation *s, Geo candidate, bool user_confirmed);
bool air_location_encode(const AirLocation *s, uint8_t out[24]);
bool air_location_decode(AirLocation *s,const uint8_t in[24]);
#endif
