#include "flight_follow.h"
#include <assert.h>
#include <stdio.h>


/* The fixture provider returns the track only within the request sent to it.
   Distances are spherical nautical miles, independent of the UI projection. */
static bool provider_includes(const flight_map *area, unsigned radius_nm,
                              double lat, double lon)
{
    const double radians = 0.017453292519943295;
    const double center_lat = area->latitude_e6 / 1e6 * radians;
    const double target_lat = lat * radians;
    const double dlon = (lon - area->longitude_e6 / 1e6) * radians;
    const double s1 = sin((target_lat - center_lat) / 2);
    const double s2 = sin(dlon / 2);
    const double h = s1 * s1 + cos(center_lat) * cos(target_lat) * s2 * s2;
    return 2 * 3440.065 * asin(sqrt(fmin(1, h))) <= radius_nm;
}

static unsigned requested_radius(const flight_follow_query *q, const flight_map *area)
{
#ifdef FLIGHT_FOLLOW_GAP_BASELINE
    (void)q;
    return flight_map_traffic_radius_nm(area);
#else
    return flight_follow_query_radius_nm(q, area);
#endif
}

static bool filtered_observation(flight_follow *f, const flight_map *area,
                                 unsigned radius_nm, const char *id, double lon)
{
    return provider_includes(area, radius_nm, 0, lon) && flight_follow_observe(f, id, 0, lon);
}

static int test_moving_target_gap(void)
{
    flight_follow f = {0};
    flight_follow_query q = {0};
    flight_map home;
    assert(flight_map_init(&home, 0, 0, 10)); /* 1 NM display */
    assert(flight_follow_start(&f, "abcdef"));
    assert(flight_follow_observe(&f, "abcdef", 0, 1));
    const double last_lon = f.lon;
    const double next_lon = last_lon + 480.0 * (30.0 / 3600) / 60;
    flight_map area = flight_follow_query_map(&q, &f, &home, 1);
    const unsigned radius_nm = requested_radius(&q, &area);
    const double far_lon = last_lon + 24.0 / 60;
    assert(area.radius_tenths_nm == 10 && home.radius_tenths_nm == 10);
    assert(area.longitude_e6 == 1000000 && home.longitude_e6 == 0);
    assert(!filtered_observation(&f, &area, radius_nm, "abcdef", far_lon));
    assert(!filtered_observation(&f, &area, radius_nm, "bad123", next_lon));
    assert(f.have_position && f.lon == last_lon); /* beyond the bound/wrong ID: unchanged */
    assert(requested_radius(&q, &area) == radius_nm);
    if (!filtered_observation(&f, &area, radius_nm, "abcdef", next_lon)) {
        fprintf(stderr, "provider radius %u NM missed the aircraft after a 4 NM gap\n", radius_nm);
        return 42;
    }
    assert(radius_nm >= 5 && radius_nm <= 20);
    assert(fabs(f.lon - next_lon) < 1e-6);
    area = flight_follow_query_map(&q, &f, &home, 1);
    assert(fabs(area.longitude_e6 / 1e6 - next_lon) < 1e-6);
    /* Wide Follow preserves viewport coverage; non-Follow restores normal coverage. */
    flight_map wide;
    assert(flight_map_init(&wide, 0, 0, 250));
    area = flight_follow_query_map(&q, &f, &wide, 1);
    assert(requested_radius(&q, &area) == flight_map_traffic_radius_nm(&area));
    flight_follow_stop(&f);
    assert(!filtered_observation(&f, &area, radius_nm, "abcdef", next_lon));
    area = flight_follow_query_map(&q, &f, &home, 1);
    assert(!q.active && area.longitude_e6 == 0 && !f.have_position);
    assert(requested_radius(&q, &area) == flight_map_traffic_radius_nm(&home));
    printf("Filtered provider: %u NM search, 4 NM gap recovered, 24 NM gap held, Stop PASS\n", radius_nm);
    return 0;
}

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
    return test_moving_target_gap();
}
