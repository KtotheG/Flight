/* Production AWC scheduling and parsers with simulated HTTPS and uptime. */
#include "flight_data.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { double lat, lon; } core_geo_t;
typedef struct { int status, retry_after_s; bool timed_out; } flight_http_result;
static int64_t next_nearest, next_weather[FLIGHT_REPORT_TYPES];
static flight_weather reports[FLIGHT_REPORT_TYPES];
static char station[5], nearest[5];
static flight_report_type weather_type;
static const char *response;
static int status = 200, retry_after = -1;
static unsigned requests;
static char last_request[170];
static int64_t completion;
#define esp_timer_get_time() (completion)
static int flight_https_exchange(const char *url, const char *payload, int timeout,
                                 char **body, size_t *length, flight_http_result *info)
{
    assert(strstr(url, "https://aviationweather.gov/") == url && !payload && timeout == 7000);
    ++requests;
    snprintf(last_request, sizeof last_request, "%s", url);
    if (info) info->retry_after_s = retry_after;
    *length = strlen(response);
    *body = malloc(*length + 1);
    assert(*body);
    memcpy(*body, response, *length + 1);
    return status;
}
#define flight_https_text(u,p,b,l) flight_https_exchange(u,p,7000,b,l,NULL)
#define refresh_atis(...) abort()
#define refresh_surface(...) abort()
#include "awc.inc"

