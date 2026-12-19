/* Home location entry: coordinate detection, address cleaning, URL encoding, provider
 * JSON parsing and the Nominatim -> Open-Meteo resolver with a scripted transport. */
#include "flight_geocode.h"

#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static flight_location_kind classify(const char *text, char *query)
{
    double lat = -999, lon = -999;
    flight_location_kind kind = flight_location_classify(text, &lat, &lon, query, FLIGHT_GEOCODE_QUERY_MAX);
    if (kind != FLIGHT_LOCATION_QUERY) assert(!query[0]);
    return kind;
}

static void expect_coords(const char *text, double lat, double lon)
{
    char query[FLIGHT_GEOCODE_QUERY_MAX];
    double a, b;
    assert(flight_location_classify(text, &a, &b, query, sizeof query) == FLIGHT_LOCATION_COORDS);
    assert(fabs(a - lat) < 1e-9 && fabs(b - lon) < 1e-9 && !query[0]);
}

static void expect_query(const char *text, const char *clean)
{
    char query[FLIGHT_GEOCODE_QUERY_MAX];
    assert(classify(text, query) == FLIGHT_LOCATION_QUERY);
    if (strcmp(query, clean) != 0) {
        fprintf(stderr, "classify(%s) -> [%s], want [%s]\n", text, query, clean);
        assert(0);
    }
}

static void expect_kind(const char *text, flight_location_kind kind)
{
    char query[FLIGHT_GEOCODE_QUERY_MAX];
    if (classify(text, query) != kind) {
        fprintf(stderr, "classify(%s) unexpected kind\n", text);
        assert(0);
    }
}

static void test_classify(void)
{
    expect_coords("32.2226, -110.9747", 32.2226, -110.9747);
    expect_coords("  -33.9;151.2 ", -33.9, 151.2);
    expect_coords("32.2 -110.9", 32.2, -110.9);
    expect_coords("-90,180", -90, 180);
    expect_coords("+45.5,\t-0.5\n", 45.5, -0.5);
    expect_query("123 Main St", "123 Main St");
    expect_query("  123   Main St,\tTucson, AZ 85701  ", "123 Main St, Tucson, AZ 85701");
    expect_query("1600 Pennsylvania Ave NW, Washington, DC", "1600 Pennsylvania Ave NW, Washington, DC");
    expect_query("85701", "85701");
    expect_query(" 85701-1234 ", "85701-1234");
    expect_query("Tucson, AZ", "Tucson, AZ");
    expect_query("Montr\xc3\xa9" "al, QC", "Montr\xc3\xa9" "al, QC");
    expect_query("O'Hare #2 (Terminal) & Co./Unit 4", "O'Hare #2 (Terminal) & Co./Unit 4");
    expect_query("hello", "hello");
    expect_query("32 Elm", "32 Elm");             /* a street number, not a latitude */
    expect_query("5 10th Ave", "5 10th Ave");
    /* Numeric-looking input that is not usable coordinates is rejected, never geocoded. */
    expect_kind("91, 0", FLIGHT_LOCATION_BAD_COORDS);
    expect_kind("10, 181", FLIGHT_LOCATION_BAD_COORDS);
    expect_kind("-90.0001, 0", FLIGHT_LOCATION_BAD_COORDS);
    expect_kind("1,2,3", FLIGHT_LOCATION_BAD_COORDS);
    expect_kind("32.2226,", FLIGHT_LOCATION_BAD_COORDS);
    expect_kind("12", FLIGHT_LOCATION_BAD_COORDS);
    expect_kind("-85701", FLIGHT_LOCATION_BAD_COORDS);
    expect_kind("1.5", FLIGHT_LOCATION_BAD_COORDS);
    expect_kind("--", FLIGHT_LOCATION_BAD_COORDS);
    expect_kind("nan,1", FLIGHT_LOCATION_BAD_COORDS);
    expect_kind("inf 2", FLIGHT_LOCATION_BAD_COORDS);
    expect_kind("0x10, 5", FLIGHT_LOCATION_BAD_COORDS);
    expect_kind("1e999, 5", FLIGHT_LOCATION_BAD_COORDS);
    /* Empty, too short, unsafe or malformed text. */
    expect_kind("", FLIGHT_LOCATION_INVALID);
    expect_kind(" \t ", FLIGHT_LOCATION_INVALID);
    expect_kind("a", FLIGHT_LOCATION_INVALID);
    expect_kind(",;", FLIGHT_LOCATION_BAD_COORDS);
    expect_kind("--- ...", FLIGHT_LOCATION_BAD_COORDS);
    expect_kind("#&", FLIGHT_LOCATION_INVALID);       /* no letter or digit */
    expect_kind("<script>", FLIGHT_LOCATION_INVALID);
    expect_kind("Main \"St\"", FLIGHT_LOCATION_INVALID);
    expect_kind("a\x01" "b", FLIGHT_LOCATION_INVALID);
    expect_kind("ab\x7f", FLIGHT_LOCATION_INVALID);
    expect_kind("\xff\xfe street", FLIGHT_LOCATION_INVALID);
    expect_kind("caf\xc3", FLIGHT_LOCATION_INVALID);         /* truncated UTF-8 */
    expect_kind("\xc0\xaf" "etc", FLIGHT_LOCATION_INVALID);  /* overlong */
    expect_kind("\xed\xa0\x80 x", FLIGHT_LOCATION_INVALID);  /* surrogate */

    char text[200], query[FLIGHT_GEOCODE_QUERY_MAX];
    memset(text, 'a', 95);
    text[95] = 0;
    assert(classify(text, query) == FLIGHT_LOCATION_QUERY && strlen(query) == 95);
    text[95] = 'a';
    text[96] = 0;
    assert(classify(text, query) == FLIGHT_LOCATION_INVALID);
    /* Whitespace collapse happens before the length limit. */
    memset(text, ' ', sizeof text);
    memcpy(text + 50, "Main St", 7);
    text[sizeof text - 1] = 0;
    expect_query(text, "Main St");
    double lat, lon;
    char small[FLIGHT_GEOCODE_QUERY_MAX - 1];
    assert(flight_location_classify("Main St", &lat, &lon, small, sizeof small) == FLIGHT_LOCATION_INVALID);
    assert(flight_location_classify(NULL, &lat, &lon, query, sizeof query) == FLIGHT_LOCATION_INVALID);
    assert(!flight_location_parse_coords("0x1p3, 5", &lat, &lon));
    assert(!flight_location_parse_coords(NULL, &lat, &lon));
    assert(flight_location_parse_coords("1e1, -5", &lat, &lon) && lat == 10 && lon == -5);
}

