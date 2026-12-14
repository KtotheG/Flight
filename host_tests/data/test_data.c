#include "flight_data.h"
#include "flight_map.h"
#include <math.h>

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define WEATHER(out, kind, station, payload, now) \
    flight_weather_parse(out, kind, station, payload, strlen(payload), now)
#define TRAFFIC(out, payload, now) \
    flight_traffic_parse(out, payload, strlen(payload), now)

static void test_aircraft_bearings(void)
{
    const char *json = "{\"ac\":["
        "{\"hex\":\"000001\",\"lat\":40,\"lon\":-74,\"seen_pos\":1,\"true_heading\":82.5,\"track\":120.25},"
        "{\"hex\":\"000002\",\"lat\":40,\"lon\":-74,\"seen_pos\":1,\"track\":0},"
        "{\"hex\":\"000003\",\"lat\":40,\"lon\":-74,\"seen_pos\":1,\"true_heading\":360,\"track\":359.75},"
        "{\"hex\":\"000004\",\"lat\":40,\"lon\":-74,\"seen_pos\":1,\"mag_heading\":90},"
        "{\"hex\":\"000005\",\"lat\":40,\"lon\":-74,\"seen_pos\":1,\"true_heading\":\"40\",\"track\":-1},"
        "{\"hex\":\"000006\",\"lat\":40,\"lon\":-74,\"seen_pos\":1,\"true_heading\":1e999,\"track\":361},"
        "{\"hex\":\"000007\",\"lat\":40,\"lon\":-74,\"seen_pos\":1,\"true_heading\":0,\"track\":null}"
        "]}";
    flight_traffic traffic;
    assert(TRAFFIC(&traffic, json, 10100) == FLIGHT_PARSE_OK && traffic.count == 7);
    const flight_aircraft *a = traffic.aircraft;
    assert(a[0].true_heading_known && a[0].true_heading_deg == 82.5f);
    assert(a[0].ground_track_known && a[0].ground_track_deg == 120.25f);
    assert(!a[1].true_heading_known && a[1].ground_track_known && a[1].ground_track_deg == 0.0f);
    assert(a[2].true_heading_known && a[2].true_heading_deg == 0.0f);
    assert(a[2].ground_track_known && a[2].ground_track_deg == 359.75f);
    for (unsigned i = 3; i < 6; ++i)
        assert(!a[i].true_heading_known && !a[i].ground_track_known);
    assert(a[6].true_heading_known && a[6].true_heading_deg == 0.0f && !a[6].ground_track_known);
}

static void test_json_embedded_nul(void)
{
    flight_traffic traffic = {0};
    const char *valid = "{\"ac\":[{\"hex\":\"abc123\",\"lat\":33,\"lon\":-112,\"seen_pos\":1}]}";
    assert(TRAFFIC(&traffic, valid, 10100) == FLIGHT_PARSE_OK && traffic.count == 1);
    const char *aliased = "{\"ac\":[{\"hex\":\"abc123\\u0000def456\",\"lat\":33,\"lon\":-112,\"seen_pos\":1}]}";
    assert(TRAFFIC(&traffic, aliased, 10101) == FLIGHT_PARSE_INVALID);
    assert(traffic.count == 1 && !strcmp(traffic.aircraft[0].hex, "abc123"));
    const char *key = "{\"ac\\u0000other\":[]}";
    assert(TRAFFIC(&traffic, key, 10101) == FLIGHT_PARSE_INVALID);
    const char *literal = "{\"ac\":[],\"note\":\"\\\\u0000\"}";
    assert(TRAFFIC(&traffic, literal, 10102) == FLIGHT_PARSE_EMPTY);
    const char *escaped_quote = "{\"ac\":[],\"note\":\"\\\"\\\\u0000\"}";
    assert(TRAFFIC(&traffic, escaped_quote, 10103) == FLIGHT_PARSE_EMPTY);
    flight_weather report = {0};
    const char *weather = "[{\"icaoId\":\"KTUS\",\"rawOb\":\"METAR KTUS\\u0000 truncated\",\"obsTime\":10000}]";
    assert(WEATHER(&report, FLIGHT_METAR, "KTUS", weather, 10100) == FLIGHT_PARSE_INVALID);
}