int main(void)
{
    const core_geo_t home = {40.6, -73.8};
    response = "[{\"icaoId\":\"KJFK\",\"lat\":40.6,\"lon\":-73.8,"
               "\"obsTime\":19999,\"rawOb\":\"KJFK fixture\"}]";
    assert(refresh_nearest(home, 10, 20000));
    assert(!refresh_nearest(home, 11, 20001));
    refresh_weather(10, 20000);
    printf("Startup AWC requests: %u\n", requests);
    fflush(stdout);
    assert(requests == 1 && !strcmp(reports[0].icao, "KJFK"));
    refresh_weather(609, 20599); /* 599 seconds: area METAR still reusable. */
    assert(requests == 1);
    refresh_weather(610, 20600); /* 600 seconds: fetch selected METAR. */
    assert(requests == 2);
    refresh_nearest(home, 910, 20900);
    strcpy(station, "KLGA");
    refresh_weather(910, 20900);
    assert(requests == 4); /* A different station still needs its own report. */
    station[0] = 0;
    status = 429;
    retry_after = 1800;
    completion = 1812750000;
    refresh_nearest(home, 1810, 21800);
    refresh_weather(1810, 21800);
    assert(requests == 5);
    weather_type = FLIGHT_TAF;
    refresh_weather(3612, 23602);
    assert(!refresh_nearest(home, 3612, 23602));
    assert(requests == 5);
    status = 204;
    refresh_weather(3613, 23603);
    assert(requests == 6);
    status = 429;
    retry_after = 1;
    completion = 3614000000;
    weather_type = FLIGHT_METAR;
    refresh_weather(3614, 23604);
    assert(requests == 7);
    refresh_nearest(home, 4513, 24503);
    assert(requests == 7);
    status = 204;
    refresh_nearest(home, 4514, 24504);
    assert(requests == 8 && !nearest[0]);
    status = 503;
    retry_after = 1200;
    completion = 4515250000LL;
    strcpy(station, "KJFK");
    refresh_weather(4515, 24505);
    assert(requests == 9 && reports[FLIGHT_METAR].refresh_failed);
    weather_type = FLIGHT_TAF;
    refresh_weather(5715, 25705);
    refresh_nearest(home, 5715, 25705);
    assert(requests == 9);
    status = 200;
    station[0] = 0;
    weather_type = FLIGHT_METAR;
    refresh_nearest(home, 5716, 20000);
    assert(requests == 10);
    refresh_weather(5717, 25400); /* Stale area report must not suppress a lookup. */
    assert(requests == 11);
    /* A late response must not roll the selected station back. */
    assert(reports[FLIGHT_METAR].reported_at == 19999);
    response = "[{\"icaoId\":\"KJFK\",\"obsTime\":19990,\"rawOb\":\"old\"}]";
    refresh_awc(FLIGHT_METAR, "KJFK", 6316, 25401); /* 599 seconds: no request. */
    assert(requests == 11);
    refresh_awc(FLIGHT_METAR, "KJFK", 6317, 25401); /* 600 seconds: request. */
    assert(requests == 12);
    assert(reports[FLIGHT_METAR].reported_at == 19999);
    assert(reports[FLIGHT_METAR].refresh_failed);
    response = "[{\"icaoId\":\"KJFK\",\"obsTime\":19999,\"rawOb\":\"corrected\"}]";
    refresh_awc(FLIGHT_METAR, "KJFK", 6917, 25402);
    assert(!strcmp(reports[FLIGHT_METAR].text, "corrected"));
    assert(!reports[FLIGHT_METAR].refresh_failed);
    response = "[{\"icaoId\":\"KLGA\",\"obsTime\":19900,\"rawOb\":\"other\"}]";
    refresh_awc(FLIGHT_METAR, "KLGA", 6977, 25403);
    assert(!strcmp(reports[FLIGHT_METAR].text, "other"));
    status = 204;
    refresh_awc(FLIGHT_METAR, "KLGA", 7576, 25404);
    assert(!strcmp(reports[FLIGHT_METAR].text, "other"));
    refresh_awc(FLIGHT_METAR, "KLGA", 7577, 25404);
    assert(!reports[FLIGHT_METAR].text[0]);
    status = 200;
    response = "[{\"icaoId\":\"KJFK\",\"issueTime\":\"2026-12-06T23:33:00Z\","
               "\"rawTAF\":\"latest\",\"validTimeTo\":1796709600}]";
    refresh_awc(FLIGHT_TAF, "KJFK", 7700, 1796601600);
    response = "[{\"icaoId\":\"KJFK\",\"issueTime\":\"2026-12-06T22:33:00Z\","
               "\"rawTAF\":\"earlier\",\"validTimeTo\":1796709600}]";
    unsigned taf_before = requests;
    refresh_awc(FLIGHT_TAF, "KJFK", 7999, 1796602000);
    assert(requests == taf_before); /* TAF remains five minutes. */
    refresh_awc(FLIGHT_TAF, "KJFK", 8000, 1796602000);
    assert(requests == taf_before + 1);
    assert(!strcmp(reports[FLIGHT_TAF].text, "latest"));
    assert(reports[FLIGHT_TAF].refresh_failed);
    assert(reports[FLIGHT_TAF].fetched_at == 1796601600);
    /* Recover when the cached issue time lies ahead of a corrected clock. */
    refresh_awc(FLIGHT_TAF, "KJFK", 8300, 1796598000);
    assert(!strcmp(reports[FLIGHT_TAF].text, "earlier"));
    assert(!reports[FLIGHT_TAF].refresh_failed);

    /* A new airport must not inherit the previous airport's 10-minute
       refresh interval. Switching repeatedly still honors minimum pacing. */
    weather_type = FLIGHT_METAR;
    strcpy(station, "KJFK");
    response = "[{\"icaoId\":\"KJFK\",\"obsTime\":26900,\"rawOb\":\"first airport\"}]";
    unsigned before = requests;
    refresh_weather(9000, 27000);
    assert(requests == before + 1 && strstr(last_request, "ids=KJFK"));
    strcpy(station, "KPHX");
    response = "[{\"icaoId\":\"KPHX\",\"obsTime\":26900,\"rawOb\":\"new airport\"}]";
    refresh_weather(9059, 27059);
    assert(requests == before + 1);
    refresh_weather(9060, 27060);
    assert(requests == before + 2 && strstr(last_request, "ids=KPHX"));
    assert(flight_weather_status(&reports[FLIGHT_METAR], "KPHX", FLIGHT_METAR, 27060) == FLIGHT_CURRENT);
    strcpy(station, "KSEA");
    refresh_weather(9061, 27061);
    assert(requests == before + 2);
    strcpy(station, "KPHX");
    refresh_weather(9200, 27200);
    assert(requests == before + 2); /* Same airport keeps normal cadence. */
    strcpy(station, "KSEA");
    status = 429;
    retry_after = 1800;
    completion = 9201250000LL;
    refresh_weather(9201, 27201);
    assert(requests == before + 3 && strstr(last_request, "ids=KSEA"));
    strcpy(station, "KLGA");
    weather_type = FLIGHT_TAF;
    status = 204;
    refresh_weather(11001, 29001);
    assert(requests == before + 3);
    refresh_weather(11002, 29002);
    assert(requests == before + 4 && strstr(last_request, "/taf?ids=KLGA"));
    puts("AWC reuse, station isolation, throttling and report ordering passed");
}
