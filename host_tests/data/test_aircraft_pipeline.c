#include "flight_data.h"
#include "flight_feed.h"
#include "flight_http_headers.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOME_LAT 33.4484
#define HOME_LON -112.0740
#define DEVICE_NOW 1796911400LL

static const char *fixture_body =
    "{\"now\":1796911490001,\"ac\":["
    "{\"hex\":\"a1b2c3\",\"flight\":\"UAL1518 \",\"lat\":33.5,\"lon\":-112.07,"
    "\"seen_pos\":3.25,\"alt_baro\":2900,\"squawk\":\"7700\",\"emergency\":\"general\",\"dbFlags\":1},"
    "{\"hex\":\"00abcd\",\"lat\":33.46,\"lon\":-112.08,\"seen_pos\":45,\"alt_baro\":\"ground\","
    "\"squawk\":\"0750\",\"emergency\":\"none\"},"
    "{\"hex\":\"00abce\",\"lat\":33.47,\"lon\":-112.09,\"seen_pos\":12,\"squawk\":\"7600\","
    "\"emergency\":\"nordo\",\"dbFlags\":8},"
    "{\"hex\":\"00abcf\",\"lat\":33.48,\"lon\":-112.1,\"seen_pos\":4,\"dbFlags\":9,"
    "\"emergency\":\"lifeguard\",\"squawk\":\"1200\"},"
    "{\"hex\":\"bad507\",\"lat\":33.2,\"lon\":-112.2,\"seen_pos\":2,\"squawk\":\"7778\","
    "\"emergency\":\"not-a-status\"},"
    "{\"hex\":\"a0e501\",\"squawk\":\"7700\",\"emergency\":\"unlawful\",\"seen_pos\":1},"
    "{\"hex\":\"01d905\",\"lat\":34.2,\"lon\":-112.2,\"seen_pos\":61,\"squawk\":\"7700\","
    "\"emergency\":\"downed\"}]}";

typedef struct {
    int calls;
    int fi_calls;
    int lol_calls;
    int fi_status;
    int lol_status;
    int retry_after_s;
    bool timed_out;
    int64_t elapsed_ms;
    int64_t completed_unix_s;
    int64_t completed_mono_ms;
    const char *body;
} split_http;

static int split_get(const flight_http_request *request, flight_http_response *response, void *context)
{
    split_http *http = context;
    bool fi = strstr(request->url, "opendata.adsb.fi") != NULL;
    http->calls++;
    if (fi) http->fi_calls++;
    else http->lol_calls++;
    response->owns_body = false;
    response->retry_after_s = http->retry_after_s;
    response->timed_out = fi && http->timed_out;
    response->status = fi ? http->fi_status : http->lol_status;
    if (response->timed_out) response->status = 0;
    if (response->status == 200 && http->body) {
        response->body = (char *)http->body;
        response->length = strlen(http->body);
    } else {
        response->body = NULL;
        response->length = 0;
    }
    response->elapsed_ms = http->elapsed_ms;
    response->completed_unix_s = http->completed_unix_s;
    response->completed_mono_ms = http->completed_mono_ms;
    assert(request->timeout_ms == FLIGHT_FEED_HTTP_TIMEOUT_MS);
    return 0;
}

static const flight_aircraft *find_hex(const flight_traffic *traffic, const char *hex)
{
    for (size_t i = 0; i < traffic->count; ++i)
        if (strcmp(traffic->aircraft[i].hex, hex) == 0) return &traffic->aircraft[i];
    return NULL;
}

static void test_contract_fields(void)
{
    flight_traffic traffic;
    flight_traffic_query query = {.fetched_at = DEVICE_NOW, .home_lat = HOME_LAT, .home_lon = HOME_LON};
    const flight_aircraft *emergency, *none, *nordo, *flags, *bad, *stale;
    FILE *fixture = fopen("host_tests/data/fixtures/squawk.json", "rb");
    char file_body[4096];
    size_t file_len;
    assert(fixture);
    file_len = fread(file_body, 1, sizeof file_body - 1, fixture);
    fclose(fixture);
    file_body[file_len] = 0;
    assert(file_len > 0 && file_body[file_len - 1] != 0);
    assert(flight_traffic_parse_near(&traffic, file_body, file_len, &query) == FLIGHT_PARSE_OK);
    assert(traffic.provider_time_known);
    assert(traffic.provider_now_ms == 1796911490001LL);
    emergency = find_hex(&traffic, "a1b2c3");
    none = find_hex(&traffic, "00abcd");
    nordo = find_hex(&traffic, "00abce");
    flags = find_hex(&traffic, "00abcf");
    bad = find_hex(&traffic, "bad507");
    stale = find_hex(&traffic, "01d905");
    assert(emergency && none && nordo && flags && bad);
    assert(!stale);
    /* Position time comes from provider now minus seen_pos, not from receipt. */
    assert(emergency->position_time_ms != DEVICE_NOW * 1000);
    assert(emergency->position_time_ms == 1796911490001LL - 3250);
    assert(!find_hex(&traffic, "a0e501"));
    assert(!strcmp(emergency->squawk, "7700"));
    assert(emergency->emergency == FLIGHT_EMERGENCY_GENERAL);
    assert(emergency->db_flags == 1 && emergency->military && emergency->positioned);
    assert(!strcmp(emergency->callsign, "UAL1518"));
    assert(flight_aircraft_position_age_s(&traffic, emergency, DEVICE_NOW) == 3.25);
    assert(flight_aircraft_alert_eligible(&traffic, emergency, DEVICE_NOW));
    assert(!flight_aircraft_alert_eligible(&traffic, emergency, DEVICE_NOW + 28));
    assert(!strcmp(none->squawk, "0750"));
    assert(none->emergency == FLIGHT_EMERGENCY_NONE);
    assert(FLIGHT_EMERGENCY_NONE != 0);
    assert(none->db_flags == -1 && !none->military && none->on_ground);
    assert(!flight_aircraft_alert_eligible(&traffic, none, DEVICE_NOW));
    assert(none->position_age_s == 45);
    assert(!strcmp(nordo->squawk, "7600"));
    assert(nordo->emergency == FLIGHT_EMERGENCY_NORDO);
    assert(nordo->db_flags == 8 && !nordo->military);
    assert(flight_aircraft_alert_eligible(&traffic, nordo, DEVICE_NOW));
    assert(flags->db_flags == 9 && flags->military);
    assert(flags->emergency == FLIGHT_EMERGENCY_LIFEGUARD);
    assert(!strcmp(flags->squawk, "1200"));
    assert(!bad->squawk[0]);
    /* Emitter category (restyle symbols): valid kept, malformed dropped. */
    assert(find_hex(&traffic, "a1b2c3") && !strcmp(find_hex(&traffic, "a1b2c3")->category, "A3"));
    assert(find_hex(&traffic, "00abce") && !find_hex(&traffic, "00abce")->category[0]);
    assert(bad->emergency == FLIGHT_EMERGENCY_UNKNOWN);

    {
        flight_aircraft ghost = {.latitude = 33.0, .longitude = -112.0, .positioned = false,
                                 .position_age_s = 1};
        memcpy(ghost.hex, "ffffff", 7);
        memcpy(ghost.squawk, "7700", 4);
        ghost.emergency = FLIGHT_EMERGENCY_UNLAWFUL;
        assert(!flight_aircraft_alert_eligible(&traffic, &ghost, DEVICE_NOW));
    }

    assert(flight_traffic_parse(&traffic, fixture_body, strlen(fixture_body), DEVICE_NOW) == FLIGHT_PARSE_OK);
    assert(find_hex(&traffic, "01d905"));
    assert(!find_hex(&traffic, "a0e501"));
    assert(!strcmp(traffic.aircraft[0].hex, "a1b2c3"));

    {
        const char *seconds = "{\"now\":1796911490,\"ac\":[{\"hex\":\"abc123\",\"lat\":33.45,"
                              "\"lon\":-112.07,\"seen_pos\":3.25}]}";
        assert(flight_traffic_parse_near(&traffic, seconds, strlen(seconds), &query) == FLIGHT_PARSE_OK);
        assert(traffic.provider_now_ms == 1796911490000LL);
        assert(traffic.aircraft[0].position_time_ms == 1796911490000LL - 3250);
    }
}

