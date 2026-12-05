/* Portable session policy: no implicit location acquisition or mutation. */
#include "location.h"
#include <assert.h>
#include <string.h>
typedef enum { BOOT, WIFI_CHANGE, RANGE_CHANGE, EXPLICIT_SETUP, EXPLICIT_RELOCATE } Event;
static bool apply(AirLocation *s, Event e, Geo candidate, bool confirmed) {
    if (e == EXPLICIT_SETUP && !s->confirmed)
        return air_location_confirm(s,candidate,confirmed);
    if (e == EXPLICIT_RELOCATE && s->confirmed)
        return air_location_confirm(s,candidate,confirmed);
    return false;
}
int main(void) {
    AirLocation s={0}, restored={0};
    uint8_t before[24],after[24];
    Geo home={32.4,-111.2}, other={33,-112};
    assert(!apply(&s,BOOT,home,true));
    assert(apply(&s,EXPLICIT_SETUP,home,true));
    assert(air_location_encode(&s,before));
    for(int i=0;i<10000;i++){
        assert(!apply(&s,WIFI_CHANGE,other,true));
        assert(!apply(&s,RANGE_CHANGE,other,true));
        assert(!apply(&s,EXPLICIT_SETUP,other,true));
    }
    assert(air_location_encode(&s,after));
    assert(memcmp(before,after,24)==0);
    assert(air_location_decode(&restored,before));
    assert(!apply(&restored,BOOT,other,true));
    assert(!apply(&restored,EXPLICIT_RELOCATE,other,false));
    assert(apply(&restored,EXPLICIT_RELOCATE,other,true));
    assert(restored.generation==2);
    return 0;
}