static void test_encoding(void)
{
    char out[FLIGHT_GEOCODE_URL_MAX];
    assert(flight_geocode_url_encode("123 Main St, Tucson, AZ", out, sizeof out) == strlen(out));
    assert(!strcmp(out, "123%20Main%20St%2C%20Tucson%2C%20AZ"));
    flight_geocode_url_encode("a&b=c#d?e/f+g;h'(i)", out, sizeof out);
    assert(!strcmp(out, "a%26b%3Dc%23d%3Fe%2Ff%2Bg%3Bh%27%28i%29"));
    flight_geocode_url_encode("-._~AZaz09", out, sizeof out);
    assert(!strcmp(out, "-._~AZaz09"));
    flight_geocode_url_encode("Montr\xc3\xa9" "al", out, sizeof out);
    assert(!strcmp(out, "Montr%C3%A9al"));
    /* Bounds: exact fit needs room for the NUL; overflow leaves an empty string. */
    assert(flight_geocode_url_encode("a b", out, 6) == 5 && !strcmp(out, "a%20b"));
    assert(flight_geocode_url_encode("a b", out, 5) == 0 && !out[0]);
    assert(flight_geocode_url_encode(",", out, 3) == 0 && !out[0]);
    assert(flight_geocode_url_encode("", out, sizeof out) == 0 && !out[0]);
    assert(flight_geocode_url_encode(NULL, out, sizeof out) == 0 && !out[0]);
    assert(flight_geocode_url_encode("a", NULL, 4) == 0);
    assert(flight_geocode_url_encode("a", out, 0) == 0);

    assert(flight_geocode_nominatim_url("85701", out, sizeof out));
    assert(!strcmp(out, "https://nominatim.openstreetmap.org/search?format=jsonv2&limit=1&q=85701"));
    assert(flight_geocode_open_meteo_url("Tucson, AZ", out, sizeof out));
    assert(!strcmp(out, "https://geocoding-api.open-meteo.com/v1/search?name=Tucson%2C%20AZ&count=1&format=json"));
    /* Longest accepted query fully escaped still fits the URL buffer. */
    char worst[FLIGHT_GEOCODE_QUERY_MAX];
    memset(worst, ',', sizeof worst - 1);
    worst[sizeof worst - 1] = 0;
    assert(flight_geocode_open_meteo_url(worst, out, sizeof out) && strlen(out) < sizeof out);
    assert(flight_geocode_nominatim_url(worst, out, sizeof out));
    char too_long[FLIGHT_GEOCODE_QUERY_MAX + 1];
    memset(too_long, 'a', sizeof too_long - 1);
    too_long[sizeof too_long - 1] = 0;
    assert(!flight_geocode_nominatim_url(too_long, out, sizeof out) && !out[0]);
    assert(!flight_geocode_nominatim_url("85701", out, 40) && !out[0]);
    assert(!flight_geocode_open_meteo_url("", out, sizeof out));
}