static void test_nearest_and_stale(void)
{
    char *json = malloc(64 * 1024);
    size_t used = 0;
    flight_traffic traffic;
    flight_traffic_query query = {.fetched_at = DEVICE_NOW, .home_lat = HOME_LAT, .home_lon = HOME_LON};
    const flight_aircraft *near, *far;
    double previous = -1;
    assert(json);
    used += (size_t)snprintf(json + used, 64 * 1024 - used, "{\"now\":1796911490001,\"ac\":[");
    for (int i = 0; i < 70; ++i) {
        double lat = HOME_LAT + (70 - i) * 0.02;
        used += (size_t)snprintf(json + used, 64 * 1024 - used,
                                 "%s{\"hex\":\"%06x\",\"lat\":%.5f,\"lon\":%.5f,\"seen_pos\":1,"
                                 "\"alt_baro\":%s}",
                                 i ? "," : "", i, lat, HOME_LON,
                                 i < 64 ? "\"ground\"" : "12000");
    }
    used += (size_t)snprintf(json + used, 64 * 1024 - used, "]}");
    assert(flight_traffic_parse_near(&traffic, json, used, &query) == FLIGHT_PARSE_OK);
    assert(traffic.count == FLIGHT_AIRCRAFT_LIMIT);
    assert(traffic.truncated);
    assert(!find_hex(&traffic, "000000"));
    near = find_hex(&traffic, "000045");
    far = find_hex(&traffic, "000006");
    assert(near && far);
    assert(near->distance_nm < far->distance_nm);
    assert(near->distance_nm > 0 && near->distance_nm < 5);
    assert(!near->on_ground && far->on_ground);
    for (size_t i = 0; i < traffic.count; ++i) {
        assert(traffic.aircraft[i].distance_nm >= previous);
        previous = traffic.aircraft[i].distance_nm;
        assert(traffic.aircraft[i].distance_nm <= far->distance_nm + 0.001);
    }
    assert(flight_aircraft_alert_eligible(&traffic, near, DEVICE_NOW));
    flight_traffic_expire(&traffic, DEVICE_NOW + 60, FLIGHT_POSITION_STALE_S);
    assert(traffic.count == 0);

    {
        const char *pair = "{\"now\":1796911490001,\"ac\":["
                           "{\"hex\":\"faa111\",\"lat\":34.4484,\"lon\":-112.0740,\"seen_pos\":2},"
                           "{\"hex\":\"a00011\",\"lat\":33.4484,\"lon\":-112.0740,\"seen_pos\":2}]}";
        assert(flight_traffic_parse_near(&traffic, pair, strlen(pair), &query) == FLIGHT_PARSE_OK);
        assert(!strcmp(traffic.aircraft[0].hex, "a00011"));
        assert(traffic.aircraft[0].distance_nm < 0.01);
        assert(traffic.aircraft[1].distance_nm > 59 && traffic.aircraft[1].distance_nm < 61);
    }
    {
        flight_traffic_query dateline = {.fetched_at = DEVICE_NOW, .home_lat = 0, .home_lon = 179.9};
        const char *wrap = "{\"now\":1796911490001,\"ac\":[{\"hex\":\"a0a900\",\"lat\":0,"
                           "\"lon\":-179.9,\"seen_pos\":1}]}";
        assert(flight_traffic_parse_near(&traffic, wrap, strlen(wrap), &dateline) == FLIGHT_PARSE_OK);
        assert(traffic.aircraft[0].distance_nm > 11 && traffic.aircraft[0].distance_nm < 13);
    }
    free(json);
}

static void test_cadence_is_provider_poll(void)
{
    flight_feed feed;
    split_http http = {.fi_status = 200, .lol_status = 200, .retry_after_s = -1, .body = fixture_body};
    flight_traffic traffic;
    int fetches = 0;
    assert(FLIGHT_FEED_INTERVAL_MS >= 3000 && FLIGHT_FEED_INTERVAL_MS <= 5000);
    assert(FLIGHT_FEED_MIN_GAP_MS >= 1000);
    flight_feed_init(&feed);
    for (int64_t ms = 0; ms <= 16000; ms += 100) {
        flight_feed_plan plan;
        flight_feed_class class = flight_feed_poll(&feed, ms, DEVICE_NOW, HOME_LAT, HOME_LON, 25,
                                                   split_get, &http, &plan, &traffic);
        flight_traffic_expire(&traffic, DEVICE_NOW, FLIGHT_POSITION_STALE_S);
        (void)flight_traffic_status(&traffic, DEVICE_NOW);
        if (class == FLIGHT_FEED_WAIT) {
            assert(plan.action == FLIGHT_FEED_PLAN_WAIT);
            continue;
        }
        assert(class == FLIGHT_FEED_OK);
        assert(plan.action == FLIGHT_FEED_PLAN_FETCH);
        assert(strstr(plan.url, "https://opendata.adsb.fi/api/v3/lat/33.44840/lon/-112.07400/dist/25"));
        assert(ms % FLIGHT_FEED_INTERVAL_MS == 0);
        fetches++;
    }
    assert(fetches == 5);
    assert(http.calls == 5);
    assert(http.fi_calls == 5 && http.lol_calls == 0);
    assert(!strcmp(traffic.provider, "adsb.fi"));
    assert(!strcmp(flight_provider_credit_url(traffic.provider), "https://adsb.fi"));
}

