/* Exercise the real selected-aircraft detail call with two provider query centers. */
#include "flight_data.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct { int32_t latitude_e6, longitude_e6; } saved_map;

static void selected_detail(const flight_traffic *snapshot, const flight_aircraft *a,
                            const saved_map *map, char out[384])
{
    const char *selected = a->hex;
    const int64_t now = snapshot->fetched_at;
    const bool stale = false;
    const unsigned shown_range = 10, range_tenths_nm = 10;
    const flight_traffic shown = *snapshot;
    char detail[384] = "";
    (void)map;
#include "selected_detail.inc"
    memcpy(out, detail, sizeof detail);
}

int main(void)
{
    const char *json = "{\"now\":1796911490001,\"ac\":["
                       "{\"hex\":\"faa111\",\"lat\":0.85,\"lon\":0,\"seen_pos\":2},"
                       "{\"hex\":\"a00011\",\"lat\":0.1,\"lon\":0,\"seen_pos\":2}]}";
    flight_traffic_query query = {.fetched_at = 1796911490, .home_lat = 0, .home_lon = 0};
    const saved_map home = {0, 0};
    flight_traffic shown;
    char detail[384];
    assert(flight_traffic_parse_near(&shown, json, strlen(json), &query) == FLIGHT_PARSE_OK);
    assert(shown.count == 2 && !strcmp(shown.aircraft[0].hex, "a00011"));
    selected_detail(&shown, &shown.aircraft[1], &home, detail);
    assert(strstr(detail, "Distance 51.0 NM\n"));

    query.home_lat = 0.85; /* Follow moved the provider query to the tracked aircraft. */
    assert(flight_traffic_parse_near(&shown, json, strlen(json), &query) == FLIGHT_PARSE_OK);
    assert(shown.count == 2 && !strcmp(shown.aircraft[0].hex, "faa111"));
    const double ranked_distance = shown.aircraft[0].distance_nm;
    assert(ranked_distance < 0.01);
    selected_detail(&shown, &shown.aircraft[0], &home, detail);
    if (!strstr(detail, "Distance 51.0 NM\n")) fprintf(stderr, "Recentered selected detail:\n%s\n", detail);
    assert(strstr(detail, "Distance 51.0 NM\n"));
    assert(shown.aircraft[0].distance_nm == ranked_distance);

    const saved_map invalid = {91000000, 0};
    selected_detail(&shown, &shown.aircraft[0], &invalid, detail);
    assert(strstr(detail, "Distance Unknown\n"));
#ifdef CHECK_MISSING_HOME
    assert(flight_aircraft_detail_from_home(detail, sizeof detail, &shown, &shown.aircraft[0],
                                           query.fetched_at, false, false, NAN, NAN));
    assert(strstr(detail, "Distance Unknown\n"));
#endif
    puts("Saved-Home selected detail and query-relative ranking passed");
    return 0;
}