static flight_geocode_status nominatim(const char *json, flight_geocode_place *place)
{
    return flight_geocode_parse_nominatim(json, json ? strlen(json) : 0, place);
}

static flight_geocode_status meteo(const char *json, flight_geocode_place *place)
{
    return flight_geocode_parse_open_meteo(json, json ? strlen(json) : 0, place);
}

static void test_nominatim(void)
{
    flight_geocode_place p;
    assert(nominatim("[{\"place_id\":1,\"lat\":\"32.2217\",\"lon\":\"-110.9265\","
                     "\"display_name\":\"Tucson, Pima County, Arizona, United States\"}]", &p) == FLIGHT_GEOCODE_FOUND);
    assert(fabs(p.latitude - 32.2217) < 1e-9 && fabs(p.longitude + 110.9265) < 1e-9);
    assert(!strcmp(p.name, "Tucson, Pima County, Arizona, United States"));
    assert(nominatim(" [{\"lat\":32.5,\"lon\":-111}] \n", &p) == FLIGHT_GEOCODE_FOUND && p.latitude == 32.5 && !p.name[0]);
    assert(nominatim("[]", &p) == FLIGHT_GEOCODE_NOT_FOUND && p.latitude == 0 && !p.name[0]);
    assert(nominatim(" [ ] ", &p) == FLIGHT_GEOCODE_NOT_FOUND);
    const char *const bad[] = {
        "[{\"lat\":", "", "not json", "{\"error\":\"Unable to geocode\"}", "[] trailing", "[1]", "[\"x\"]",
        "[{\"lat\":\"91.0\",\"lon\":\"0\"}]", "[{\"lat\":\"0\",\"lon\":\"-181\"}]", "[{\"lat\":\"32.2\"}]",
        "[{\"lon\":\"-110\"}]", "[{\"lat\":\"abc\",\"lon\":\"1\"}]", "[{\"lat\":\"nan\",\"lon\":\"1\"}]",
        "[{\"lat\":\"1e999\",\"lon\":\"1\"}]", "[{\"lat\":\"\",\"lon\":\"1\"}]", "[{\"lat\":\"32.2 \",\"lon\":\"1\"}]",
        "[{\"lat\":true,\"lon\":1}]", "[{\"lat\":null,\"lon\":1}]", "[{\"lat\":\"0x20\",\"lon\":\"1\"}]",
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) {
        p.latitude = 7;
        if (nominatim(bad[i], &p) != FLIGHT_GEOCODE_BAD_RESPONSE) {
            fprintf(stderr, "nominatim accepted %s\n", bad[i]);
            assert(0);
        }
        assert(p.latitude == 0 && p.longitude == 0 && !p.name[0]);
    }
    assert(flight_geocode_parse_nominatim(NULL, 4, &p) == FLIGHT_GEOCODE_BAD_RESPONSE);
    assert(flight_geocode_parse_nominatim("[]", 2, NULL) == FLIGHT_GEOCODE_BAD_RESPONSE);
    /* Length-bounded: bytes after length are ignored. */
    assert(flight_geocode_parse_nominatim("[]garbage", 2, &p) == FLIGHT_GEOCODE_NOT_FOUND);

    /* A long label is cut at a UTF-8 boundary and stays NUL-terminated; control bytes become spaces. */
    char json[512] = "[{\"lat\":\"1\",\"lon\":\"2\",\"display_name\":\"";
    for (int i = 0; i < 48; ++i) strcat(json, "\xc3\xa9");
    strcat(json, "\\u0001end\"}]");
    assert(nominatim(json, &p) == FLIGHT_GEOCODE_FOUND);
    assert(strlen(p.name) < FLIGHT_GEOCODE_NAME_MAX && strlen(p.name) % 2 == 0);
    assert(nominatim("[{\"lat\":\"1\",\"lon\":\"2\",\"display_name\":\"a\\u0001b\"}]", &p) == FLIGHT_GEOCODE_FOUND &&
           !strcmp(p.name, "a b"));
}