static void test_quota_backoff_failover(void)
{
    flight_feed feed;
    flight_traffic traffic;
    flight_feed_plan plan;
    flight_feed_quota saved;
    split_http http = {.fi_status = 429, .lol_status = 200, .retry_after_s = 120, .body = fixture_body};
    flight_feed_class class;

    flight_feed_init(&feed);
    class = flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic);
    assert(class == FLIGHT_FEED_HTTP_429);
    assert(flight_feed_not_before_ms(&feed, FLIGHT_PROV_ADSB_FI) == 120000);
    assert(flight_feed_requests_today(&feed, FLIGHT_PROV_ADSB_FI) == 1);
    class = flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic);
    assert(class == FLIGHT_FEED_OK);
    assert(strstr(plan.url, "api.adsb.lol"));
    assert(!strcmp(traffic.provider, "adsb.lol"));
    assert(!strcmp(flight_provider_credit_url(traffic.provider), "https://www.adsb.lol"));
    assert(flight_feed_requests_today(&feed, FLIGHT_PROV_ADSB_LOL) == 1);

    flight_feed_init(&feed);
    saved = (flight_feed_quota){
        .magic = FLIGHT_FEED_QUOTA_MAGIC, .version = FLIGHT_FEED_QUOTA_VERSION,
        .quota_day = (int32_t)(DEVICE_NOW / 86400),
        .requests = {0, FLIGHT_ADSB_LOL_DAILY_CAP}
    };
    flight_feed_import_quota(&feed, &saved, DEVICE_NOW, 0);
    http = (split_http){.fi_status = 429, .lol_status = 200, .retry_after_s = -1, .body = fixture_body};
    class = flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic);
    assert(class == FLIGHT_FEED_HTTP_429);
    assert(flight_feed_not_before_ms(&feed, FLIGHT_PROV_ADSB_FI) ==
           (int64_t)FLIGHT_FEED_RETRY_AFTER_DEFAULT_S * 1000);
    class = flight_feed_poll(&feed, 1000, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic);
    assert(class == FLIGHT_FEED_WAIT && http.lol_calls == 0 && http.fi_calls == 1);
    class = flight_feed_poll(&feed, 60000, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic);
    assert(class == FLIGHT_FEED_HTTP_429 && http.fi_calls == 2 && http.lol_calls == 0);

    flight_feed_init(&feed);
    flight_feed_import_quota(&feed, &saved, DEVICE_NOW, 0);
    http = (split_http){.fi_status = 503, .lol_status = 500, .retry_after_s = -1, .body = fixture_body};
    class = flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic);
    assert(class == FLIGHT_FEED_HTTP_5XX);
    assert(flight_feed_failures(&feed, FLIGHT_PROV_ADSB_FI) == 1);
    assert(flight_feed_not_before_ms(&feed, FLIGHT_PROV_ADSB_FI) == 8000);
    class = flight_feed_poll(&feed, 8000, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic);
    assert(class == FLIGHT_FEED_HTTP_5XX);
    assert(flight_feed_failures(&feed, FLIGHT_PROV_ADSB_FI) == 2);
    assert(flight_feed_not_before_ms(&feed, FLIGHT_PROV_ADSB_FI) == 8000 + 16000);
    assert(http.lol_calls == 0);

    flight_feed_init(&feed);
    flight_feed_import_quota(&feed, &saved, DEVICE_NOW, 0);
    http = (split_http){.fi_status = 200, .lol_status = 200, .timed_out = true, .retry_after_s = -1,
                        .body = fixture_body};
    class = flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic);
    assert(class == FLIGHT_FEED_TIMEOUT);
    assert(flight_feed_not_before_ms(&feed, FLIGHT_PROV_ADSB_FI) == 8000);
    http.timed_out = false;
    http.fi_status = 0;
    class = flight_feed_poll(&feed, 8000, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic);
    assert(class == FLIGHT_FEED_TRANSPORT);
    assert(flight_feed_failures(&feed, FLIGHT_PROV_ADSB_FI) == 2);
    assert(flight_feed_not_before_ms(&feed, FLIGHT_PROV_ADSB_FI) == 8000 + 16000);

    flight_feed_init(&feed);
    flight_feed_import_quota(&feed, &saved, DEVICE_NOW, 0);
    http = (split_http){.fi_status = 404, .lol_status = 200, .retry_after_s = -1, .body = fixture_body};
    class = flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic);
    assert(class == FLIGHT_FEED_HTTP_OTHER);
    assert(flight_feed_not_before_ms(&feed, FLIGHT_PROV_ADSB_FI) == 8000);
    assert(http.lol_calls == 0);

    flight_feed_init(&feed);
    flight_feed_import_quota(&feed, &saved, DEVICE_NOW, 0);
    traffic.count = 7;
    http = (split_http){.fi_status = 200, .lol_status = 200, .retry_after_s = -1, .body = "{"};
    class = flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic);
    assert(class == FLIGHT_FEED_PARSE);
    assert(traffic.count == 7);
    assert(flight_feed_not_before_ms(&feed, FLIGHT_PROV_ADSB_FI) == 8000);

    flight_feed_init(&feed);
    flight_feed_seed(&feed, 1);
    flight_feed_import_quota(&feed, &saved, DEVICE_NOW, 0);
    http = (split_http){.fi_status = 502, .lol_status = 200, .retry_after_s = -1, .body = fixture_body};
    class = flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic);
    assert(class == FLIGHT_FEED_HTTP_5XX);
    {
        int64_t when = flight_feed_not_before_ms(&feed, FLIGHT_PROV_ADSB_FI);
        assert(when >= 7200 && when <= 8800);
    }

    /* 499 already spent: the next fallback request is the 500th and the one after is refused. */
    flight_feed_init(&feed);
    saved.requests[FLIGHT_PROV_ADSB_LOL] = FLIGHT_ADSB_LOL_DAILY_CAP - 1;
    flight_feed_import_quota(&feed, &saved, DEVICE_NOW, 0);
    http = (split_http){.fi_status = 503, .lol_status = 200, .retry_after_s = -1, .body = fixture_body};
    class = flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic);
    assert(class == FLIGHT_FEED_HTTP_5XX && http.lol_calls == 0);
    class = flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic);
    assert(class == FLIGHT_FEED_OK && http.lol_calls == 1);
    assert(flight_feed_requests_today(&feed, FLIGHT_PROV_ADSB_LOL) == FLIGHT_ADSB_LOL_DAILY_CAP);
    class = flight_feed_poll(&feed, 4000, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic);
    assert(class == FLIGHT_FEED_WAIT && http.lol_calls == 1 && http.fi_calls == 1);

    flight_feed_export_quota(&feed, &saved);
    {
        flight_feed restored;
        flight_feed_init(&restored);
        flight_feed_import_quota(&restored, &saved, DEVICE_NOW, 0);
        assert(flight_feed_requests_today(&restored, FLIGHT_PROV_ADSB_LOL) == FLIGHT_ADSB_LOL_DAILY_CAP);
        flight_feed_import_quota(&restored, &saved, DEVICE_NOW + 86400, 0);
        assert(flight_feed_requests_today(&restored, FLIGHT_PROV_ADSB_LOL) == 0);
        http.lol_calls = 0;
        http.fi_calls = 0;
        class = flight_feed_poll(&restored, 0, DEVICE_NOW + 86400, HOME_LAT, HOME_LON, 25,
                                 split_get, &http, &plan, &traffic);
        assert(class == FLIGHT_FEED_HTTP_5XX);
        class = flight_feed_poll(&restored, 0, DEVICE_NOW + 86400, HOME_LAT, HOME_LON, 25,
                                 split_get, &http, &plan, &traffic);
        assert(class == FLIGHT_FEED_OK && http.lol_calls == 1);
        assert(flight_feed_requests_today(&restored, FLIGHT_PROV_ADSB_LOL) == 1);
    }

    /* Healthy primary is preferred again as soon as its backoff ends. */
    flight_feed_init(&feed);
    http = (split_http){.fi_status = 503, .lol_status = 200, .retry_after_s = -1, .body = fixture_body};
    assert(flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic) ==
           FLIGHT_FEED_HTTP_5XX);
    assert(flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic) ==
           FLIGHT_FEED_OK);
    assert(strstr(plan.url, "api.adsb.lol"));
    assert(flight_feed_poll(&feed, 4000, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic) ==
           FLIGHT_FEED_OK);
    assert(strstr(plan.url, "api.adsb.lol"));
    http.fi_status = 200;
    assert(flight_feed_poll(&feed, 8000, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic) ==
           FLIGHT_FEED_OK);
    assert(strstr(plan.url, "opendata.adsb.fi"));
    assert(flight_feed_poll(&feed, 12000, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic) ==
           FLIGHT_FEED_OK);
    assert(strstr(plan.url, "opendata.adsb.fi"));
    assert(http.lol_calls == 2);

    flight_feed_init(&feed);
    http = (split_http){.fi_status = 200, .lol_status = 200, .retry_after_s = -1, .body = fixture_body};
    assert(flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic) ==
           FLIGHT_FEED_OK);
    flight_feed_expedite(&feed);
    assert(flight_feed_poll(&feed, 500, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic) ==
           FLIGHT_FEED_WAIT);
    assert(flight_feed_poll(&feed, 1000, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic) ==
           FLIGHT_FEED_OK);
    assert(strstr(plan.url, "opendata.adsb.fi"));
}

static void test_retry_after_starts_at_completion(void)
{
    flight_feed feed;
    flight_traffic traffic;
    flight_feed_plan plan;
    flight_feed_quota saved;
    split_http http = {.fi_status = 429, .lol_status = 200, .retry_after_s = 10,
                       .elapsed_ms = 4000, .completed_unix_s = DEVICE_NOW + 4, .body = fixture_body};
    flight_feed_init(&feed);
    saved = (flight_feed_quota){
        .magic = FLIGHT_FEED_QUOTA_MAGIC, .version = FLIGHT_FEED_QUOTA_VERSION,
        .quota_day = (int32_t)(DEVICE_NOW / 86400),
        .requests = {0, FLIGHT_ADSB_LOL_DAILY_CAP}
    };
    assert(flight_feed_import_quota(&feed, &saved, DEVICE_NOW, 0) == FLIGHT_FEED_QUOTA_APPLIED);
    assert(flight_feed_poll(&feed, 1000, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic) ==
           FLIGHT_FEED_HTTP_429);
    /* 4 s of transport plus 10 s of Retry-After, measured from completion. */
    assert(flight_feed_not_before_ms(&feed, FLIGHT_PROV_ADSB_FI) == 1000 + 4000 + 10000);
    flight_feed_export_quota(&feed, &saved);
    assert(saved.cooldown_until_s[FLIGHT_PROV_ADSB_FI] == DEVICE_NOW + 4 + 10 + 1);
    assert(http.lol_calls == 0);
}