int main(void)
{
    test_json_embedded_nul();
    test_aircraft_bearings();
    char icao[5];
    assert(flight_icao_parse("kjfk", icao) && strcmp(icao, "KJFK") == 0);
    assert(!flight_icao_parse("JFK", icao));
    assert(!flight_icao_parse("KJFK?", icao));
    assert(!flight_icao_parse("KJF\n", icao));

    flight_weather report = {0};
    const char *metar = "[{\"icaoId\":\"KJFK\",\"rawOb\":\"older\",\"obsTime\":9999},"
        "{\"icaoId\":\"KLGA\",\"rawOb\":\"wrong airport\",\"obsTime\":10005},"
        "{\"icaoId\":\"KJFK\",\"rawOb\":\"newer\",\"obsTime\":10001}]";
    assert(WEATHER(&report, FLIGHT_METAR, "kjfk", metar, 10006) == FLIGHT_PARSE_OK);
    assert(strcmp(report.text, "newer") == 0);
    assert(flight_weather_status(&report, "KJFK", FLIGHT_METAR, 10007) == FLIGHT_CURRENT);
    assert(flight_weather_status(&report, "KLGA", FLIGHT_METAR, 10007) == FLIGHT_UNAVAILABLE);
    assert(flight_weather_status(&report, "KJFK", FLIGHT_TAF, 10007) == FLIGHT_UNAVAILABLE);
    assert(flight_weather_status(&report, "KJFK", FLIGHT_METAR, 15402) == FLIGHT_STALE);
    assert(WEATHER(&report, FLIGHT_METAR, "KJFK", "[] garbage", 10007) == FLIGHT_PARSE_INVALID);
    assert(WEATHER(&report, FLIGHT_METAR, "KJFK", "[{\"icaoId\":\"KLGA\"}]", 10007)
           == FLIGHT_PARSE_INVALID);
    assert(WEATHER(&report, FLIGHT_ATIS, "KJFK", metar, 10007) == FLIGHT_PARSE_INVALID);
    assert(strcmp(report.text, "newer") == 0);
    report.refresh_failed = true;
    assert(flight_weather_status(&report, "KJFK", FLIGHT_METAR, 10007) == FLIGHT_STALE);
    assert(WEATHER(&report, FLIGHT_METAR, "KJFK", "[] \n", 10008) == FLIGHT_PARSE_EMPTY);
    assert(flight_weather_status(&report, "KJFK", FLIGHT_METAR, 10008) == FLIGHT_UNAVAILABLE);

    const char *taf = "[{\"icaoId\":\"KJFK\",\"issueTime\":\"2026-12-06T23:33:00.000Z\","
        "\"validTimeTo\":1796709600,\"rawTAF\":\"TAF KJFK 062333Z 0700/0806\"}]";
    assert(WEATHER(&report, FLIGHT_TAF, "KJFK", taf, 1796601600) == FLIGHT_PARSE_OK);
    assert(report.reported_at == 1796599980);
    assert(flight_weather_status(&report, "KJFK", FLIGHT_TAF, 1796601600) == FLIGHT_CURRENT);
    assert(flight_weather_status(&report, "KJFK", FLIGHT_TAF, 1796709600) == FLIGHT_STALE);

    const char *atis = "{\"result\":{\"isError\":false,\"structuredContent\":{"
        "\"airport_id\":\"KJFK\",\"display_type\":\"atis\",\"text\":\"Fixture ATIS\","
        "\"observed_at\":\"2026-12-06T23:33:00Z\"}}}";
    assert(flight_atis_parse(&report, "KJFK", atis, strlen(atis), 1796601600) == FLIGHT_PARSE_OK);
    assert(report.reported_at == 1796599980);
    assert(flight_weather_status(&report, "KJFK", FLIGHT_ATIS, 1796601600) == FLIGHT_CURRENT);
    assert(flight_weather_status(&report, "KJFK", FLIGHT_ATIS, 1796602800) == FLIGHT_STALE);
    assert(flight_atis_parse(&report, "KLGA", atis, strlen(atis), 1796601600) == FLIGHT_PARSE_INVALID);
    const char *asos = "station,valid,metar\r\n"
        "JFK,2026-12-06 23:30,KJFK 062330Z AUTO SAMPLE MADISHF\r\n";
    assert(flight_surface_parse(&report, FLIGHT_ASOS, "KJFK", asos, strlen(asos), 1796600400) == FLIGHT_PARSE_OK);
    assert(flight_weather_status(&report, "KJFK", FLIGHT_ASOS, 1796600400) == FLIGHT_CURRENT);
    assert(flight_weather_status(&report, "KJFK", FLIGHT_METAR, 1796600400) == FLIGHT_UNAVAILABLE);
    assert(flight_surface_parse(&report, FLIGHT_ASOS, "KLGA", asos, strlen(asos), 1796600400) == FLIGHT_PARSE_INVALID);
    const char *catalog = "{\"result\":{\"isError\":false,\"structuredContent\":{"
        "\"stations\":[{\"icao\":\"KBLM\",\"station_type\":\"AWOS-3PT\"},"
        "{\"icao\":\"KSMQ\",\"station_type\":\"ASOS\"}]}}}";
    assert(flight_surface_catalog("KBLM", catalog, strlen(catalog)) == FLIGHT_AWOS);
    assert(flight_surface_catalog("KSMQ", catalog, strlen(catalog)) == FLIGHT_ASOS);
    assert(flight_surface_catalog("KJFK", catalog, strlen(catalog)) == FLIGHT_REPORT_TYPES);
    const char *awos = "station,valid,metar\n"
        "BLM,2026-12-06 23:30,KBLM 062330Z AUTO SAMPLE MADISHF\n";
    assert(flight_surface_parse(&report, FLIGHT_AWOS, "KBLM", awos, strlen(awos), 1796600400)
           == FLIGHT_PARSE_OK);
    assert(flight_weather_status(&report, "KBLM", FLIGHT_ASOS, 1796600400)
           == FLIGHT_UNAVAILABLE);
    flight_traffic traffic = {0};
    const char *aircraft = "{\"ac\":[{\"hex\":\"a1b2c3\",\"flight\":\"UAL1518 \","
        "\"lat\":40.5,\"lon\":-74.2,\"seen_pos\":3.25,\"alt_baro\":2900},"
        "{\"hex\":\"a923a9\",\"lat\":40.6,\"lon\":-74.1,\"seen_pos\":0,\"alt_baro\":\"ground\"},"
        "{\"hex\":\"aaaaaa\",\"lat\":91,\"lon\":11,\"seen_pos\":0},"
        "{\"hex\":\"bbbbbb\",\"lat\":10,\"lon\":11,\"seen_pos\":121}]}";
    assert(TRAFFIC(&traffic, aircraft, 10100) == FLIGHT_PARSE_OK && traffic.count == 2);
    assert(!strcmp(traffic.aircraft[0].callsign, "UAL1518"));
    assert(traffic.aircraft[0].altitude_known && traffic.aircraft[0].altitude_ft == 2900);
    assert(!traffic.aircraft[1].altitude_known && traffic.aircraft[1].on_ground);
    assert(TRAFFIC(&traffic, "{}", 10101) == FLIGHT_PARSE_INVALID && traffic.count == 2);
    assert(flight_traffic_status(&traffic, 10101) == FLIGHT_CURRENT);
    assert(flight_traffic_status(&traffic, 10221) == FLIGHT_STALE);
    traffic.refresh_failed = true;
    assert(flight_traffic_status(&traffic, 10101) == FLIGHT_STALE);
    assert(TRAFFIC(&traffic, "{\"ac\":[]}", 10222) == FLIGHT_PARSE_EMPTY);
    assert(!traffic.count && flight_traffic_status(&traffic, 10222) == FLIGHT_CURRENT);
    const char *nearby = "[{\"icaoId\":\"KJFK\",\"lat\":40.639,\"lon\":-73.764,"
        "\"obsTime\":20000,\"rawOb\":\"METAR KJFK\"},"
        "{\"icaoId\":\"KLGA\",\"lat\":40.779,\"lon\":-73.88,"
        "\"obsTime\":20001,\"rawOb\":\"METAR KLGA\"}]";
    assert(flight_weather_nearest(nearby, strlen(nearby), 40.7, -73.78, 20002, icao));
    assert(!strcmp(icao, "KJFK"));
    assert(!flight_weather_nearest(nearby, strlen(nearby), 40.7, -73.78, 26000, icao));

    flight_map map;
    char day_url[512], lights_url[512], key[64];
    float x, y;
    /* The bound must cover the wider-than-tall viewport as well as the ring. */
    assert(flight_map_init(&map, 0, 0, 1000));
    assert(flight_map_traffic_radius_nm(&map) == 198);
    assert(flight_map_init(&map, 84000000, 179900000, 1000));
    unsigned polar_radius = flight_map_traffic_radius_nm(&map);
    assert(polar_radius > 200 && polar_radius < 250);
    assert(flight_map_init(&map, -84000000, -179900000, 1000));
    assert(flight_map_traffic_radius_nm(&map) == polar_radius);
    assert(flight_map_init(&map, 40639160, -73763940, 250));
    assert(flight_map_project(&map, 40.63916, -73.76394, &x, &y) && fabsf(x) < 1e-6f &&
           fabsf(y) < 1e-6f);
    assert(flight_map_url(&map, FLIGHT_AERIAL, day_url, sizeof day_url));
    assert(flight_map_url(&map, FLIGHT_NIGHT_LIGHTS, lights_url, sizeof lights_url));
    const char *day_bbox = strstr(day_url, "&BBOX=");
    const char *night_bbox = strstr(lights_url, "&BBOX=");
    assert(day_bbox && night_bbox);
    size_t bbox = strcspn(night_bbox + 6, "&");
    assert(strlen(day_bbox + 6) == bbox && !strncmp(day_bbox + 6, night_bbox + 6, bbox));
    assert(strstr(day_url, "s2cloudless-2024_3857"));
    assert(strstr(day_url, "&WIDTH=1024&HEIGHT=600&FORMAT=image/jpeg"));
    assert(strstr(lights_url, "&WIDTH=256&HEIGHT=150&"));
    assert(flight_map_key(&map, FLIGHT_AERIAL, key, sizeof key));
    assert(!strcmp(key, "v4_40639160_-73763940_250.jpg"));
    assert(flight_map_key(&map, FLIGHT_NIGHT_LIGHTS, key, sizeof key));
    assert(!strcmp(key, "v4_40639160_-73763940_250.png"));
    assert(flight_map_init(&map, 40639160, -73763940, 25));
    assert(fabs(map.half_height - (2.5 * 1852.0 / cos(40.63916 * 0.017453292519943295))) < 1e-6);
    assert(flight_map_key(&map, FLIGHT_AERIAL, key, sizeof key));
    assert(!strcmp(key, "v4_40639160_-73763940_25.jpg"));
    assert(flight_map_url(&map, FLIGHT_NIGHT_LIGHTS, lights_url, sizeof lights_url));
    assert(strstr(lights_url, "&WIDTH=128&HEIGHT=75&"));
    const unsigned ranges[] = {10, 25, 50, 100, 250, 300, 400, 500, 1000};
    char previous_key[64] = "";
    for (size_t i = 0; i < sizeof ranges / sizeof *ranges; ++i) {
        assert(flight_map_init(&map, 40639160, -73763940, ranges[i]));
        assert(flight_map_url(&map, FLIGHT_AERIAL, day_url, sizeof day_url));
        const char *bounds = strstr(day_url, "&BBOX=");
        double west, south, east, north;
        assert(bounds && sscanf(bounds + 6, "%lf,%lf,%lf,%lf", &west, &south, &east, &north) == 4);
        assert(fabs((north - south) - 2 * map.half_height) < 0.002);
        assert(fabs((east - west) / (north - south) -
                    (double)FLIGHT_MAP_WIDTH / FLIGHT_MAP_HEIGHT) < 1e-6);
        assert(strstr(day_url, "&WIDTH=1024&HEIGHT=600&FORMAT=image/jpeg"));
        assert(flight_map_key(&map, FLIGHT_AERIAL, key, sizeof key));
        assert(strcmp(previous_key, key) != 0);
        snprintf(previous_key, sizeof previous_key, "%s", key);
    }
    assert(!flight_map_traffic_radius_nm(NULL));
    assert(!flight_map_traffic_radius_nm(&(flight_map){0}));
    assert(!flight_map_traffic_radius_nm(&(flight_map){.half_height = NAN}));
    assert(!flight_map_traffic_radius_nm(&(flight_map){.half_height = 100, .center_y = INFINITY}));
    assert(flight_map_init(&map, 0, 0, 25));
    assert(flight_map_traffic_radius_nm(&map) == 5);
    assert(flight_map_init(&map, 33448400, -112074000, 500));
    assert(flight_map_traffic_radius_nm(&map) == 100);
    assert(flight_map_traffic_radius_nm(&map) != 500);
    map.latitude_e6 = 0;
    map.center_y = 0;
    map.half_height = 800000.0;
    assert(flight_map_traffic_radius_nm(&map) == 855);
    assert(flight_map_init(&map, 0, 179990000, 250));
    assert(!flight_map_url(&map, FLIGHT_AERIAL, day_url, sizeof day_url));
    assert(flight_map_project(&map, 0, -179.99, &x, &y) && x > 0 && x < 0.1f);
    puts("Flight data parser and freshness regressions passed");
    return 0;
}