static void test_open_meteo(void)
{
    flight_geocode_place p;
    assert(meteo("{\"results\":[{\"id\":5318313,\"name\":\"Tucson\",\"latitude\":32.22174,\"longitude\":-110.92648,"
                 "\"country_code\":\"US\",\"admin1\":\"Arizona\"}],\"generationtime_ms\":0.6}", &p) == FLIGHT_GEOCODE_FOUND);
    assert(fabs(p.latitude - 32.22174) < 1e-9 && fabs(p.longitude + 110.92648) < 1e-9);
    assert(!strcmp(p.name, "Tucson, Arizona, US"));
    assert(meteo("{\"results\":[{\"latitude\":-33.9,\"longitude\":151.2}]}", &p) == FLIGHT_GEOCODE_FOUND && !p.name[0]);
    assert(meteo("{\"generationtime_ms\":0.3}", &p) == FLIGHT_GEOCODE_NOT_FOUND);
    assert(meteo("{\"results\":[]}", &p) == FLIGHT_GEOCODE_NOT_FOUND);
    const char *const bad[] = {
        "{\"results\":[{\"latitude\":", "", "[]", "{\"results\":{}}", "{\"results\":[1]}",
        "{\"error\":true,\"reason\":\"Parameter count must be between 1 and 100.\"}",
        "{\"results\":[{\"latitude\":95,\"longitude\":0}]}", "{\"results\":[{\"latitude\":10}]}",
        "{\"results\":[{\"latitude\":10,\"longitude\":\"east\"}]}", "{\"results\":[]} x",
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) {
        if (meteo(bad[i], &p) != FLIGHT_GEOCODE_BAD_RESPONSE) {
            fprintf(stderr, "open-meteo accepted %s\n", bad[i]);
            assert(0);
        }
        assert(p.latitude == 0 && !p.name[0]);
    }
    assert(flight_geocode_parse_open_meteo(NULL, 0, &p) == FLIGHT_GEOCODE_BAD_RESPONSE);
}

/* Scripted transport: one reply per provider. */
typedef struct {
    int status;
    const char *body;
} reply;
typedef struct {
    reply nominatim, meteo;
    unsigned calls;
    char last_url[FLIGHT_GEOCODE_URL_MAX];
} script;

static int fake_fetch(const char *url, const char *user_agent, char **body, size_t *length, void *context)
{
    script *s = context;
    assert(!strcmp(user_agent, FLIGHT_GEOCODE_USER_AGENT));
    assert(*body == NULL);
    ++s->calls;
    snprintf(s->last_url, sizeof s->last_url, "%s", url);
    const reply *r = strstr(url, "nominatim.openstreetmap.org") ? &s->nominatim : &s->meteo;
    if (!strstr(url, "nominatim") && !strstr(url, "geocoding-api.open-meteo.com")) assert(0);
    if (r->body) {
        *length = strlen(r->body);
        *body = malloc(*length + 1);
        assert(*body);
        memcpy(*body, r->body, *length + 1);
    }
    return r->status;
}

static flight_geocode_status run(script *s, const char *query, flight_geocode_place *p)
{
    s->calls = 0;
    return flight_geocode_resolve(query, fake_fetch, s, p);
}