static void test_reboot_keeps_quota_and_cooldown(void)
{
    flight_feed_quota blob = {
        .magic = FLIGHT_FEED_QUOTA_MAGIC, .version = FLIGHT_FEED_QUOTA_VERSION,
        .quota_day = (int32_t)(DEVICE_NOW / 86400),
        .requests = {0, FLIGHT_ADSB_LOL_DAILY_CAP},
        .cooldown_until_s = {DEVICE_NOW + 120, 0}
    };
    flight_feed cold;
    flight_traffic traffic;
    flight_feed_plan plan;
    split_http http = {.fi_status = 200, .lol_status = 200, .retry_after_s = -1, .body = fixture_body};
    flight_feed_init(&cold);
    assert(flight_feed_import_quota(&cold, &blob, 0, 0) == FLIGHT_FEED_QUOTA_UNSYNCED);
    assert(flight_feed_requests_today(&cold, FLIGHT_PROV_ADSB_LOL) == 0);
    assert(flight_feed_not_before_ms(&cold, FLIGHT_PROV_ADSB_FI) == 0);
    assert(flight_feed_import_quota(&cold, &blob, DEVICE_NOW, 5000) == FLIGHT_FEED_QUOTA_APPLIED);
    assert(flight_feed_requests_today(&cold, FLIGHT_PROV_ADSB_LOL) == FLIGHT_ADSB_LOL_DAILY_CAP);
    assert(flight_feed_failures(&cold, FLIGHT_PROV_ADSB_FI) == 1);
    assert(flight_feed_not_before_ms(&cold, FLIGHT_PROV_ADSB_FI) == 5000 + 120000);
    /* A clock that falls back must not wipe the count just restored. */
    assert(flight_feed_import_quota(&cold, &blob, FLIGHT_FEED_MIN_TRUSTED_UTC - 1, 5000) ==
           FLIGHT_FEED_QUOTA_UNSYNCED);
    assert(flight_feed_requests_today(&cold, FLIGHT_PROV_ADSB_LOL) == FLIGHT_ADSB_LOL_DAILY_CAP);
    assert(flight_feed_poll(&cold, 5000, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic) ==
           FLIGHT_FEED_WAIT);
    assert(http.calls == 0);
}

static void test_fix_snapshot_interleaving(void)
{
    flight_feed_fix slot;
    flight_feed_fix captured;
    flight_feed_fix latest;
    flight_feed feed;
    flight_feed_plan plan;
    memset(&slot, 0, sizeof slot);
    flight_feed_fix_publish(&slot, 33448400, -112074000, 1, 25, true, true);
    flight_feed_fix_read(&slot, &captured);
    assert(captured.identity == 1);
    /* Relocation lands while a request captured the previous home is in flight. */
    flight_feed_fix_publish(&slot, 40639160, -73763940, 2, 50, true, true);
    flight_feed_fix_read(&slot, &latest);
    assert(latest.identity == 2);
    assert(!flight_feed_fix_same(&captured, &latest));
    assert(captured.lat_e6 != latest.lat_e6);
    assert(captured.generation != latest.generation);
    assert(captured.range_nm != latest.range_nm);
    flight_feed_init(&feed);
    flight_feed_begin(&feed, 0, DEVICE_NOW, captured.lat_e6 / 1e6, captured.lon_e6 / 1e6,
                      captured.range_nm, &plan);
    assert(strstr(plan.url, "33.44840"));
    assert(strstr(plan.url, "-112.07400"));
    assert(strstr(plan.url, "/dist/25"));
    assert(!strstr(plan.url, "40.63916"));
    /* Publishing the same home again does not mint a new identity. */
    flight_feed_fix_publish(&slot, 40639160, -73763940, 2, 50, true, true);
    assert(flight_feed_fix_same(&latest, &slot));
}

static void write_le32(unsigned char *dst, uint32_t value)
{
    dst[0] = (unsigned char)value;
    dst[1] = (unsigned char)(value >> 8);
    dst[2] = (unsigned char)(value >> 16);
    dst[3] = (unsigned char)(value >> 24);
}

static void test_response_retry_after_and_v1_blob(void)
{
    flight_http_headers headers;
    flight_feed feed;
    flight_traffic traffic;
    flight_feed_plan plan;
    flight_feed_quota decoded;
    flight_feed_quota sentinel;
    unsigned char v1[FLIGHT_FEED_QUOTA_V1_BYTES];
    unsigned char v2[FLIGHT_FEED_QUOTA_V2_BYTES];
    split_http http = {.fi_status = 429, .lol_status = 200, .retry_after_s = FLIGHT_HTTP_RETRY_AFTER_MAX_S,
                       .body = fixture_body};

    flight_http_headers_init(&headers);
    assert(headers.retry_after_s == -1);
    flight_http_headers_add(&headers, "Content-Type", 12, "application/json", 16);
    assert(headers.retry_after_s == -1);
    flight_http_headers_add(&headers, "Retry-After", 11, "86400", 5);
    assert(headers.retry_after_s == FLIGHT_HTTP_RETRY_AFTER_MAX_S);
    flight_http_headers_init(&headers);
    flight_http_headers_add(&headers, "retry-after", 11, "86401", 5);
    assert(headers.retry_after_s == -1);
    flight_http_headers_add(&headers, "RETRY-AFTER", 11, " 120\r", 5);
    assert(headers.retry_after_s == 120);

    flight_feed_init(&feed);
    assert(flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic) ==
           FLIGHT_FEED_HTTP_429);
    assert(flight_feed_not_before_ms(&feed, FLIGHT_PROV_ADSB_FI) ==
           (int64_t)FLIGHT_HTTP_RETRY_AFTER_MAX_S * 1000);
    flight_feed_init(&feed);
    http.retry_after_s = FLIGHT_HTTP_RETRY_AFTER_MAX_S + 1;
    http.fi_calls = 0;
    assert(flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic) ==
           FLIGHT_FEED_HTTP_429);
    assert(flight_feed_not_before_ms(&feed, FLIGHT_PROV_ADSB_FI) ==
           (int64_t)FLIGHT_HTTP_RETRY_AFTER_MAX_S * 1000);

    memset(v1, 0x5a, sizeof v1);
    write_le32(v1, FLIGHT_FEED_QUOTA_MAGIC);
    write_le32(v1 + 4, 1);
    write_le32(v1 + 8, (uint32_t)(DEVICE_NOW / 86400));
    write_le32(v1 + 12, 0);
    write_le32(v1 + 16, FLIGHT_ADSB_LOL_DAILY_CAP);
    sentinel.magic = 1;
    assert(!flight_feed_quota_decode(v1, sizeof v1 - 1, &sentinel));
    assert(sentinel.magic == 1);
    write_le32(v1 + 4, 2);
    assert(!flight_feed_quota_decode(v1, sizeof v1, &sentinel));
    assert(sentinel.magic == 1);
    write_le32(v1 + 4, 1);
    assert(flight_feed_quota_decode(v1, sizeof v1, &decoded));
    assert(decoded.version == 1);
    assert(decoded.requests[FLIGHT_PROV_ADSB_LOL] == FLIGHT_ADSB_LOL_DAILY_CAP);
    assert(decoded.cooldown_until_s[FLIGHT_PROV_ADSB_FI] == 0);
    flight_feed_init(&feed);
    assert(flight_feed_import_quota(&feed, &decoded, DEVICE_NOW, 0) == FLIGHT_FEED_QUOTA_APPLIED);
    assert(flight_feed_requests_today(&feed, FLIGHT_PROV_ADSB_LOL) == FLIGHT_ADSB_LOL_DAILY_CAP);
    http.fi_calls = 0;
    http.lol_calls = 0;
    http.fi_status = 503;
    http.retry_after_s = -1;
    assert(flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic) ==
           FLIGHT_FEED_HTTP_5XX);
    assert(flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic) ==
           FLIGHT_FEED_WAIT);
    assert(http.lol_calls == 0);

    memset(v2, 0, sizeof v2);
    write_le32(v2, FLIGHT_FEED_QUOTA_MAGIC);
    write_le32(v2 + 4, 1);
    assert(!flight_feed_quota_decode(v2, sizeof v2, &sentinel));
    write_le32(v2 + 4, FLIGHT_FEED_QUOTA_VERSION);
    write_le32(v2 + 8, (uint32_t)(DEVICE_NOW / 86400));
    write_le32(v2 + 16, 7);
    assert(flight_feed_quota_decode(v2, sizeof v2, &decoded));
    assert(decoded.version == FLIGHT_FEED_QUOTA_VERSION);
    assert(decoded.requests[FLIGHT_PROV_ADSB_LOL] == 7);
    assert(decoded.cooldown_until_s[FLIGHT_PROV_ADSB_FI] == 0);
}

