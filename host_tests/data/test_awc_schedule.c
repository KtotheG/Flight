/* Production AWC scheduling and parsers with simulated HTTPS and uptime. */
#include "flight_data.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WX_INTERVAL 300
typedef struct { double lat, lon; } core_geo_t;
typedef struct { int status, retry_after_s; bool timed_out; } flight_http_result;
static int64_t next_nearest, next_weather[FLIGHT_REPORT_TYPES];
static flight_weather reports[FLIGHT_REPORT_TYPES];
static char station[5], nearest[5];
static flight_report_type weather_type;
static const char *response;
static int status = 200, retry_after = -1;
static unsigned requests;
static int64_t completion;
#define esp_timer_get_time() (completion)
static int flight_https_exchange(const char *url, const char *payload, int timeout,
                                 char **body, size_t *length, flight_http_result *info)
{
    assert(strstr(url, "https://aviationweather.gov/") == url && !payload && timeout == 7000);
    ++requests;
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
    refresh_weather(309, 20299);
    assert(requests == 1);
    refresh_weather(310, 20300);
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
    puts("AWC reuse, station isolation and shared throttling passed");
}
