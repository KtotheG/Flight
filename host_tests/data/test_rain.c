#include "flight_rain.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#define HOST "https://tilecache.rainviewer.com"
#define FRAME(t) "{\"time\":" #t ",\"path\":\"/v2/radar/" #t "\"}"
#define DOC(h, items) "{\"host\":\"" h "\",\"radar\":{\"past\":[" items "]}}"
#define PAST(items) DOC(HOST, items)
#define LATEST(json) flight_rain_latest((json), sizeof(json) - 1, 1800000000)
#define EXPECT HOST "/v2/radar/1800000000/256/7/127/0/2/1_1.png"

int main(void)
{
    const char mixed[] = "{\"version\":\"2.0\",\"generated\":1800000001,"
        "\"host\":\"" HOST "\",\"radar\":{\"past\":["
        FRAME(1800000001) "," FRAME(1799999999) "," FRAME(1799998200) "],"
        "\"nowcast\":[" FRAME(1800000000) "]}}\r\n";
    assert(LATEST(mixed) == 1799999999);
    assert(LATEST(PAST(FRAME(1800000000))) == 1800000000);
    assert(!LATEST(PAST(FRAME(1799998200))));
    assert(LATEST(PAST(FRAME(1799998201))) == 1799998201);
    assert(!LATEST(PAST(FRAME(1799998199))));
    assert(!LATEST(PAST(FRAME(1800000001))));
    assert(!LATEST(PAST("")));
    assert(!LATEST(PAST(FRAME(1800000000)) "null"));
    assert(!LATEST(PAST(FRAME(1800000000)) "\0"));
    assert(!LATEST(DOC(HOST ".invalid", FRAME(1800000000))));
    assert(!LATEST(DOC(HOST "\\u0000.invalid", FRAME(1800000000))));
    assert(!LATEST(PAST("{\"time\":1800000000,\"path\":\"/v2/radar/1799999999\"}")));
    assert(!LATEST(PAST("{\"time\":1800000000,\"path\":\"/v2/radar/1800000000/..\"}")));
    assert(!LATEST(PAST("{\"time\":1800000000,\"time\":1,\"path\":\"/v2/radar/1800000000\"}")));
    assert(!LATEST(PAST("{\"time\":\"1800000000\",\"path\":\"/v2/radar/1800000000\"}")));
    assert(!LATEST(PAST("{\"time\":1800000000.1,\"path\":\"/v2/radar/1800000000\"}")));
    assert(!LATEST(PAST("{\"time\":01800000000,\"path\":\"/v2/radar/1800000000\"}")));
    assert(!LATEST(PAST(FRAME(1800000000) ",null")));
    assert(!LATEST("{\"host\":\"" HOST "\",\"radar\":{\"past\":[],\"past\":[" FRAME(1800000000) "]}}"));
    assert(!LATEST("[[[[[[[[[0]]]]]]]]]"));
    assert(!flight_rain_latest(NULL, 1, 1));
    assert(!flight_rain_latest(mixed, 32769, 1));
    assert(!flight_rain_latest(mixed, sizeof mixed - 1, 0));
    for (size_t i = 0; i < sizeof mixed - 4; ++i)
        assert(!flight_rain_latest(mixed, i, 1800000000));

    const char *reason;
#define CHECK(json, code) do { \
    assert(flight_rain_inspect(json, sizeof(json) - 1, 1800000000, &reason) == LATEST(json)); \
    assert(!strcmp(reason, code)); \
} while (0)
    CHECK(mixed, "selected");
    CHECK(PAST(""), "empty");
    CHECK(PAST(FRAME(1800000001)), "future");
    CHECK(PAST(FRAME(1799998200)), "expired");
    CHECK(PAST(FRAME(1800000001) "," FRAME(1799998200)), "outside-window");
    CHECK(DOC(HOST ".invalid", FRAME(1800000000)), "host");
    CHECK(PAST(FRAME(1800000000) ",null"), "frame");
    CHECK(PAST("{\"time\":1800000000,\"path\":\"bad\"}"), "path");
    CHECK(PAST("") "null", "trailing");
    CHECK("{\"host\":\"" HOST "\"}", "past");
    CHECK("bad", "parse");
    CHECK("", "input");
#undef CHECK
    char frame[FLIGHT_RAIN_PATH], tile[160];
    const char token[] = PAST("{\"time\":1800000000,\"path\":\"/v2/radar/a0123456789_Z-\"}");
    assert(!LATEST(token));
    assert(flight_rain_frame(token, sizeof token - 1, 1800000000, &reason, frame) == 1800000000);
    assert(!strcmp(frame, "/v2/radar/a0123456789_Z-"));
    assert(flight_rain_frame_url(tile, sizeof tile, frame, 1800000000, 7, 10, 11));
    assert(!strcmp(tile, HOST "/v2/radar/a0123456789_Z-/256/7/10/11/2/1_1.png"));
    const char *invalid[] = {
        "/v2/radar/1799999999", "/v2/radar/1799999999-ab", "/v2/radar/a0123456789/",
        "/v2/radar/a0123456789?", "/v2/radar/a0123456789%", "/v2/radar/a0123456789.",
        "/v2/radar/../../a0123456789", "//example.net/0123456789abcd", "/v2/radar/123456789012",
        "/v2/radar/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
    };
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        assert(!flight_rain_frame_url(tile, sizeof tile, invalid[i], 1800000000, 7, 10, 11));
        assert(!tile[0]);
    }
    assert(!flight_rain_frame(mixed, sizeof mixed - 1, 1, &reason, frame) && !*frame);
    char url[sizeof EXPECT];
    assert(flight_rain_url(url, sizeof url, 1800000000, 7, 127, 0));
    assert(!strcmp(url, EXPECT));
    assert(!flight_rain_url(url, sizeof url - 1, 1800000000, 7, 127, 0) && !url[0]);
    assert(flight_rain_url(url, sizeof url, 1800000000, 0, 0, 0));
    assert(!flight_rain_url(url, sizeof url, 0, 0, 0, 0) && !url[0]);
    assert(!flight_rain_url(url, sizeof url, INT64_MAX, 0, 0, 0));
    assert(!flight_rain_url(url, sizeof url, 1, UINT_MAX, 0, 0));
    assert(!flight_rain_url(url, sizeof url, 1, 8, 0, 0));
    assert(!flight_rain_url(url, sizeof url, 1, 7, 128, 0));
    assert(!flight_rain_url(url, sizeof url, 1, 7, 0, 128));
    assert(!flight_rain_url(url, sizeof url, 1, 0, 0, 1));
    assert(!flight_rain_url(NULL, 10, 1, 0, 0, 0));
    assert(!flight_rain_url(url, 0, 1, 0, 0, 0));
    puts("PASS: radar observation selection, strict parsing, pinned tile URL and bounds");
    return 0;
}