typedef struct {
    flight_feed_quota saved;
    int commits;
    bool fail;
    bool have;
} durable_store;

static bool durable_commit(const flight_feed_quota *blob, void *context)
{
    durable_store *store = context;
    store->commits++;
    if (store->fail) return false;
    store->saved = *blob;
    store->have = true;
    return true;
}

static void test_same_second_fetch_is_current(void)
{
    flight_feed feed;
    flight_traffic traffic;
    flight_feed_plan plan;
    split_http http = {.fi_status = 200, .lol_status = 200, .retry_after_s = -1,
                       .elapsed_ms = 100, .completed_unix_s = DEVICE_NOW, .body = fixture_body};
    flight_feed_init(&feed);
    assert(flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic) ==
           FLIGHT_FEED_OK);
    assert(traffic.fetched_at == DEVICE_NOW);
    assert(flight_traffic_status(&traffic, DEVICE_NOW) == FLIGHT_CURRENT);
    /* Scheduling stays on the monotonic clock: 100 ms does not move the next 4 s slot. */
    assert(flight_feed_not_before_ms(&feed, FLIGHT_PROV_ADSB_FI) == FLIGHT_FEED_INTERVAL_MS);
}

static void test_metered_reserve_and_commit_faults(void)
{
    flight_feed feed;
    flight_feed cold;
    flight_traffic traffic;
    flight_feed_plan plan;
    flight_feed_quota blob;
    durable_store store = {.fail = true};
    split_http http = {.fi_status = 429, .lol_status = 200, .retry_after_s = 30,
                       .completed_unix_s = DEVICE_NOW, .body = fixture_body};
    flight_feed_init(&feed);
    assert(flight_feed_poll_committed(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http,
                                      durable_commit, &store, &plan, &traffic) == FLIGHT_FEED_HTTP_429);
    assert(http.calls == 1);
    assert(!store.have);
    assert(feed.durable_pending);
    /* Cooldown is not durable yet, so another provider must not be contacted. */
    assert(flight_feed_poll_committed(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http,
                                      durable_commit, &store, &plan, &traffic) == FLIGHT_FEED_COMMIT_FAILED);
    assert(http.calls == 1 && http.lol_calls == 0);
    store.fail = false;
    assert(flight_feed_poll_committed(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http,
                                      durable_commit, &store, &plan, &traffic) == FLIGHT_FEED_OK);
    assert(http.lol_calls == 1);
    assert(store.have);
    assert(store.saved.requests[FLIGHT_PROV_ADSB_LOL] == 1);
    assert(store.saved.cooldown_until_s[FLIGHT_PROV_ADSB_FI] > DEVICE_NOW);

    /* NVS rejects the reservation: the fallback request is not sent and the count is unchanged. */
    flight_feed_init(&feed);
    store = (durable_store){.fail = true};
    http.calls = 0;
    http.lol_calls = 0;
    http.fi_calls = 0;
    blob = (flight_feed_quota){
        .magic = FLIGHT_FEED_QUOTA_MAGIC, .version = FLIGHT_FEED_QUOTA_VERSION,
        .quota_day = (int32_t)(DEVICE_NOW / 86400),
        .cooldown_until_s = {DEVICE_NOW + 60, 0}
    };
    assert(flight_feed_import_quota(&feed, &blob, DEVICE_NOW, 0) == FLIGHT_FEED_QUOTA_APPLIED);
    assert(flight_feed_poll_committed(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http,
                                      durable_commit, &store, &plan, &traffic) == FLIGHT_FEED_COMMIT_FAILED);
    assert(http.calls == 0);
    assert(flight_feed_requests_today(&feed, FLIGHT_PROV_ADSB_LOL) == 0);

    /* Commit lands, then the device resets before HTTP. The saved count is already consumed. */
    flight_feed_init(&feed);
    assert(flight_feed_import_quota(&feed, &blob, DEVICE_NOW, 0) == FLIGHT_FEED_QUOTA_APPLIED);
    flight_feed_begin(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, &plan);
    assert(plan.action == FLIGHT_FEED_PLAN_FETCH);
    assert(plan.provider == FLIGHT_PROV_ADSB_LOL);
    assert(flight_feed_reserve_metered(&feed, &plan, &blob));
    assert(blob.requests[FLIGHT_PROV_ADSB_LOL] == 1);
    flight_feed_init(&cold);
    assert(flight_feed_import_quota(&cold, &blob, DEVICE_NOW, 0) == FLIGHT_FEED_QUOTA_APPLIED);
    assert(flight_feed_requests_today(&cold, FLIGHT_PROV_ADSB_LOL) == 1);
    assert(http.calls == 0);
}

static void test_provider_retry_deadlines(void)
{
    flight_feed feed;
    flight_feed_plan plan;
    durable_store store = {0};
    flight_feed_quota saved = {
        .magic = FLIGHT_FEED_QUOTA_MAGIC, .version = FLIGHT_FEED_QUOTA_VERSION,
        .quota_day = (int32_t)(DEVICE_NOW / 86400),
        .cooldown_until_s = {DEVICE_NOW + 300, 0}
    };
    /* 250 ms to reserve the fallback request, then a 100 ms exchange. */
    split_http http = {.lol_status = 429, .retry_after_s = 60, .elapsed_ms = 100,
                       .completed_unix_s = DEVICE_NOW, .completed_mono_ms = 350};
    flight_feed_init(&feed);
    assert(flight_feed_import_quota(&feed, &saved, DEVICE_NOW, 0) == FLIGHT_FEED_QUOTA_APPLIED);
    assert(flight_feed_poll_committed(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http,
                                      durable_commit, &store, &plan, NULL) == FLIGHT_FEED_HTTP_429);
    assert(http.lol_calls == 1 && store.commits == 2);
    assert(flight_feed_not_before_ms(&feed, FLIGHT_PROV_ADSB_LOL) == 60350);
    flight_feed_begin(&feed, 60349, DEVICE_NOW + 60, HOME_LAT, HOME_LON, 25, &plan);
    assert(plan.action == FLIGHT_FEED_PLAN_WAIT);
    flight_feed_begin(&feed, 60350, DEVICE_NOW + 60, HOME_LAT, HOME_LON, 25, &plan);
    assert(plan.action == FLIGHT_FEED_PLAN_FETCH && plan.provider == FLIGHT_PROV_ADSB_LOL);

    /* A 503 delay floors local backoff even when jitter is enabled. */
    flight_feed_init(&feed);
    flight_feed_seed(&feed, 1);
    http = (split_http){.fi_status = 503, .retry_after_s = 60, .elapsed_ms = 100,
                        .completed_unix_s = DEVICE_NOW};
    assert(flight_feed_poll_committed(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http,
                                      durable_commit, &store, &plan, NULL) == FLIGHT_FEED_HTTP_5XX);
    assert(flight_feed_not_before_ms(&feed, FLIGHT_PROV_ADSB_FI) == 60100);
    assert(store.saved.cooldown_until_s[FLIGHT_PROV_ADSB_FI] == DEVICE_NOW + 61);
    /* Completion at UTC S + 999 ms is stored as S. Reboot at S + 2 s.
       At least 58999 ms of the 60 s cooldown must remain. */
    flight_feed_init(&feed);
    assert(flight_feed_import_quota(&feed, &store.saved, DEVICE_NOW + 2, 0) == FLIGHT_FEED_QUOTA_APPLIED);
    assert(flight_feed_not_before_ms(&feed, FLIGHT_PROV_ADSB_FI) == 59000);
    assert(flight_feed_import_quota(&feed, &store.saved, DEVICE_NOW + 60, 0) == FLIGHT_FEED_QUOTA_APPLIED);
    assert(flight_feed_not_before_ms(&feed, FLIGHT_PROV_ADSB_FI) == 1000);
    assert(flight_feed_import_quota(&feed, &store.saved, DEVICE_NOW + 61, 0) == FLIGHT_FEED_QUOTA_APPLIED);
    assert(flight_feed_not_before_ms(&feed, FLIGHT_PROV_ADSB_FI) == 0);
    flight_feed_init(&feed);
    http.retry_after_s = 1;
    assert(flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http,
                            &plan, NULL) == FLIGHT_FEED_HTTP_5XX);
    assert(flight_feed_not_before_ms(&feed, FLIGHT_PROV_ADSB_FI) == 8100);
}

