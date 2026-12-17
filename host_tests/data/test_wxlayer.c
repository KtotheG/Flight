#include "flight_wxlayer.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

/* Tucson area home (KTUS). */
static flight_map tucson(unsigned radius)
{
    flight_map m;
    if (!flight_map_init(&m, 32116100, -110941000, radius)) { fprintf(stderr, "init failed\n"); exit(2); }
    return m;
}

static char *slurp(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1);
    if (fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(b); return NULL; }
    fclose(f);
    b[n] = 0;
    *len = (size_t)n;
    return b;
}

int main(int argc, char **argv)
{
    flight_map m = tucson(250);
    double lat[FLIGHT_WX_GRID_POINTS], lon[FLIGHT_WX_GRID_POINTS];
    size_t n = 0;
    CHECK(flight_wx_grid_points(&m, lat, lon, FLIGHT_WX_GRID_POINTS, &n) && n == FLIGHT_WX_GRID_POINTS);
    /* Round trip through the shared projection. */
    for (size_t i = 0; i < n; ++i) {
        float e, no;
        double la, lo;
        CHECK(flight_map_project(&m, lat[i], lon[i], &e, &no));
        CHECK(flight_map_unproject(&m, e, no, &la, &lo));
        CHECK(fabs(la - lat[i]) < 1e-6 && fabs(lo - lon[i]) < 1e-6);
    }
    /* Grid covers the viewport plus margin: corners beyond +-aspect / +-1. */
    float e, no;
    flight_map_project(&m, lat[0], lon[0], &e, &no);
    CHECK(e < -3.0f && no > 2.9f);
    flight_map_project(&m, lat[n - 1], lon[n - 1], &e, &no);
    CHECK(e > 3.0f && no < -2.9f);
    char url[4096];
    CHECK(flight_wx_grid_url(&m, url, sizeof url));
    CHECK(!strncmp(url, "https://api.open-meteo.com/v1/forecast?latitude=", 48));
    CHECK(strstr(url, "wind_speed_unit=kn") && strstr(url, "temperature_unit=fahrenheit"));
    CHECK(!flight_wx_grid_url(&m, url, 40));
    CHECK(flight_wx_metar_url(&m, url, sizeof url));
    CHECK(!strncmp(url, "https://aviationweather.gov/api/data/metar?bbox=", 48));
    printf("metar url: %s\n", url);

    if (argc > 2) {
        size_t len = 0;
        char *body = slurp(argv[1], &len);
        CHECK(body);
        flight_wx_grid g;
        CHECK(body && flight_wx_parse_grid(&m, body, len, 1797495000, &g));
        if (body && g.cell_count == FLIGHT_WX_GRID_POINTS) {
            unsigned valid = 0;
            for (size_t i = 0; i < g.cell_count; ++i) valid += g.cells[i].temp_valid && g.cells[i].wind_valid;
            printf("grid cells=%zu temp+wind valid=%u first temp=%.1fF wind=%.1fkt from %.0f cloud=%.0f%%\n",
                   g.cell_count, valid, g.cells[0].temp_f, g.cells[0].wind_kt, g.cells[0].wind_from_deg,
                   g.cells[0].cloud_pct);
            CHECK(valid == FLIGHT_WX_GRID_POINTS);
        }
        free(body);
        body = slurp(argv[2], &len);
        CHECK(body);
        flight_wx_stations s;
        CHECK(body && flight_wx_parse_metar(&m, body, len, 1797495000, &s));
        printf("metar stations=%zu\n", s.count);
        for (size_t i = 0; i < s.count; ++i)
            printf("  %s cat=%d east=%.3f north=%.3f\n", s.airports[i].id, s.airports[i].category,
                   s.airports[i].east, s.airports[i].north);
        CHECK(s.count > 0);
        free(body);
    }

    /* Synthetic METAR cases. */
    flight_wx_stations s;
    const char *syn = "[{\"icaoId\":\"KTUS\",\"lat\":32.1161,\"lon\":-110.941,\"fltCat\":\"MVFR\",\"obsTime\":100},"
                      "{\"icaoId\":\"KTUS\",\"lat\":32.1161,\"lon\":-110.941,\"fltCat\":\"IFR\",\"obsTime\":50},"
                      "{\"icaoId\":\"KRYN\",\"lat\":32.1422,\"lon\":-111.1746,\"fltCat\":\"LIFR\"},"
                      "{\"icaoId\":\"KAVQ\",\"lat\":32.4096,\"lon\":-111.2184},"
                      "{\"icaoId\":\"KJFK\",\"lat\":40.64,\"lon\":-73.78,\"fltCat\":\"VFR\"},"
                      "{\"lat\":32.1,\"lon\":-110.9,\"fltCat\":\"VFR\"}]";
    CHECK(flight_wx_parse_metar(&m, syn, strlen(syn), 1, &s));
    CHECK(s.count == 3);
    for (size_t i = 0; i < s.count; ++i) {
        if (!strcmp(s.airports[i].id, "KTUS")) {
            CHECK(s.airports[i].category == FLIGHT_WX_CAT_MVFR); /* newest kept */
            CHECK(fabsf(s.airports[i].east) < 0.01f && fabsf(s.airports[i].north) < 0.01f);
        }
        if (!strcmp(s.airports[i].id, "KRYN")) CHECK(s.airports[i].category == FLIGHT_WX_CAT_LIFR);
        if (!strcmp(s.airports[i].id, "KAVQ")) CHECK(s.airports[i].category == FLIGHT_WX_CAT_UNKNOWN);
    }
    CHECK(flight_wx_parse_metar(&m, "", 0, 1, &s) && s.count == 0);
    const char *bad = "[{\"icaoId\":\"KTUS\"";
    CHECK(!flight_wx_parse_metar(&m, bad, strlen(bad), 1, &s));
    CHECK(!flight_wx_parse_metar(&m, "{\"a\":1}", 7, 1, &s));
    const char *nul = "[{\"icaoId\":\"KTUS\",\"lat\":32.1,\"lon\":-110.9}]";
    char withnul[80];
    memcpy(withnul, nul, strlen(nul));
    withnul[5] = 0;
    CHECK(!flight_wx_parse_metar(&m, withnul, strlen(nul), 1, &s));

    /* Grid rejects wrong counts and malformed bodies. */
    flight_wx_grid g;
    CHECK(!flight_wx_parse_grid(&m, "[]", 2, 1, &g));
    CHECK(!flight_wx_parse_grid(&m, "x", 1, 1, &g));
    static char grid[65536];
    size_t used = 0;
    used += (size_t)sprintf(grid + used, "[");
    for (int i = 0; i < FLIGHT_WX_GRID_POINTS; ++i)
        used += (size_t)sprintf(grid + used, "%s{\"current\":{\"temperature_2m\":%d,\"wind_speed_10m\":%d,"
                                "\"wind_direction_10m\":360,\"cloud_cover\":%d,\"precipitation\":0.5}}",
                                i ? "," : "", 50 + i, i, i * 4);
    used += (size_t)sprintf(grid + used, "]");
    CHECK(flight_wx_parse_grid(&m, grid, used, 77, &g));
    CHECK(g.cell_count == FLIGHT_WX_GRID_POINTS && g.fetched == 77);
    CHECK(g.cells[3].temp_f == 53 && g.cells[3].wind_kt == 3 && g.cells[3].wind_from_deg == 0);
    CHECK(g.cells[3].cloud_pct == 12 && g.cells[3].precip_valid);
    /* Greptile review follow-ups: HTTP 204 arrives as (NULL, 0); polar margins clip. */
    s.count = 5;
    CHECK(flight_wx_parse_metar(&m, NULL, 0, 1, &s) && s.count == 0);
    {
        flight_map polar;
        char url[4096];
        CHECK(flight_map_init(&polar, 84000000, 0, 250));
        CHECK(flight_wx_grid_url(&polar, url, sizeof url));
        CHECK(flight_wx_metar_url(&polar, url, sizeof url));
        CHECK(flight_map_init(&polar, -84000000, 0, 250));
        CHECK(flight_wx_grid_url(&polar, url, sizeof url));
        CHECK(flight_wx_metar_url(&polar, url, sizeof url));
    }
    /* Reports older than two hours are dropped; newer ones are kept. */
    {
        const int64_t now = 1800000000;
        char body[256];
        snprintf(body, sizeof body, "[{\"icaoId\":\"KTUS\",\"lat\":32.1161,\"lon\":-110.941,\"fltCat\":\"VFR\",\"obsTime\":%lld}]" ,
                 (long long)(now - 3 * 3600));
        CHECK(flight_wx_parse_metar(&m, body, strlen(body), now, &s) && s.count == 0);
        snprintf(body, sizeof body, "[{\"icaoId\":\"KTUS\",\"lat\":32.1161,\"lon\":-110.941,\"fltCat\":\"VFR\",\"obsTime\":%lld}]",
                 (long long)(now - 1800));
        CHECK(flight_wx_parse_metar(&m, body, strlen(body), now, &s) && s.count == 1);
    }
    if (failures) return 1;
    puts("flight_wxlayer: all checks passed");
    return 0;
}
