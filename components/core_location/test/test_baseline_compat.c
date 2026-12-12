/* Cross-checks core_location / core_solar against the recovered baseline/v0.3 code.
 * Links baseline/v0.3/{location.c,airspace_core.c} unchanged. */
#include "core_location.h"
#include "core_solar.h"
#include "test_harness.h"

#include "airspace_core.h" /* baseline/v0.3 */
#include "location.h"      /* baseline/v0.3 */

#include <math.h>
#include <string.h>

static void test_record_bytes_identical_to_baseline(void)
{
    static const double pts[][2] = { { 32.4, -111.2 }, { 33.4484, -112.074 }, { 0, 0 }, { -90, -180 }, { 90, 180 },
                                     { 45.123456, 7.654321 }, { -33.868800, 151.209300 } };
    for (unsigned i = 0; i < sizeof pts / sizeof *pts; i++) {
        for (unsigned gen = 1; gen <= 3; gen++) {
            AirLocation a = { { pts[i][0], pts[i][1] }, true, gen };
            uint8_t base[24], mine[24];
            CHECK(air_location_encode(&a, base));
            int32_t la, lo;
            CHECK(core_geo_quantize((core_geo_t){ pts[i][0], pts[i][1] }, &la, &lo));
            core_record_t r = { la, lo, gen };
            CHECK(core_record_encode(&r, mine) == CORE_REC_OK);
            CHECK(memcmp(base, mine, 24) == 0);
            /* cross-decode */
            AirLocation back = { 0 };
            core_record_t rb;
            CHECK(air_location_decode(&back, mine) && back.generation == gen && back.home.lat == (double)la / 1e6);
            CHECK(core_record_decode(base, &rb) == CORE_REC_OK && rb.lat_e6 == la && rb.lon_e6 == lo && rb.generation == gen);
        }
    }
}

static void test_decoders_agree_on_every_bit_flip(void)
{
    AirLocation a = { { 33.4484, -112.074 }, true, 5 };
    uint8_t raw[24], bad[24];
    CHECK(air_location_encode(&a, raw));
    for (unsigned byte = 0; byte < 24; byte++) {
        for (unsigned bit = 0; bit < 8; bit++) {
            memcpy(bad, raw, 24);
            bad[byte] ^= (uint8_t)(1u << bit);
            AirLocation x;
            core_record_t y;
            CHECK(air_location_decode(&x, bad) == false);
            CHECK(core_record_decode(bad, &y) != CORE_REC_OK);
        }
    }
}

static void test_distance_matches_baseline(void)
{
    static const double pts[][4] = { { 33.4484, -112.074, 34.0, -112.0 }, { 0, 0, 0, 1 }, { 10, 10, -10, -10 }, { 60, 25, 61, 26 } };
    for (unsigned i = 0; i < sizeof pts / sizeof *pts; i++) {
        double nm = air_distance_nm((Geo){ pts[i][0], pts[i][1] }, (Geo){ pts[i][2], pts[i][3] });
        double m = core_geo_distance_m((core_geo_t){ pts[i][0], pts[i][1] }, (core_geo_t){ pts[i][2], pts[i][3] });
        CHECK_NEAR(m / (nm * 1852.0), 1.0, 1e-5); /* baseline R=3440.065 nm vs R=6371008.8 m */
    }
}

static void test_solar_matches_baseline_and_lighting_curve_identical(void)
{
    uint32_t seed = 7;
    double worst = 0;
    for (int i = 0; i < 5000; i++) {
        seed = seed * 1664525u + 1013904223u;
        double lat = ((double)(seed >> 8) / 16777216.0 - 0.5) * 170.0;
        seed = seed * 1664525u + 1013904223u;
        double lon = ((double)(seed >> 8) / 16777216.0 - 0.5) * 360.0;
        seed = seed * 1664525u + 1013904223u;
        int64_t t = 1704067200LL + (int64_t)((double)(seed >> 8) / 16777216.0 * 20.0 * 365.25 * 86400.0);
        core_solar_pos_t p;
        CHECK(core_solar_position(lat, lon, t, &p));
        double d = fabs(p.elevation_deg - air_solar_elevation((Geo){ lat, lon }, t));
        if (d > worst) worst = d;
        Lighting bl = air_lighting(p.elevation_deg);
        core_lighting_t ml = core_solar_lighting(p.elevation_deg);
        CHECK(bl.day == ml.day && bl.lights == ml.lights);
    }
    printf("  max |core_solar - baseline air_solar_elevation| over 5000 random cases = %.6f deg\n", worst);
    CHECK(worst < 1e-3);
}

int main(void)
{
    RUN(test_record_bytes_identical_to_baseline);
    RUN(test_decoders_agree_on_every_bit_flip);
    RUN(test_distance_matches_baseline);
    RUN(test_solar_matches_baseline_and_lighting_curve_identical);
    TEST_SUMMARY("baseline_compat");
}