static void test_tenths_selection_uses_whole_nm_query(void)
{
    flight_feed feed;
    flight_feed_plan plan;
    flight_feed_fix captured;
    flight_feed_fix latest;
    char url_radius[16];
    memset(&captured, 0, sizeof captured);
    /* 500 is 50.0 NM on the tenths branch. Identity keeps 500. */
    flight_feed_fix_publish(&captured, 33448400, -112074000, 3, 500, true, true);
    captured.query_nm = flight_feed_query_radius_nm(100);
    assert(captured.range_nm == 500);
    assert(captured.query_nm == 100);
    assert(flight_feed_query_radius_nm(500) == 250);
    assert(flight_feed_query_radius_nm(855) == 250);
    assert(flight_feed_query_radius_nm(0) == 1);
    flight_feed_init(&feed);
    flight_feed_begin(&feed, 0, DEVICE_NOW, captured.lat_e6 / 1e6, captured.lon_e6 / 1e6,
                      captured.query_nm, &plan);
    snprintf(url_radius, sizeof url_radius, "/dist/%u", captured.query_nm);
    assert(strstr(plan.url, url_radius));
    assert(!strstr(plan.url, "/dist/500"));
    assert(!strstr(plan.url, "/dist/250"));
    flight_feed_fix_read(&captured, &latest);
    assert(latest.range_nm == 500);
    assert(flight_feed_fix_same(&captured, &latest));
}

static void test_empty_sky_is_success(void)
{
    flight_feed feed;
    flight_traffic traffic;
    flight_feed_plan plan;
    const char *empty = "{\"now\":1796911490001,\"ac\":[]}";
    split_http http = {.fi_status = 200, .lol_status = 200, .retry_after_s = -1, .body = empty};
    flight_feed_init(&feed);
    assert(flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http, &plan, &traffic) ==
           FLIGHT_FEED_OK);
    assert(traffic.count == 0);
    assert(flight_traffic_status(&traffic, DEVICE_NOW) == FLIGHT_CURRENT);
    assert(flight_feed_failures(&feed, FLIGHT_PROV_ADSB_FI) == 0);
}

static void test_replayed_snapshot(void)
{
    flight_traffic previous = {0}, next;
    for (int sec = 0; sec <= 180; sec += 4) {
        assert(flight_traffic_parse(&next, fixture_body, strlen(fixture_body),
                                    DEVICE_NOW + sec) == FLIGHT_PARSE_OK);
        strcpy(next.provider, "adsb.fi");
        assert(flight_traffic_accept_snapshot(&next, &previous));
        flight_traffic_expire(&next, DEVICE_NOW + sec, FLIGHT_POSITION_STALE_S);
        assert(next.fetched_at == DEVICE_NOW);
        if (!sec) assert(next.count);
        if (sec >= 60) assert(!next.count);
        previous = next;
    }
    next.fetched_at = DEVICE_NOW + 184;
    --next.provider_now_ms;
    assert(!flight_traffic_accept_snapshot(&next, &previous));
    assert(previous.fetched_at == DEVICE_NOW && !previous.count);
    next.provider_now_ms += 2;
    assert(flight_traffic_accept_snapshot(&next, &previous));
    assert(next.fetched_at == DEVICE_NOW + 184);
    --next.provider_now_ms;
    strcpy(next.provider, "adsb.lol");
    assert(flight_traffic_accept_snapshot(&next, &previous));
    assert(next.fetched_at == DEVICE_NOW + 184);
    strcpy(next.provider, "adsb.fi");
    next.provider_time_known = false;
    assert(flight_traffic_accept_snapshot(&next, &previous));
    assert(next.fetched_at == DEVICE_NOW + 184);

    /* A clock that steps back and keeps advancing while it remains behind the
       last accepted timestamp does not publish. Those bodies would refresh
       the receipt of a recorded stream. */
    next.provider_time_known = true;
    strcpy(next.provider, "adsb.fi");
    previous = (flight_traffic){0};
    assert(flight_traffic_parse(&previous, fixture_body, strlen(fixture_body), DEVICE_NOW) ==
           FLIGHT_PARSE_OK);
    strcpy(previous.provider, "adsb.fi");
    for (int step = 1; step <= 5; ++step) {
        next.provider_now_ms = previous.provider_now_ms - 20000 + step * 1000;
        next.fetched_at = DEVICE_NOW + 200 + step;
        next.provider_time_known = true;
        assert(next.provider_now_ms < previous.provider_now_ms);
        assert(!flight_traffic_accept_snapshot(&next, &previous));
        assert(previous.fetched_at == DEVICE_NOW);
    }
    next.provider_now_ms = previous.provider_now_ms;
    next.fetched_at = DEVICE_NOW + 300;
    assert(flight_traffic_accept_snapshot(&next, &previous));
    assert(next.fetched_at == DEVICE_NOW);
    next.provider_now_ms = previous.provider_now_ms + 1;
    next.fetched_at = DEVICE_NOW + 304;
    assert(flight_traffic_accept_snapshot(&next, &previous));
    assert(next.fetched_at == DEVICE_NOW + 304);
}

static void test_snapshot_clock_correction(void)
{
    flight_feed feed;
    flight_feed_plan plan;
    flight_traffic held, replay;
    split_http http = {.fi_status = 200, .lol_status = 200, .retry_after_s = -1,
                       .elapsed_ms = 100, .completed_unix_s = DEVICE_NOW, .body = fixture_body};
    flight_feed_init(&feed);
    assert(flight_feed_poll(&feed, 0, DEVICE_NOW, HOME_LAT, HOME_LON, 25, split_get, &http,
                            &plan, &held) == FLIGHT_FEED_OK);
    const flight_aircraft *a = find_hex(&held, "a1b2c3");
    assert(a);
    flight_traffic_sample_clock(&held, 26850);
    assert(flight_aircraft_alert_eligible(&held, a, DEVICE_NOW));
    flight_traffic_sample_clock(&held, 26851);
    assert(!flight_aircraft_alert_eligible(&held, a, DEVICE_NOW));
    assert(flight_aircraft_position_age_s(&held, a, DEVICE_NOW + 27) == 30.25);

    /* Exact replay after a clock step must retain the initial transport completion. */
    http.completed_unix_s = DEVICE_NOW + 1;
    assert(flight_feed_poll(&feed, 56000, DEVICE_NOW + 1, HOME_LAT, HOME_LON, 25, split_get,
                            &http, &plan, &replay) == FLIGHT_FEED_OK);
    assert(flight_traffic_accept_snapshot(&replay, &held));
    flight_traffic_sample_clock(&replay, 56850);
    flight_traffic_expire(&replay, DEVICE_NOW - 120, FLIGHT_POSITION_STALE_S);
    assert(find_hex(&replay, "a1b2c3"));
    flight_traffic_sample_clock(&replay, 56851);
    flight_traffic_expire(&replay, DEVICE_NOW - 120, FLIGHT_POSITION_STALE_S);
    assert(!find_hex(&replay, "a1b2c3"));
    flight_traffic_sample_clock(&replay, 120101);
    assert(flight_traffic_status(&replay, DEVICE_NOW + 1) == FLIGHT_STALE);
    flight_traffic_sample_clock(&replay, 1000);
    assert(flight_traffic_status(&replay, DEVICE_NOW + 1) == FLIGHT_STALE);
}

