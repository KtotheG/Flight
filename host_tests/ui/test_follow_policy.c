#include "flight_follow.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    flight_follow f = {0};
    flight_follow_query q = {0};
    flight_map home;
    assert(flight_map_init(&home, 32200000, -111000000, 100));
    assert(flight_follow_start(&f, "abcdef"));
    assert(!flight_follow_observe(&f, "fedcba", 32.2, -112.0));
    assert(!flight_follow_observe(&f, "abcdef", NAN, -112.0));
    assert(flight_follow_observe(&f, "abcdef", 32.2, -110.0));
    /* Aircraft about 50 NM from Home, beyond default 10 NM view. */
    flight_map area = flight_follow_query_map(&q, &f, &home, 1);
    assert(area.longitude_e6 == -110000000 && q.active);
    assert(area.half_height > home.half_height);
    assert(home.longitude_e6 == -111000000);
    assert(flight_follow_query_map(&q, &f, &home, 1).longitude_e6 == -110000000);
    /* Missing/incorrect ID leaves the last actual report and query centre intact. */
    assert(!flight_follow_observe(&f, "fedcba", 31.0, -100.0));
    assert(flight_follow_query_map(&q, &f, &home, 1).longitude_e6 == -110000000);
    assert(!flight_follow_start(&f, "abcdef"));
    assert(flight_follow_observe(&f, "abcdef", 32.2, -109.99));
    assert(flight_follow_query_map(&q, &f, &home, 1).longitude_e6 == -110000000);
    assert(flight_follow_observe(&f, "abcdef", 32.2, -109.8));
    assert(flight_follow_query_map(&q, &f, &home, 1).longitude_e6 == -109800000);
    /* Explicit Stop during a gap beats a late reply; new acquisition is explicit. */
    flight_follow_stop(&f);
    assert(!flight_follow_observe(&f, "abcdef", 32.2, -109.6));
    assert(flight_follow_query_map(&q, &f, &home, 1).longitude_e6 == home.longitude_e6);
    assert(!q.active);
    assert(flight_follow_start(&f, "fedcba") && !f.have_position);
    assert(flight_follow_observe(&f, "fedcba", 32.2, -109.6));
    assert(flight_follow_query_map(&q, &f, &home, 2).longitude_e6 == -109600000);
    puts("Follow policy: start/ID validation/gap/reacquisition/recenter/Stop/late reply PASS");
    return 0;
}