static void test_resolve(void)
{
    static const char found_n[] = "[{\"lat\":\"32.2217\",\"lon\":\"-110.9265\",\"display_name\":\"Tucson\"}]";
    static const char found_m[] = "{\"results\":[{\"name\":\"Tucson\",\"latitude\":32.25,\"longitude\":-110.9}]}";
    flight_geocode_place p;
    script s = {{200, found_n}, {200, found_m}, 0, ""};
    assert(run(&s, " 123  Main St, Tucson, AZ ", &p) == FLIGHT_GEOCODE_FOUND && s.calls == 1);
    assert(fabs(p.latitude - 32.2217) < 1e-9 && !strcmp(p.name, "Tucson"));
    assert(strstr(s.last_url, "q=123%20Main%20St%2C%20Tucson%2C%20AZ"));

    s.nominatim = (reply){200, "[]"};
    assert(run(&s, "85701", &p) == FLIGHT_GEOCODE_FOUND && s.calls == 2 && p.latitude == 32.25);
    assert(!strcmp(s.last_url, "https://geocoding-api.open-meteo.com/v1/search?name=85701&count=1&format=json"));

    s.meteo = (reply){200, "{\"generationtime_ms\":1}"};
    assert(run(&s, "Nowhere Land", &p) == FLIGHT_GEOCODE_NOT_FOUND && s.calls == 2 && p.latitude == 0);

    s.nominatim = (reply){0, NULL}; /* transport failure */
    assert(run(&s, "Nowhere Land", &p) == FLIGHT_GEOCODE_UNAVAILABLE && s.calls == 2);
    s.meteo = (reply){0, NULL};
    assert(run(&s, "Nowhere Land", &p) == FLIGHT_GEOCODE_UNAVAILABLE);
    s.nominatim = (reply){503, "busy"};
    s.meteo = (reply){200, found_m};
    assert(run(&s, "Tucson", &p) == FLIGHT_GEOCODE_FOUND && p.latitude == 32.25);
    s.nominatim = (reply){429, NULL};
    s.meteo = (reply){200, "{\"results\":[]}"};
    assert(run(&s, "Tucson", &p) == FLIGHT_GEOCODE_UNAVAILABLE);
    s.nominatim = (reply){200, "[{\"lat\":"};
    assert(run(&s, "Tucson", &p) == FLIGHT_GEOCODE_UNAVAILABLE);
    s.nominatim = (reply){200, "[{\"lat\":\"95\",\"lon\":\"1\"}]"};
    s.meteo = (reply){200, "{\"results\":[{\"latitude\":95,\"longitude\":1}]}"};
    assert(run(&s, "Tucson", &p) == FLIGHT_GEOCODE_UNAVAILABLE && p.latitude == 0);
    s.nominatim = (reply){200, NULL}; /* 200 without a body */
    s.meteo = (reply){500, "oops"};
    assert(run(&s, "Tucson", &p) == FLIGHT_GEOCODE_UNAVAILABLE);

    /* Coordinates and invalid text never reach the network. */
    assert(run(&s, "32.2, -110.9", &p) == FLIGHT_GEOCODE_BAD_RESPONSE && s.calls == 0);
    assert(run(&s, "<b>", &p) == FLIGHT_GEOCODE_BAD_RESPONSE && s.calls == 0);
    assert(run(&s, NULL, &p) == FLIGHT_GEOCODE_BAD_RESPONSE && s.calls == 0);
    assert(flight_geocode_resolve("Tucson", NULL, &s, &p) == FLIGHT_GEOCODE_BAD_RESPONSE);
    assert(flight_geocode_resolve("Tucson", fake_fetch, &s, NULL) == FLIGHT_GEOCODE_BAD_RESPONSE);
    /* Single-provider steps used by the firmware loop (one HTTPS request per pass). */
    s.nominatim = (reply){200, "[]"};
    s.meteo = (reply){200, found_m};
    s.calls = 0;
    assert(flight_geocode_ask(FLIGHT_GEOCODE_NOMINATIM, "Tucson", fake_fetch, &s, &p) == FLIGHT_GEOCODE_NOT_FOUND &&
           s.calls == 1 && strstr(s.last_url, "nominatim.openstreetmap.org"));
    assert(flight_geocode_ask(FLIGHT_GEOCODE_OPEN_METEO, "Tucson", fake_fetch, &s, &p) == FLIGHT_GEOCODE_FOUND &&
           s.calls == 2 && strstr(s.last_url, "geocoding-api.open-meteo.com") && p.latitude == 32.25);
    assert(flight_geocode_ask((flight_geocode_provider)7, "Tucson", fake_fetch, &s, &p) == FLIGHT_GEOCODE_BAD_RESPONSE &&
           s.calls == 2 && p.latitude == 0);
    assert(flight_geocode_ask(FLIGHT_GEOCODE_NOMINATIM, "1, 2", fake_fetch, &s, &p) == FLIGHT_GEOCODE_BAD_RESPONSE &&
           s.calls == 2);
    assert(flight_geocode_ask(FLIGHT_GEOCODE_NOMINATIM, "Tucson", NULL, &s, &p) == FLIGHT_GEOCODE_BAD_RESPONSE);
    assert(flight_geocode_ask(FLIGHT_GEOCODE_NOMINATIM, "Tucson", fake_fetch, &s, NULL) == FLIGHT_GEOCODE_BAD_RESPONSE);
    const flight_geocode_status all[] = {FLIGHT_GEOCODE_FOUND, FLIGHT_GEOCODE_NOT_FOUND, FLIGHT_GEOCODE_BAD_RESPONSE,
                                         FLIGHT_GEOCODE_UNAVAILABLE};
    for (size_t i = 0; i < 4; ++i)
        for (size_t j = 0; j < 4; ++j) {
            flight_geocode_status c = flight_geocode_combine(all[i], all[j]);
            if (i == 0 || j == 0) assert(c == FLIGHT_GEOCODE_FOUND);
            else if (i == 1 && j == 1) assert(c == FLIGHT_GEOCODE_NOT_FOUND);
            else assert(c == FLIGHT_GEOCODE_UNAVAILABLE);
        }
    for (int i = FLIGHT_GEOCODE_FOUND; i <= FLIGHT_GEOCODE_UNAVAILABLE; ++i)
        assert(strcmp(flight_geocode_status_name((flight_geocode_status)i), "unknown") != 0);
}