static void test_aircraft_details(void)
{
    flight_traffic t = {0};
    char text[384];
    const char sample[] =
        "{\"ac\":[{\"hex\":\"123abc\",\"lat\":33,\"lon\":-112,\"seen_pos\":3.5,"
        "\"gs\":129.9,\"track\":359.9,\"squawk\":\"7700\",\"emergency\":\"general\"},"
        "{\"hex\":\"456def\",\"lat\":33,\"lon\":-112,\"seen_pos\":1,\"gs\":-1,\"track\":400}]}";
    assert(flight_traffic_parse(&t, sample, strlen(sample), DEVICE_NOW) == FLIGHT_PARSE_OK);
    strcpy(t.provider, "adsb.fi");
    const flight_aircraft *a = find_hex(&t, "123abc");
    assert(flight_aircraft_detail(text, sizeof text, &t, a, DEVICE_NOW, false, true));
    assert(strstr(text, "STALE") && strstr(text, "adsb.fi (previous range)") &&
           strstr(text, "3.5 s") && strstr(text, "130 kt") && strstr(text, "000 deg") &&
           strstr(text, "7700") && strstr(text, "general") && strstr(text, "ICAO 123abc"));
    assert(!flight_aircraft_detail(text, 8, &t, a, DEVICE_NOW, false, false) && !text[0]);
    assert(!flight_aircraft_detail(text, sizeof text, &t, a, DEVICE_NOW + 57, false, false));
    assert(!text[0]);
    a = find_hex(&t, "456def");
    assert(flight_aircraft_detail(text, sizeof text, &t, a, DEVICE_NOW, false, false));
    assert(strstr(text, "speed Unknown") && strstr(text, "Track Unknown") && !strstr(text, "7700"));
}

static void test_position_age_precision(void)
{
    const char body[] = "{\"now\":1796911490,\"ac\":["
        "{\"hex\":\"abc123\",\"lat\":33.45,\"lon\":-112.07,\"seen_pos\":29.0004},"
        "{\"hex\":\"abc124\",\"lat\":33.45,\"lon\":-112.07,\"seen_pos\":29}]}";
    flight_traffic t;
    assert(flight_traffic_parse(&t, body, sizeof body - 1, DEVICE_NOW) == FLIGHT_PARSE_OK);
    assert(t.count == 2 && t.provider_time_known);
    const flight_aircraft *older = find_hex(&t, "abc123");
    const flight_aircraft *exact = find_hex(&t, "abc124");
    assert(older && exact && older->position_time_ms == exact->position_time_ms);
    assert(flight_aircraft_alert_eligible(&t, exact, DEVICE_NOW + 1));
    assert(!flight_aircraft_alert_eligible(&t, older, DEVICE_NOW + 1));
    flight_traffic_expire(&t, DEVICE_NOW + 31, FLIGHT_POSITION_STALE_S);
    assert(t.count == 1 && find_hex(&t, "abc124"));
}

static void test_selection_hex_case(void)
{
    flight_traffic traffic;
    flight_traffic_query query = {.fetched_at = DEVICE_NOW, .home_lat = HOME_LAT, .home_lon = HOME_LON};
    const char *ids[] = {"a0bcde", "A0BcDe", "A0BCDE", "a0bcdf", "A0BCDG"};
    char selected[7], json[128];
    for (size_t i = 0; i < sizeof ids / sizeof ids[0]; ++i) {
        int n = snprintf(json, sizeof json, "{\"ac\":[{\"hex\":\"%s\",\"lat\":33.45,"
                         "\"lon\":-112.07,\"seen_pos\":1}]}", ids[i]);
        assert(n > 0 && (size_t)n < sizeof json);
        flight_parse_result result = flight_traffic_parse_near(&traffic, json, (size_t)n, &query);
        if (i == 4) {
            assert(result == FLIGHT_PARSE_EMPTY && !traffic.count);
            continue;
        }
        assert(result == FLIGHT_PARSE_OK && traffic.count == 1);
        if (!i) memcpy(selected, traffic.aircraft[0].hex, sizeof selected);
        assert((find_hex(&traffic, selected) != NULL) == (i < 3));
    }
}

static void test_same_response_aircraft_identity(void)
{
    const char older[] = "{\"hex\":\"ABCDEF\",\"lat\":33.45,\"lon\":-112.07,\"seen_pos\":9}";
    const char fresh[] = "{\"hex\":\"aBcDeF\",\"lat\":33.50,\"lon\":-112.07,\"seen_pos\":1,\"flight\":\"AAA\"}";
    const char other[] = "{\"hex\":\"001abc\",\"lat\":33.46,\"lon\":-112.07,\"seen_pos\":2}";
    const char tied[] = "{\"hex\":\"abcdef\",\"lat\":33.51,\"lon\":-112.07,\"seen_pos\":1}";
    const char tied_metadata[] = "{\"hex\":\"ABcDEF\",\"lat\":33.50,\"lon\":-112.07,\"seen_pos\":1,\"flight\":\"ZZZ\"}";
    const char *order[][5] = {
        {older, other, fresh, tied, tied_metadata},
        {tied_metadata, other, tied, older, fresh},
    };
    const flight_traffic_query query = {.fetched_at = DEVICE_NOW, .home_lat = HOME_LAT, .home_lon = HOME_LON};
    flight_traffic traffic;
    char json[8192];
    for (size_t i = 0; i < sizeof order / sizeof order[0]; ++i) {
        int n = snprintf(json, sizeof json, "{\"ac\":[%s,%s,%s,%s,%s]}",
                         order[i][0], order[i][1], order[i][2], order[i][3], order[i][4]);
        assert(n > 0 && (size_t)n < sizeof json);
        assert(flight_traffic_parse(&traffic, json, (size_t)n, DEVICE_NOW) == FLIGHT_PARSE_OK);
        assert(traffic.count == 2 && !traffic.truncated);
        assert(!strcmp(traffic.aircraft[0].hex, "abcdef"));
        assert(!strcmp(traffic.aircraft[1].hex, "001abc"));
        assert(traffic.aircraft[0].latitude == 33.50 && traffic.aircraft[0].position_age_s == 1);
        assert(!strcmp(traffic.aircraft[0].callsign, "AAA"));
        assert(flight_traffic_parse_near(&traffic, json, (size_t)n, &query) == FLIGHT_PARSE_OK);
        assert(traffic.count == 2 && !traffic.truncated);
        assert(!strcmp(traffic.aircraft[0].hex, "001abc"));
        assert(!strcmp(traffic.aircraft[1].hex, "abcdef"));
        assert(traffic.aircraft[1].latitude == 33.50 && traffic.aircraft[1].position_age_s == 1);
        assert(!strcmp(traffic.aircraft[1].callsign, "AAA"));
    }

    /* Canonicalization must run before ranking and truncation even when
       the final duplicate moves a previously close aircraft out of range. */
    for (unsigned count = 63; count <= 64; ++count) {
        int n = snprintf(json, sizeof json, "{\"ac\":[%s", older);
        for (unsigned i = 0; i < count; ++i) {
            int added = snprintf(json + n, sizeof json - (size_t)n,
                                 ",{\"hex\":\"%06x\",\"lat\":33.46,\"lon\":-112.07,\"seen_pos\":2}", i);
            assert(added > 0 && (size_t)(n + added) < sizeof json);
            n += added;
        }
        int rest = snprintf(json + n, sizeof json - (size_t)n, ",%s]}", fresh);
        assert(rest > 0 && (size_t)(n + rest) < sizeof json);
        assert(flight_traffic_parse_near(&traffic, json, (size_t)(n + rest), &query) == FLIGHT_PARSE_OK);
        assert(traffic.count == 64 && traffic.truncated == (count == 64));
        const flight_aircraft *candidate = find_hex(&traffic, "abcdef");
        assert(count == 64 ? !candidate : candidate && candidate->position_age_s == 1);
        assert(flight_traffic_parse(&traffic, json, (size_t)(n + rest), DEVICE_NOW) == FLIGHT_PARSE_OK);
        assert(traffic.count == 64 && traffic.truncated == (count == 64));
        assert(!strcmp(traffic.aircraft[0].hex, "abcdef"));
        assert(traffic.aircraft[0].position_age_s == 1);
    }
}


