#ifndef AIR_LOCATION_STORE_H
#define AIR_LOCATION_STORE_H
#include "location.h"
/* Backend writes must be durable on success; independent slots must not
 * destroy one another. A failed write may leave a torn target slot.
 * Caller serializes all access. */
typedef struct {
 void *ctx;
 bool (*read)(void *, unsigned, uint8_t [24]);
 bool (*write)(void *, unsigned, const uint8_t [24]);
} AirStore;
bool air_store_load(AirStore io, AirLocation *out);
bool air_store_confirm(AirStore io, AirLocation *current, Geo candidate, bool explicit_confirm);
#endif