/* Responses captured from the live services on 2026-12-17 (see reviews/). */
static flight_geocode_status fixture(const char *name, bool nominatim_format, flight_geocode_place *p)
{
    char path[128];
    static char body[16384];
    snprintf(path, sizeof path, "host_tests/phone/fixtures/%s", name);
    FILE *file = fopen(path, "rb");
    assert(file);
    size_t n = fread(body, 1, sizeof body, file);
    assert(n > 0 && n < sizeof body && feof(file));
    fclose(file);
    return nominatim_format ? flight_geocode_parse_nominatim(body, n, p) : flight_geocode_parse_open_meteo(body, n, p);
}

static void test_live_fixtures(void)
{
    flight_geocode_place p;
    assert(fixture("nominatim_85701.json", true, &p) == FLIGHT_GEOCODE_FOUND);
    assert(fabs(p.latitude - 32.2220806) < 1e-7 && fabs(p.longitude + 110.9713721) < 1e-7);
    assert(strstr(p.name, "Tucson") && strstr(p.name, "Arizona"));
    assert(fixture("nominatim_empty.json", true, &p) == FLIGHT_GEOCODE_NOT_FOUND);
    assert(fixture("open_meteo_tucson.json", false, &p) == FLIGHT_GEOCODE_FOUND);
    assert(fabs(p.latitude - 32.22174) < 1e-9 && fabs(p.longitude + 110.92648) < 1e-9);
    assert(!strcmp(p.name, "Tucson, Arizona, US"));
    assert(fixture("open_meteo_empty.json", false, &p) == FLIGHT_GEOCODE_NOT_FOUND);
}

int main(void)
{
    test_classify();
    test_encoding();
    test_nominatim();
    test_open_meteo();
    test_resolve();
    test_live_fixtures();
    puts("home location classify, URL encoding, Nominatim/Open-Meteo parsing and resolver tests passed");
    return 0;
}