/* The provider stub can supply all rows, truncate before the wanted ID, or
   return a raw old fix. Transport and cadence are the real feed implementation. */
static void dense_body(char *body, size_t capacity, bool from_provider, unsigned target_age)
{
    size_t n=(size_t)snprintf(body,capacity,"{\"ac\":[");
    for (unsigned i=0; i<FLIGHT_AIRCRAFT_LIMIT; ++i) {
        int used=snprintf(body+n,capacity-n,
                          "%s{\"hex\":\"%06x\",\"lat\":0,\"lon\":0.001,\"seen_pos\":1}",
                          i ? "," : "",i);
        assert(used>0 && (size_t)used<capacity-n);
        n+=(size_t)used;
    }
    int used=from_provider ?
        snprintf(body+n,capacity-n,",{\"hex\":\"abcdef\",\"lat\":0,\"lon\":0.0001,\"seen_pos\":55}"
                 ",{\"hex\":\"ABCDEF\",\"lat\":0,\"lon\":0.0667,\"seen_pos\":%u}]}",target_age) : snprintf(body+n,capacity-n,"]}");
    assert(used>0 && (size_t)used<capacity-n);
}

static flight_feed_class dense_poll(flight_feed *feed, int64_t ms, int64_t utc,
                                    const flight_feed_fix *req, split_http *http,
                                    flight_feed_plan *plan, flight_traffic *out)
{
#ifdef FLIGHT_DENSE_BASELINE
    return flight_feed_poll_committed(feed,ms,utc,req->lat_e6/1e6,req->lon_e6/1e6,
                                      req->query_nm,split_get,http,NULL,NULL,plan,out);
#else
    return flight_feed_poll_fix_committed(feed,ms,utc,req,split_get,http,NULL,NULL,plan,out);
#endif
}

#ifndef FLIGHT_DENSE_BASELINE
typedef struct {
    split_http *transport;
    flight_feed_fix *current;
} dense_stop_mid_request;

static int dense_stop_during_get(const flight_http_request *request, flight_http_response *response, void *ctx)
{
    dense_stop_mid_request *state=ctx;
    flight_feed_fix_set_follow_id(state->current,"");
    return split_get(request,response,state->transport);
}
#endif

static void test_dense_follow_retains_provider_target(void)
{
    const char *target="abcdef";
    char body[8192];
    flight_traffic out;
    flight_feed feed;
    flight_feed_plan plan;
    flight_feed_fix req={0};
    flight_feed_fix_publish(&req,0,0,1,10,true,true);
    req.query_nm=12;
    dense_body(body,sizeof body,true,1);
    split_http http={.body=body,.fi_status=200,.lol_status=200,.retry_after_s=-1};
    flight_feed_init(&feed);
    assert(dense_poll(&feed,0,DEVICE_NOW,&req,&http,&plan,&out)==FLIGHT_FEED_OK);
    assert(out.count==64 && out.truncated && !find_hex(&out,target));
    assert(find_hex(&out,"00003f") && http.calls==1);
    assert(!strcmp(strrchr(plan.url,'/'),"/12"));
#ifndef FLIGHT_DENSE_BASELINE
    flight_feed_fix home=req;
    flight_feed_fix_set_follow_id(&req,target);
    assert(!flight_feed_fix_same(&home,&req));
    flight_feed_fix pending=req;
    flight_feed_fix_publish(&req,0,0,1,10,true,true);
    req.query_nm=12;
    flight_feed_fix_set_follow_id(&req,target);
    assert(flight_feed_fix_same(&pending,&req) && !req.expedite);
#endif
    assert(dense_poll(&feed,3999,DEVICE_NOW+3,&req,&http,&plan,&out)==FLIGHT_FEED_WAIT);
    assert(http.calls==1);
    assert(dense_poll(&feed,4000,DEVICE_NOW+4,&req,&http,&plan,&out)==FLIGHT_FEED_OK);
    if (!find_hex(&out,target)) {
        fprintf(stderr,"DENSE RED: provider supplied a fresh 4 NM Follow target in a 12 NM reply; local nearest-64 dropped it\n");
        exit(42);
    }
    assert(out.count==64 && out.truncated && !find_hex(&out,"00003f"));
    assert(strcmp(out.aircraft[63].hex,target)==0 && out.aircraft[63].distance_nm>4);
    for (unsigned i=1;i<out.count;++i)
        assert(out.aircraft[i].distance_nm>=out.aircraft[i-1].distance_nm);
    dense_body(body,sizeof body,false,0); /* absent from the provider response */
    assert(dense_poll(&feed,8000,DEVICE_NOW+8,&req,&http,&plan,&out)==FLIGHT_FEED_OK);
    assert(out.count==64 && !find_hex(&out,target) && find_hex(&out,"00003f"));
    dense_body(body,sizeof body,true,45); /* too old to displace another row for Follow */
    assert(dense_poll(&feed,12000,DEVICE_NOW+12,&req,&http,&plan,&out)==FLIGHT_FEED_OK);
    assert(out.count==64 && !find_hex(&out,target));
#ifndef FLIGHT_DENSE_BASELINE
    flight_feed_fix in_flight=req;
    flight_feed_fix_set_follow_id(&req,""); /* explicit Stop, same geometric query */
    assert(!flight_feed_fix_same(&in_flight,&req) && !req.expedite);
#endif
    dense_body(body,sizeof body,true,1);
    assert(dense_poll(&feed,16000,DEVICE_NOW+16,&req,&http,&plan,&out)==FLIGHT_FEED_OK);
    assert(out.count==64 && !find_hex(&out,target) && find_hex(&out,"00003f"));
    assert(http.calls==5 && http.fi_calls==5 && http.lol_calls==0);
    assert(flight_feed_requests_today(&feed,FLIGHT_PROV_ADSB_FI)==5);
#ifndef FLIGHT_DENSE_BASELINE
    flight_feed_fix_set_follow_id(&req,target);
    flight_feed_fix captured=req;
    dense_stop_mid_request stop={.transport=&http,.current=&req};
    assert(flight_feed_poll_fix_committed(&feed,20000,DEVICE_NOW+20,&captured,
                                          dense_stop_during_get,&stop,NULL,NULL,&plan,&out)==FLIGHT_FEED_OK);
    assert(find_hex(&out,target) && captured.follow_id[0] && !req.follow_id[0]);
    assert(!flight_feed_fix_same(&captured,&req)); /* firmware must discard old result */
    assert(http.calls==6 && http.lol_calls==0);
#endif
    puts("Dense Follow: supplied 4 NM target retained, absent or old target not invented, cadence and Stop preserved");
}

int main(void)
{
    test_dense_follow_retains_provider_target();
    test_same_response_aircraft_identity();
    test_selection_hex_case();
    test_position_age_precision();
    assert(FLIGHT_AIRCRAFT_LIMIT == 64);
    test_aircraft_details();
    test_contract_fields();
    test_replayed_snapshot();
    test_nearest_and_stale();
    test_cadence_is_provider_poll();
    test_quota_backoff_failover();
    test_retry_after_starts_at_completion();
    test_reboot_keeps_quota_and_cooldown();
    test_fix_snapshot_interleaving();
    test_response_retry_after_and_v1_blob();
    test_same_second_fetch_is_current();
    test_snapshot_clock_correction();
    test_metered_reserve_and_commit_faults();
    test_provider_retry_deadlines();
    test_tenths_selection_uses_whole_nm_query();
    test_empty_sky_is_success();
    puts("Aircraft pipeline cadence, staleness, nearest-first, quota and squawk tests passed");
    return 0;
}
