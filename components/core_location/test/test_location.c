/* Host tests for core_location: codec, drift, restart, relocation, invalid records. */
#include "core_location.h"
#include "mem_store.h"
#include "test_harness.h"

#include <math.h>
#include <string.h>

/* Independent of CORE_LOC_RELOCATE_THRESHOLD_M on purpose: 0.5 statute mile = 0.5 * 1609.344 m. */
#define HALF_MILE_M 804.672

#define HOME_LAT 33.448400
#define HOME_LON (-112.074000)

static core_fix_t fx(double lat, double lon, double acc, bool confirmed)
{
    core_fix_t f = { { lat, lon }, acc, confirmed };
    return f;
}

static core_geo_t north_by_microdeg(int n)
{
    return (core_geo_t){ HOME_LAT + n * 1e-6, HOME_LON };
}

/* Smallest micro-degree northward step whose distance from home exceeds 0.5 mi. */
static int boundary_steps(void)
{
    core_geo_t home = { HOME_LAT, HOME_LON };
    for (int n = 6000; n < 9000; n++) {
        if (core_geo_distance_m(home, north_by_microdeg(n)) > HALF_MILE_M) return n;
    }
    return -1;
}

static void put_u32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }

/* Build a record image with a valid CRC from raw fields (for hostile-record tests). */
static void forge(uint8_t out[24], const char magic[4], int32_t lat_e6, int32_t lon_e6, uint32_t gen, uint32_t reserved)
{
    memset(out, 0, 24);
    memcpy(out, magic, 4);
    put_u32(out + 4, (uint32_t)lat_e6);
    put_u32(out + 8, (uint32_t)lon_e6);
    put_u32(out + 12, gen);
    put_u32(out + 16, reserved);
    put_u32(out + 20, core_crc32(out, 20));
}

static core_loc_t setup_home(mem_store_t *m)
{
    core_loc_t l;
    CHECK(core_loc_init(&l, mem_ops(m)) == CORE_BOOT_EMPTY);
    CHECK(core_loc_setup(&l, fx(HOME_LAT, HOME_LON, 0, true)) == CORE_FIX_SETUP_DONE);
    return l;
}

/* ------------------------------------------------------------------ codec */

static void test_crc32_vector(void)
{
    CHECK(core_crc32((const uint8_t *)"123456789", 9) == 0xCBF43926u);
    CHECK(core_crc32((const uint8_t *)"", 0) == 0u);
}

static void test_codec_roundtrip_and_layout(void)
{
    core_record_t r = { 33448400, -112074000, 7 }, d;
    uint8_t raw[24];
    CHECK(core_record_encode(&r, raw) == CORE_REC_OK);
    CHECK(memcmp(raw, "AIR1", 4) == 0);
    CHECK(raw[4] == (33448400 & 0xff) && raw[16] == 0 && raw[17] == 0 && raw[18] == 0 && raw[19] == 0);
    CHECK(core_record_decode(raw, &d) == CORE_REC_OK);
    CHECK(d.lat_e6 == r.lat_e6 && d.lon_e6 == r.lon_e6 && d.generation == 7);
    /* extremes */
    core_record_t e[] = { { 90000000, 180000000, 1 }, { -90000000, -180000000, UINT32_MAX }, { 0, 0, 2 } };
    for (unsigned i = 0; i < 3; i++) {
        CHECK(core_record_encode(&e[i], raw) == CORE_REC_OK);
        CHECK(core_record_decode(raw, &d) == CORE_REC_OK && d.lat_e6 == e[i].lat_e6 && d.lon_e6 == e[i].lon_e6 &&
              d.generation == e[i].generation);
    }
}

static void test_codec_rejects_invalid_records(void)
{
    core_record_t d, good = { 33448400, -112074000, 3 };
    uint8_t raw[24], bad[24];
    CHECK(core_record_encode(&good, raw) == CORE_REC_OK);

    /* every single-bit flip anywhere in the 24 bytes is rejected */
    for (unsigned byte = 0; byte < 24; byte++) {
        for (unsigned bit = 0; bit < 8; bit++) {
            memcpy(bad, raw, 24);
            bad[byte] ^= (uint8_t)(1u << bit);
            CHECK(core_record_decode(bad, &d) != CORE_REC_OK);
        }
    }
    /* truncated-with-zeros images (torn writes) */
    for (unsigned n = 0; n < 24; n++) {
        memset(bad, 0, 24);
        memcpy(bad, raw, n);
        CHECK(core_record_decode(bad, &d) != CORE_REC_OK);
    }
    memset(bad, 0xff, 24);
    CHECK(core_record_decode(bad, &d) == CORE_REC_BAD_MAGIC);
    memset(bad, 0, 24);
    CHECK(core_record_decode(bad, &d) == CORE_REC_BAD_MAGIC);

    memcpy(bad, raw, 24); bad[2] ^= 1;
    CHECK(core_record_decode(bad, &d) == CORE_REC_BAD_MAGIC);
    memcpy(bad, raw, 24); bad[8] ^= 1;
    CHECK(core_record_decode(bad, &d) == CORE_REC_BAD_CRC);

    /* wrong version: intact CRC, "AIR2" and "AIR0" */
    forge(bad, "AIR2", 33448400, -112074000, 3, 0);
    CHECK(core_record_decode(bad, &d) == CORE_REC_BAD_VERSION);
    forge(bad, "AIR0", 33448400, -112074000, 3, 0);
    CHECK(core_record_decode(bad, &d) == CORE_REC_BAD_VERSION);
    /* control: forge helper produces a valid record */
    forge(bad, "AIR1", 33448400, -112074000, 3, 0);
    CHECK(core_record_decode(bad, &d) == CORE_REC_OK);

    /* out of range with valid CRC */
    forge(bad, "AIR1", 90000001, 0, 3, 0);   CHECK(core_record_decode(bad, &d) == CORE_REC_BAD_RANGE);
    forge(bad, "AIR1", -90000001, 0, 3, 0);  CHECK(core_record_decode(bad, &d) == CORE_REC_BAD_RANGE);
    forge(bad, "AIR1", 0, 180000001, 3, 0);  CHECK(core_record_decode(bad, &d) == CORE_REC_BAD_RANGE);
    forge(bad, "AIR1", 0, -180000001, 3, 0); CHECK(core_record_decode(bad, &d) == CORE_REC_BAD_RANGE);
    forge(bad, "AIR1", INT32_MAX, INT32_MIN, 3, 0); CHECK(core_record_decode(bad, &d) == CORE_REC_BAD_RANGE);
    /* reserved non-zero, generation zero */
    forge(bad, "AIR1", 1, 1, 3, 1);          CHECK(core_record_decode(bad, &d) == CORE_REC_BAD_RESERVED);
    forge(bad, "AIR1", 1, 1, 0, 0);          CHECK(core_record_decode(bad, &d) == CORE_REC_BAD_GENERATION);

    /* encode refuses bad input */
    core_record_t r0 = { 1, 1, 0 }, rr = { 91000000, 0, 1 };
    CHECK(core_record_encode(&r0, raw) == CORE_REC_BAD_GENERATION);
    CHECK(core_record_encode(&rr, raw) == CORE_REC_BAD_RANGE);
    CHECK(core_record_encode(NULL, raw) == CORE_REC_NULL && core_record_encode(&good, NULL) == CORE_REC_NULL);
    CHECK(core_record_decode(NULL, &d) == CORE_REC_NULL && core_record_decode(raw, NULL) == CORE_REC_NULL);
}

static void test_geo_validity_quantize_distance(void)
{
    int32_t la, lo;
    CHECK(core_geo_quantize((core_geo_t){ 33.4484449, -112.0739996 }, &la, &lo) && la == 33448445 && lo == -112074000);
    CHECK(core_geo_quantize((core_geo_t){ 90, 180 }, &la, &lo) && la == 90000000 && lo == 180000000);
    CHECK(core_geo_quantize((core_geo_t){ -90, -180 }, &la, &lo) && la == -90000000 && lo == -180000000);
    CHECK(!core_geo_quantize((core_geo_t){ NAN, 0 }, &la, &lo));
    CHECK(!core_geo_quantize((core_geo_t){ 0, NAN }, &la, &lo));
    CHECK(!core_geo_quantize((core_geo_t){ INFINITY, 0 }, &la, &lo));
    CHECK(!core_geo_quantize((core_geo_t){ 0, -INFINITY }, &la, &lo));
    CHECK(!core_geo_quantize((core_geo_t){ 90.0000001, 0 }, &la, &lo));
    CHECK(!core_geo_quantize((core_geo_t){ 0, -180.0000001 }, &la, &lo));
    CHECK(!core_geo_quantize((core_geo_t){ 1e300, 0 }, &la, &lo));
    CHECK(!core_geo_quantize((core_geo_t){ 0, 0 }, NULL, &lo));

    core_geo_t a = { 33.4484, -112.074 }, b = { 34.4484, -112.074 };
    CHECK_NEAR(core_geo_distance_m(a, b), 111195.08, 0.05); /* 1 degree of latitude, R=6371008.8 */
    CHECK(core_geo_distance_m(a, a) == 0.0);
    CHECK_NEAR(core_geo_distance_m(a, b), core_geo_distance_m(b, a), 1e-9);
    CHECK(isnan(core_geo_distance_m((core_geo_t){ NAN, 0 }, b)));
    CHECK(isnan(core_geo_distance_m(a, (core_geo_t){ 0, 181 })));
    /* across the antimeridian: 0.001 deg of lon at the equator is ~111 m, not 40,000 km */
    CHECK_NEAR(core_geo_distance_m((core_geo_t){ 0, 179.9995 }, (core_geo_t){ 0, -179.9995 }), 111.195, 0.01);
    /* pole to pole */
    CHECK_NEAR(core_geo_distance_m((core_geo_t){ 90, 0 }, (core_geo_t){ -90, 0 }), 20015114.44, 0.1);
}

/* ------------------------------------------------------------------ setup */

static void test_setup_only_confirmed_valid_and_empty(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l;
    CHECK(core_loc_init(&l, mem_ops(&m)) == CORE_BOOT_EMPTY);
    core_geo_t g;
    CHECK(!core_loc_get_home(&l, &g, NULL));

    CHECK(core_loc_setup(&l, fx(HOME_LAT, HOME_LON, 5, false)) == CORE_FIX_IGNORED_UNCONFIRMED);
    CHECK(core_loc_setup(&l, fx(NAN, HOME_LON, 5, true)) == CORE_FIX_IGNORED_INVALID);
    CHECK(core_loc_setup(&l, fx(HOME_LAT, INFINITY, 5, true)) == CORE_FIX_IGNORED_INVALID);
    CHECK(core_loc_setup(&l, fx(91, 0, 5, true)) == CORE_FIX_IGNORED_INVALID);
    CHECK(core_loc_setup(&l, fx(0, 181, 5, true)) == CORE_FIX_IGNORED_INVALID);
    CHECK(m.writes == 0 && !core_loc_get_home(&l, &g, NULL));

    CHECK(core_loc_setup(&l, fx(HOME_LAT, HOME_LON, 0, true)) == CORE_FIX_SETUP_DONE);
    CHECK(m.writes == 1);
    uint32_t gen = 0;
    CHECK(core_loc_get_home(&l, &g, &gen) && gen == 1);
    CHECK_NEAR(g.lat, HOME_LAT, 1e-9);
    CHECK_NEAR(g.lon, HOME_LON, 1e-9);
    CHECK(l.boot == CORE_BOOT_READY);
    /* setup is one-shot */
    CHECK(core_loc_setup(&l, fx(10, 10, 0, true)) == CORE_FIX_NOT_ALLOWED);
    CHECK(m.writes == 1);
}

static void test_passive_fix_never_creates_home(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l;
    CHECK(core_loc_init(&l, mem_ops(&m)) == CORE_BOOT_EMPTY);
    for (int i = 0; i < 100; i++) CHECK(core_loc_observe(&l, fx(HOME_LAT, HOME_LON, 5, true)) == CORE_FIX_NO_HOME);
    CHECK(m.writes == 0 && !l.have_home);
}

static void test_setup_quantizes_and_extremes(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l;
    core_geo_t g;
    CHECK(core_loc_init(&l, mem_ops(&m)) == CORE_BOOT_EMPTY);
    CHECK(core_loc_setup(&l, fx(33.4484449, -112.0739996, 0, true)) == CORE_FIX_SETUP_DONE);
    CHECK(core_loc_get_home(&l, &g, NULL) && g.lat == 33.448445 && g.lon == -112.074);
    mem_store_t m2 = MEM_STORE_INIT; core_loc_t l2;
    CHECK(core_loc_init(&l2, mem_ops(&m2)) == CORE_BOOT_EMPTY);
    CHECK(core_loc_setup(&l2, fx(-90, 180, 0, true)) == CORE_FIX_SETUP_DONE);
    CHECK(core_loc_init(&l2, mem_ops(&m2)) == CORE_BOOT_READY);
    CHECK(core_loc_get_home(&l2, &g, NULL) && g.lat == -90.0 && g.lon == 180.0);
}

/* ------------------------------------------------------------------ drift */

static void test_drift_below_threshold_never_writes(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l = setup_home(&m);
    unsigned w0 = m.writes, r0 = m.reads;
    uint32_t seed = 12345u;
    unsigned within = 0;
    for (int i = 0; i < 10000; i++) {
        seed = seed * 1664525u + 1013904223u;
        double dlat = ((double)(seed >> 8) / 16777216.0 - 0.5) * 0.005; /* +-0.0025 deg ~ +-278 m */
        seed = seed * 1664525u + 1013904223u;
        double dlon = ((double)(seed >> 8) / 16777216.0 - 0.5) * 0.005; /* +-0.0025 deg ~ +-232 m */
        double acc = 3.0 + (double)(i % 97);                            /* 3..99 m, all acceptable */
        core_fix_result_t r = core_loc_observe(&l, fx(HOME_LAT + dlat, HOME_LON + dlon, acc, true));
        if (r == CORE_FIX_WITHIN_THRESHOLD) within++;
    }
    CHECK(within == 10000);
    CHECK(m.writes == w0);   /* zero storage writes from 10,000 drift fixes */
    CHECK(m.reads == r0);    /* and zero storage accesses of any kind */
    uint32_t gen;
    CHECK(core_loc_get_home(&l, NULL, &gen) && gen == 1);
}

/* GPS noise across the antimeridian is a short hop, not a trip around the world.
 * A longitude subtraction that ignores the wrap would treat these as ~40,000 km
 * and relocate a stationary receiver. */
static void test_dateline_jitter_does_not_relocate(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l = setup_home(&m);
    /* replace the Phoenix home with a point just west of 180 */
    CHECK(core_loc_relocate_explicit(&l, fx(0.0, 179.999, 0, true)) == CORE_FIX_RELOCATED);
    unsigned w = m.writes;
    core_geo_t home = { 0.0, 179.999 }, other = { 0.0, -179.999 };
    double d = core_geo_distance_m(home, other);
    CHECK(d > 100.0 && d < CORE_LOC_RELOCATE_THRESHOLD_M);
    for (int i = 0; i < 50; i++) {
        CHECK(core_loc_observe(&l, fx(other.lat, other.lon, 5, true)) == CORE_FIX_WITHIN_THRESHOLD);
    }
    CHECK(m.writes == w);
    /* the two encodings of the antimeridian itself are the same place */
    CHECK(core_loc_relocate_explicit(&l, fx(0.0, 180.0, 0, true)) == CORE_FIX_RELOCATED);
    w = m.writes;
    /* ±180° is one meridian. Haversine residual is ~1e-9 m, not a mathematical 0. */
    CHECK(core_geo_distance_m((core_geo_t){ 0.0, 180.0 }, (core_geo_t){ 0.0, -180.0 }) < 1e-6);
    for (int i = 0; i < 20; i++) {
        CHECK(core_loc_observe(&l, fx(0.0, -180.0, 5, true)) == CORE_FIX_WITHIN_THRESHOLD);
    }
    CHECK(m.writes == w);
    core_geo_t g;
    CHECK(core_loc_get_home(&l, &g, NULL) && g.lon == 180.0);
}

/* A real move that crosses 180° must still be able to complete, including when
 * successive fixes sit on opposite sides of the antimeridian but within 200 m. */
static void test_dateline_crossing_relocation(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l = setup_home(&m);
    CHECK(core_loc_relocate_explicit(&l, fx(0.0, 179.0, 0, true)) == CORE_FIX_RELOCATED);
    unsigned w = m.writes;
    double d = core_geo_distance_m((core_geo_t){ 0.0, 179.0 }, (core_geo_t){ 0.0, -179.0 });
    CHECK(d > CORE_LOC_RELOCATE_THRESHOLD_M);
    CHECK(core_loc_observe(&l, fx(0.0, -179.0, 8, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l, fx(0.0, -179.0, 8, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l, fx(0.0, -179.0, 8, true)) == CORE_FIX_RELOCATED);
    CHECK(m.writes == w + 1);
    core_geo_t g;
    CHECK(core_loc_get_home(&l, &g, NULL) && g.lat == 0.0 && g.lon == -179.0);

    /* home on the prime meridian; the new place straddles ±180 and the two
     * samples are ~67 m apart, so they are one cluster, not two. */
    mem_store_t m2 = MEM_STORE_INIT;
    core_loc_t l2 = setup_home(&m2);
    double pair = core_geo_distance_m((core_geo_t){ 0.0, 179.9997 }, (core_geo_t){ 0.0, -179.9997 });
    CHECK(pair > 0.0 && pair <= CORE_LOC_STREAK_CLUSTER_M);
    CHECK(core_geo_distance_m((core_geo_t){ 0.0, 0.0 }, (core_geo_t){ 0.0, 179.9997 }) > CORE_LOC_RELOCATE_THRESHOLD_M);
    CHECK(core_loc_observe(&l2, fx(0.0, 179.9997, 8, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l2, fx(0.0, -179.9997, 8, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l2, fx(0.0, 179.9997, 8, true)) == CORE_FIX_RELOCATED);
    CHECK(m2.writes == 2);
}

/* Near the pole, a large longitude delta is a short walk. Treating longitude
 * as if meridians stayed 111 km/° apart would relocate a stationary fix. */
static void test_polar_longitude_is_not_a_move(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l = setup_home(&m);
    CHECK(core_loc_relocate_explicit(&l, fx(90.0, 0.0, 0, true)) == CORE_FIX_RELOCATED);
    unsigned w = m.writes;
    /* Every longitude at lat ±90 is the same point. Residual is ~1e-9 m. */
    CHECK(core_geo_distance_m((core_geo_t){ 90.0, 0.0 }, (core_geo_t){ 90.0, 90.0 }) < 1e-6);
    for (int i = 0; i < 20; i++) {
        CHECK(core_loc_observe(&l, fx(90.0, 90.0, 5, true)) == CORE_FIX_WITHIN_THRESHOLD);
    }
    CHECK(m.writes == w);

    CHECK(core_loc_relocate_explicit(&l, fx(89.999, 0.0, 0, true)) == CORE_FIX_RELOCATED);
    w = m.writes;
    double opp = core_geo_distance_m((core_geo_t){ 89.999, 0.0 }, (core_geo_t){ 89.999, 180.0 });
    CHECK(opp > 100.0 && opp < CORE_LOC_RELOCATE_THRESHOLD_M); /* ~222 m, not half a world */
    for (int i = 0; i < 20; i++) {
        CHECK(core_loc_observe(&l, fx(89.999, 180.0, 5, true)) == CORE_FIX_WITHIN_THRESHOLD);
    }
    CHECK(m.writes == w);

    CHECK(core_loc_relocate_explicit(&l, fx(89.99, 0.0, 0, true)) == CORE_FIX_RELOCATED);
    w = m.writes;
    double mild = core_geo_distance_m((core_geo_t){ 89.99, 0.0 }, (core_geo_t){ 89.99, 30.0 });
    CHECK(mild < CORE_LOC_RELOCATE_THRESHOLD_M);
    for (int i = 0; i < 10; i++) {
        CHECK(core_loc_observe(&l, fx(89.99, 30.0, 5, true)) == CORE_FIX_WITHIN_THRESHOLD);
    }
    CHECK(m.writes == w);
    double far_lon = core_geo_distance_m((core_geo_t){ 89.99, 0.0 }, (core_geo_t){ 89.99, 50.0 });
    CHECK(far_lon > CORE_LOC_RELOCATE_THRESHOLD_M);
    CHECK(core_loc_observe(&l, fx(89.99, 50.0, 8, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l, fx(89.99, 50.0, 8, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l, fx(89.99, 50.0, 8, true)) == CORE_FIX_RELOCATED);
    CHECK(m.writes == w + 1);

    /* a real northward shift still relocates; the pole cases above are not a blanket freeze */
    mem_store_t m2 = MEM_STORE_INIT;
    core_loc_t l2 = setup_home(&m2);
    CHECK(core_loc_relocate_explicit(&l2, fx(89.98, 0.0, 0, true)) == CORE_FIX_RELOCATED);
    CHECK(core_geo_distance_m((core_geo_t){ 89.98, 0.0 }, (core_geo_t){ 89.99, 0.0 }) > CORE_LOC_RELOCATE_THRESHOLD_M);
    CHECK(core_loc_observe(&l2, fx(89.99, 0.0, 8, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l2, fx(89.99, 0.0, 8, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l2, fx(89.99, 0.0, 8, true)) == CORE_FIX_RELOCATED);
}

static void test_drift_wandering_to_just_below_boundary(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l = setup_home(&m);
    int n = boundary_steps();
    CHECK(n > 0);
    core_geo_t under = north_by_microdeg(n - 1);
    CHECK(core_geo_distance_m((core_geo_t){ HOME_LAT, HOME_LON }, under) <= HALF_MILE_M);
    for (int i = 0; i < 1000; i++) CHECK(core_loc_observe(&l, fx(under.lat, under.lon, 10, true)) == CORE_FIX_WITHIN_THRESHOLD);
    CHECK(m.writes == 1);
}

/* ------------------------------------------------------------- relocation */

static void test_boundary_just_over_relocates_after_consecutive_fixes(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l = setup_home(&m);
    int n = boundary_steps();
    core_geo_t over = north_by_microdeg(n), under = north_by_microdeg(n - 1);
    double d_over = core_geo_distance_m((core_geo_t){ HOME_LAT, HOME_LON }, over);
    double d_under = core_geo_distance_m((core_geo_t){ HOME_LAT, HOME_LON }, under);
    CHECK(d_over > HALF_MILE_M && d_under <= HALF_MILE_M);
    CHECK(d_over - d_under < 0.2); /* the two test points straddle 804.672 m tightly (1 micro-degree) */

    CHECK(core_loc_observe(&l, fx(under.lat, under.lon, 10, true)) == CORE_FIX_WITHIN_THRESHOLD);
    CHECK(core_loc_observe(&l, fx(over.lat, over.lon, 10, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l, fx(over.lat, over.lon, 10, true)) == CORE_FIX_PENDING);
    CHECK(m.writes == 1);
    CHECK(core_loc_observe(&l, fx(over.lat, over.lon, 10, true)) == CORE_FIX_RELOCATED);
    CHECK(m.writes == 2);
    core_geo_t g; uint32_t gen;
    CHECK(core_loc_get_home(&l, &g, &gen) && gen == 2 && g.lat == (double)(33448400 + n) / 1e6);
    /* the old home is now just over 0.5 mi from the new one: a single fix there is only PENDING */
    CHECK(core_loc_observe(&l, fx(HOME_LAT, HOME_LON, 10, true)) == CORE_FIX_PENDING);
    CHECK(m.writes == 2);
}

static void test_clear_relocation_one_mile_and_ten_miles(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l = setup_home(&m);
    core_geo_t one_mile = { HOME_LAT + 1609.344 / 111195.08, HOME_LON };
    for (int i = 0; i < 2; i++) CHECK(core_loc_observe(&l, fx(one_mile.lat, one_mile.lon, 8, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l, fx(one_mile.lat, one_mile.lon, 8, true)) == CORE_FIX_RELOCATED);
    CHECK(m.writes == 2);
    /* 10 miles east, with GPS wobble of tens of meters inside the cluster radius */
    double e = 16093.44 / (111195.08 * cos(one_mile.lat * 3.14159265358979 / 180.0));
    CHECK(core_loc_observe(&l, fx(one_mile.lat, HOME_LON + e, 30, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l, fx(one_mile.lat + 0.0002, HOME_LON + e, 30, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l, fx(one_mile.lat, HOME_LON + e + 0.0003, 30, true)) == CORE_FIX_RELOCATED);
    CHECK(m.writes == 3);
}

static void test_streak_must_be_consecutive_and_clustered(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l = setup_home(&m);
    core_geo_t far = { HOME_LAT + 0.02, HOME_LON }; /* ~2.2 km */
    core_geo_t near = { HOME_LAT + 0.0005, HOME_LON };
    /* far, far, NEAR resets, far, far -> still no write */
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 10, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 10, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l, fx(near.lat, near.lon, 10, true)) == CORE_FIX_WITHIN_THRESHOLD);
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 10, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 10, true)) == CORE_FIX_PENDING);
    CHECK(m.writes == 1);
    /* far fixes that disagree with each other (> 200 m apart) never accumulate */
    CHECK(core_loc_observe(&l, fx(near.lat, near.lon, 10, true)) == CORE_FIX_WITHIN_THRESHOLD); /* clear streak */
    for (int i = 0; i < 200; i++) {
        double lat = HOME_LAT + 0.02 + (i % 2) * 0.01; /* alternate ~1.1 km apart, both far from home */
        CHECK(core_loc_observe(&l, fx(lat, HOME_LON, 10, true)) == CORE_FIX_PENDING);
    }
    CHECK(m.writes == 1);
    /* unconfirmed / inaccurate / invalid fixes in the middle of a streak neither count nor reset it */
    mem_store_t m2 = MEM_STORE_INIT;
    core_loc_t l2 = setup_home(&m2);
    CHECK(core_loc_observe(&l2, fx(far.lat, far.lon, 10, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l2, fx(far.lat, far.lon, 10, false)) == CORE_FIX_IGNORED_UNCONFIRMED);
    CHECK(core_loc_observe(&l2, fx(near.lat, near.lon, 500, true)) == CORE_FIX_IGNORED_LOW_ACCURACY);
    CHECK(core_loc_observe(&l2, fx(far.lat, far.lon, 10, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l2, fx(far.lat, far.lon, 10, true)) == CORE_FIX_RELOCATED);
    CHECK(m2.writes == 2);
}

static void test_unconfirmed_invalid_inaccurate_fixes_ignored(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l = setup_home(&m);
    unsigned w0 = m.writes, r0 = m.reads;
    for (int i = 0; i < 1000; i++) {
        CHECK(core_loc_observe(&l, fx(HOME_LAT + 1.0, HOME_LON + 1.0, 5, false)) == CORE_FIX_IGNORED_UNCONFIRMED);
    }
    CHECK(core_loc_observe(&l, fx(NAN, 0, 5, true)) == CORE_FIX_IGNORED_INVALID);
    CHECK(core_loc_observe(&l, fx(0, NAN, 5, true)) == CORE_FIX_IGNORED_INVALID);
    CHECK(core_loc_observe(&l, fx(95, 0, 5, true)) == CORE_FIX_IGNORED_INVALID);
    CHECK(core_loc_observe(&l, fx(0, 200, 5, true)) == CORE_FIX_IGNORED_INVALID);
    CHECK(core_loc_observe(&l, fx(INFINITY, 0, 5, true)) == CORE_FIX_IGNORED_INVALID);
    double bad_acc[] = { NAN, INFINITY, 0.0, -5.0, 100.0001, 101.0, 5000.0 };
    for (unsigned i = 0; i < sizeof bad_acc / sizeof *bad_acc; i++) {
        CHECK(core_loc_observe(&l, fx(HOME_LAT + 1.0, HOME_LON, bad_acc[i], true)) == CORE_FIX_IGNORED_LOW_ACCURACY);
    }
    CHECK(m.writes == w0 && m.reads == r0);
    /* exactly CORE_LOC_MAX_ACCURACY_M is acceptable */
    CHECK(core_loc_observe(&l, fx(HOME_LAT + 1.0, HOME_LON, CORE_LOC_MAX_ACCURACY_M, true)) == CORE_FIX_PENDING);
    /* relocation requires explicit-flag fixes only: a far unconfirmed stream never relocates */
    mem_store_t m2 = MEM_STORE_INIT;
    core_loc_t l2 = setup_home(&m2);
    for (int i = 0; i < 50; i++) core_loc_observe(&l2, fx(HOME_LAT + 1.0, HOME_LON, 5, false));
    CHECK(m2.writes == 1);
}

/* ---------------------------------------------------------------- restart */

static void test_restart_reload_and_drift_after_restart(void)
{
    mem_store_t m = MEM_STORE_INIT;
    {
        core_loc_t l = setup_home(&m);
        (void)l;
    }
    core_loc_t r;
    CHECK(core_loc_init(&r, mem_ops(&m)) == CORE_BOOT_READY);
    core_geo_t g; uint32_t gen;
    CHECK(core_loc_get_home(&r, &g, &gen) && gen == 1 && g.lat == HOME_LAT && g.lon == HOME_LON);
    unsigned w0 = m.writes;
    for (int i = 0; i < 5000; i++) core_loc_observe(&r, fx(HOME_LAT + 0.001, HOME_LON - 0.001, 20, true));
    CHECK(m.writes == w0);

    /* relocate, restart again, new home persists with higher generation */
    core_geo_t far = { HOME_LAT + 0.05, HOME_LON };
    CHECK(core_loc_observe(&r, fx(far.lat, far.lon, 9, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&r, fx(far.lat, far.lon, 9, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&r, fx(far.lat, far.lon, 9, true)) == CORE_FIX_RELOCATED);
    core_loc_t r2;
    CHECK(core_loc_init(&r2, mem_ops(&m)) == CORE_BOOT_READY);
    CHECK(core_loc_get_home(&r2, &g, &gen) && gen == 2 && g.lat == far.lat);
    /* a third and fourth relocation alternate slots and keep the newest */
    CHECK(core_loc_relocate_explicit(&r2, fx(1, 2, 0, true)) == CORE_FIX_RELOCATED);
    CHECK(core_loc_relocate_explicit(&r2, fx(3, 4, 0, true)) == CORE_FIX_RELOCATED);
    core_loc_t r3;
    CHECK(core_loc_init(&r3, mem_ops(&m)) == CORE_BOOT_READY);
    CHECK(core_loc_get_home(&r3, &g, &gen) && gen == 4 && g.lat == 3.0 && g.lon == 4.0);
}

static void test_restart_discards_pending_streak(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l = setup_home(&m);
    core_geo_t far = { HOME_LAT + 0.05, HOME_LON };
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 9, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 9, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_init(&l, mem_ops(&m)) == CORE_BOOT_READY); /* "reboot" */
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 9, true)) == CORE_FIX_PENDING);
    CHECK(m.writes == 1);
}

/* --------------------------------------------------------------- explicit */

static void test_explicit_relocation(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l;
    CHECK(core_loc_init(&l, mem_ops(&m)) == CORE_BOOT_EMPTY);
    CHECK(core_loc_relocate_explicit(&l, fx(1, 1, 0, true)) == CORE_FIX_NOT_ALLOWED); /* no home yet */
    l = setup_home(&m);
    unsigned w = m.writes;
    CHECK(core_loc_relocate_explicit(&l, fx(HOME_LAT + 1, HOME_LON, 0, false)) == CORE_FIX_IGNORED_UNCONFIRMED);
    CHECK(core_loc_relocate_explicit(&l, fx(NAN, HOME_LON, 0, true)) == CORE_FIX_IGNORED_INVALID);
    CHECK(core_loc_relocate_explicit(&l, fx(HOME_LAT, HOME_LON, 0, true)) == CORE_FIX_UNCHANGED);
    CHECK(core_loc_relocate_explicit(&l, fx(HOME_LAT + 4e-7, HOME_LON - 4e-7, 0, true)) == CORE_FIX_UNCHANGED); /* rounds to same 1e-6 */
    CHECK(m.writes == w);
    /* explicit relocation is NOT subject to the 0.5 mile threshold (50 m move writes) */
    CHECK(core_loc_relocate_explicit(&l, fx(HOME_LAT + 0.00045, HOME_LON, 0, true)) == CORE_FIX_RELOCATED);
    CHECK(m.writes == w + 1);
    uint32_t gen;
    CHECK(core_loc_get_home(&l, NULL, &gen) && gen == 2);
    CHECK(core_loc_relocate_explicit(NULL, fx(1, 1, 0, true)) == CORE_FIX_NOT_ALLOWED);
    CHECK(core_loc_setup(NULL, fx(1, 1, 0, true)) == CORE_FIX_NOT_ALLOWED);
    CHECK(core_loc_observe(NULL, fx(1, 1, 5, true)) == CORE_FIX_NOT_ALLOWED);
}

/* Reaffirming the saved point must cancel a passive streak. A 1 µ° explicit
 * move already does (commit_home clears it); UNCHANGED used to leave it, so
 * one more far fix could relocate after the user kept the current home. */
static void test_explicit_reaffirm_cancels_pending_streak(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l = setup_home(&m);
    core_geo_t far = { HOME_LAT + 0.02, HOME_LON };
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 8, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 8, true)) == CORE_FIX_PENDING);
    unsigned w = m.writes;
    CHECK(core_loc_relocate_explicit(&l, fx(HOME_LAT, HOME_LON, 0, true)) == CORE_FIX_UNCHANGED);
    CHECK(m.writes == w);
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 8, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 8, true)) == CORE_FIX_PENDING);
    CHECK(m.writes == w); /* still two short of a new streak; the old one is gone */
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 8, true)) == CORE_FIX_RELOCATED);
    CHECK(m.writes == w + 1);
}

/* ------------------------------------------------------- boot / bad media */

static void test_boot_classification_and_refusal_to_reset(void)
{
    uint8_t good[24], other[24];
    core_record_t r1 = { 33448400, -112074000, 1 }, r2 = { 40000000, -100000000, 2 };
    CHECK(core_record_encode(&r1, good) == CORE_REC_OK && core_record_encode(&r2, other) == CORE_REC_OK);
    core_geo_t g; uint32_t gen;

    { /* I/O error is not blank: setup refused, nothing written */
        mem_store_t m = MEM_STORE_INIT; m.fail_read = 1;
        core_loc_t l;
        CHECK(core_loc_init(&l, mem_ops(&m)) == CORE_BOOT_ERROR);
        CHECK(core_loc_setup(&l, fx(HOME_LAT, HOME_LON, 0, true)) == CORE_FIX_STORE_ERROR);
        CHECK(m.writes == 0);
        m.fail_read = 0; /* transient error clears: recover without erasing anything */
        CHECK(core_loc_setup(&l, fx(HOME_LAT, HOME_LON, 0, true)) == CORE_FIX_SETUP_DONE);
    }
    { /* both slots garbage -> CORRUPT, setup and relocate refused, no writes, nothing erased */
        mem_store_t m = MEM_STORE_INIT;
        memset(m.data[0], 0xA5, 24); m.size[0] = 24; memset(m.data[1], 0x5A, 24); m.size[1] = 24;
        core_loc_t l;
        CHECK(core_loc_init(&l, mem_ops(&m)) == CORE_BOOT_CORRUPT);
        CHECK(core_loc_setup(&l, fx(HOME_LAT, HOME_LON, 0, true)) == CORE_FIX_NOT_ALLOWED);
        CHECK(core_loc_relocate_explicit(&l, fx(HOME_LAT, HOME_LON, 0, true)) == CORE_FIX_NOT_ALLOWED);
        CHECK(core_loc_observe(&l, fx(HOME_LAT, HOME_LON, 5, true)) == CORE_FIX_NO_HOME);
        CHECK(m.writes == 0 && m.data[0][0] == 0xA5 && m.size[1] == 24);
        CHECK(!core_loc_get_home(&l, &g, NULL));
    }
    { /* one slot missing, the other corrupt -> CORRUPT (not EMPTY) */
        mem_store_t m = MEM_STORE_INIT;
        memcpy(m.data[1], good, 24); m.data[1][9] ^= 0xff; m.size[1] = 24;
        core_loc_t l;
        CHECK(core_loc_init(&l, mem_ops(&m)) == CORE_BOOT_CORRUPT);
        CHECK(core_loc_setup(&l, fx(HOME_LAT, HOME_LON, 0, true)) == CORE_FIX_NOT_ALLOWED && m.writes == 0);
    }
    { /* wrong-size blob in a slot is "present but invalid" */
        mem_store_t m = MEM_STORE_INIT; m.size[0] = 23;
        core_loc_t l;
        CHECK(core_loc_init(&l, mem_ops(&m)) == CORE_BOOT_CORRUPT);
        m.size[1] = 0; memcpy(m.data[1], good, 24); m.size[1] = 24;
        CHECK(core_loc_init(&l, mem_ops(&m)) == CORE_BOOT_READY && core_loc_get_home(&l, &g, &gen) && gen == 1);
    }
    { /* only a wrong-version record exists -> CORRUPT, never silently reinterpreted */
        mem_store_t m = MEM_STORE_INIT;
        forge(m.data[0], "AIR2", 33448400, -112074000, 9, 0); m.size[0] = 24;
        core_loc_t l;
        CHECK(core_loc_init(&l, mem_ops(&m)) == CORE_BOOT_CORRUPT);
        CHECK(core_loc_setup(&l, fx(HOME_LAT, HOME_LON, 0, true)) == CORE_FIX_NOT_ALLOWED && m.writes == 0);
    }
    { /* NaN-like / out-of-range stored coordinates (valid CRC) are rejected */
        mem_store_t m = MEM_STORE_INIT;
        forge(m.data[0], "AIR1", 99000000, 0, 1, 0); m.size[0] = 24;
        forge(m.data[1], "AIR1", 0, 190000000, 2, 0); m.size[1] = 24;
        core_loc_t l;
        CHECK(core_loc_init(&l, mem_ops(&m)) == CORE_BOOT_CORRUPT && !core_loc_get_home(&l, &g, NULL));
    }
    { /* newest slot corrupt -> fall back to older valid record */
        mem_store_t m = MEM_STORE_INIT;
        memcpy(m.data[0], good, 24); m.size[0] = 24;
        memcpy(m.data[1], other, 24); m.size[1] = 24; m.data[1][0] ^= 1;
        core_loc_t l;
        CHECK(core_loc_init(&l, mem_ops(&m)) == CORE_BOOT_READY && core_loc_get_home(&l, &g, &gen) && gen == 1);
        /* ...and a later write goes to the damaged slot, never over the valid one */
        CHECK(core_loc_relocate_explicit(&l, fx(10, 10, 0, true)) == CORE_FIX_RELOCATED);
        CHECK(m.data[0][4] == good[4] && m.data[0][12] == 1);
    }
    { /* newest valid wins regardless of slot order */
        mem_store_t m = MEM_STORE_INIT;
        memcpy(m.data[0], other, 24); m.size[0] = 24;
        memcpy(m.data[1], good, 24); m.size[1] = 24;
        core_loc_t l;
        CHECK(core_loc_init(&l, mem_ops(&m)) == CORE_BOOT_READY && core_loc_get_home(&l, &g, &gen) && gen == 2 && g.lat == 40.0);
    }
    { /* same generation, different coordinates -> ambiguous -> CORRUPT */
        mem_store_t m = MEM_STORE_INIT;
        forge(m.data[0], "AIR1", 1000000, 1000000, 5, 0); m.size[0] = 24;
        forge(m.data[1], "AIR1", 2000000, 2000000, 5, 0); m.size[1] = 24;
        core_loc_t l;
        CHECK(core_loc_init(&l, mem_ops(&m)) == CORE_BOOT_CORRUPT);
    }
    { /* generation counter exhausted: refuse, do not wrap */
        mem_store_t m = MEM_STORE_INIT;
        core_record_t mx = { 1000000, 1000000, UINT32_MAX };
        CHECK(core_record_encode(&mx, m.data[0]) == CORE_REC_OK); m.size[0] = 24;
        core_loc_t l;
        CHECK(core_loc_init(&l, mem_ops(&m)) == CORE_BOOT_READY);
        CHECK(core_loc_relocate_explicit(&l, fx(5, 5, 0, true)) == CORE_FIX_GENERATION_EXHAUSTED && m.writes == 0);
    }
    { /* null / missing ops */
        core_loc_t l;
        core_store_ops_t none = { NULL, NULL, NULL };
        CHECK(core_loc_init(&l, none) == CORE_BOOT_ERROR);
        CHECK(core_loc_init(NULL, none) == CORE_BOOT_ERROR);
    }
}

/* ----------------------------------------------------- write fault handling */

static void test_torn_writes_leave_previous_home_intact(void)
{
    for (size_t cut = 0; cut < 24; cut++) {
        mem_store_t m = MEM_STORE_INIT;
        core_loc_t l = setup_home(&m);
        m.tear_at = cut;
        CHECK(core_loc_relocate_explicit(&l, fx(10, 10, 0, true)) == CORE_FIX_STORE_ERROR);
        core_geo_t g; uint32_t gen;
        CHECK(core_loc_get_home(&l, &g, &gen) && gen == 1 && g.lat == HOME_LAT); /* memory unchanged */
        core_loc_t r;                                                            /* power-cycle */
        CHECK(core_loc_init(&r, mem_ops(&m)) == CORE_BOOT_READY);
        CHECK(core_loc_get_home(&r, &g, &gen) && gen == 1 && g.lat == HOME_LAT && g.lon == HOME_LON);
        /* the same instance recovers and can retry once the fault clears */
        m.tear_at = 24;
        CHECK(core_loc_relocate_explicit(&l, fx(10, 10, 0, true)) == CORE_FIX_RELOCATED);
        CHECK(core_loc_get_home(&l, &g, &gen) && gen == 2 && g.lat == 10.0);
    }
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l = setup_home(&m);
    m.fail_write = 1;
    CHECK(core_loc_relocate_explicit(&l, fx(10, 10, 0, true)) == CORE_FIX_STORE_ERROR);
    m.fail_write = 0;
    core_geo_t g;
    CHECK(core_loc_get_home(&l, &g, NULL) && g.lat == HOME_LAT);
}

static void test_uncertain_commit_is_reloaded_before_next_decision(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l = setup_home(&m);
    m.fail_after_persist = 1; /* data hit flash but the backend reported failure */
    CHECK(core_loc_relocate_explicit(&l, fx(10, 10, 0, true)) == CORE_FIX_STORE_ERROR);
    m.fail_after_persist = 0;
    core_geo_t g; uint32_t gen;
    CHECK(core_loc_get_home(&l, &g, &gen) && gen == 1); /* memory not advanced on error... */
    CHECK(core_loc_relocate_explicit(&l, fx(10, 10, 0, true)) == CORE_FIX_UNCHANGED); /* ...but next op reloads: disk already has (10,10) */
    CHECK(core_loc_get_home(&l, &g, &gen) && gen == 2 && g.lat == 10.0);
    CHECK(core_loc_relocate_explicit(&l, fx(20, 20, 0, true)) == CORE_FIX_RELOCATED);
    CHECK(core_loc_get_home(&l, &g, &gen) && gen == 3 && g.lat == 20.0);
}

static void test_readback_mismatch_detected(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l = setup_home(&m);
    m.corrupt_on_write = 1;
    CHECK(core_loc_relocate_explicit(&l, fx(10, 10, 0, true)) == CORE_FIX_STORE_ERROR);
    core_geo_t g; uint32_t gen;
    CHECK(core_loc_get_home(&l, &g, &gen) && gen == 1 && g.lat == HOME_LAT);
    m.corrupt_on_write = 0;
    core_loc_t r;
    CHECK(core_loc_init(&r, mem_ops(&m)) == CORE_BOOT_READY && core_loc_get_home(&r, &g, &gen) && gen == 1);
}

/* A failed passive commit clears the streak. Otherwise every following far
 * sample would call write() again and wear the inactive slot. */
static void test_failed_passive_relocation_does_not_retry_every_fix(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l = setup_home(&m);
    m.fail_write = 1;
    core_geo_t far = { HOME_LAT + 0.05, HOME_LON };
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 8, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 8, true)) == CORE_FIX_PENDING);
    CHECK(m.writes == 1);
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 8, true)) == CORE_FIX_STORE_ERROR);
    CHECK(m.writes == 2);
    core_geo_t g; uint32_t gen;
    CHECK(core_loc_get_home(&l, &g, &gen) && gen == 1 && g.lat == HOME_LAT);
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 8, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 8, true)) == CORE_FIX_PENDING);
    CHECK(m.writes == 2);
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 8, true)) == CORE_FIX_STORE_ERROR);
    CHECK(m.writes == 3);
    m.fail_write = 0;
    CHECK(core_loc_reload(&l) == CORE_BOOT_READY); /* drop needs_reload from the failed commits */
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 8, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 8, true)) == CORE_FIX_PENDING);
    CHECK(core_loc_observe(&l, fx(far.lat, far.lon, 8, true)) == CORE_FIX_RELOCATED);
    CHECK(core_loc_get_home(&l, &g, &gen) && gen == 2);
}

static void test_read_error_during_write_preflight_blocks_write(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t l = setup_home(&m);
    unsigned w = m.writes;
    m.fail_read = 1;
    CHECK(core_loc_relocate_explicit(&l, fx(10, 10, 0, true)) == CORE_FIX_STORE_ERROR);
    CHECK(m.writes == w);
    m.fail_read = 0;
    CHECK(core_loc_relocate_explicit(&l, fx(10, 10, 0, true)) == CORE_FIX_RELOCATED);
}

static void test_stale_writer_rejected(void)
{
    mem_store_t m = MEM_STORE_INIT;
    core_loc_t a = setup_home(&m);
    core_loc_t b;
    CHECK(core_loc_init(&b, mem_ops(&m)) == CORE_BOOT_READY);
    CHECK(core_loc_relocate_explicit(&a, fx(10, 10, 0, true)) == CORE_FIX_RELOCATED);
    unsigned w = m.writes;
    CHECK(core_loc_relocate_explicit(&b, fx(20, 20, 0, true)) == CORE_FIX_STALE);
    CHECK(m.writes == w);
    /* B reloads automatically on its next op, sees (10,10), and may then proceed */
    CHECK(core_loc_relocate_explicit(&b, fx(20, 20, 0, true)) == CORE_FIX_RELOCATED);
    core_geo_t g; uint32_t gen;
    CHECK(core_loc_get_home(&b, &g, &gen) && gen == 3 && g.lat == 20.0);
    /* a second instance that thinks the store is blank cannot run setup over a valid home */
    mem_store_t m2 = MEM_STORE_INIT;
    core_loc_t c;
    CHECK(core_loc_init(&c, mem_ops(&m2)) == CORE_BOOT_EMPTY);
    core_loc_t d = setup_home(&m2);
    (void)d;
    CHECK(core_loc_setup(&c, fx(1, 1, 0, true)) == CORE_FIX_STALE);
    CHECK(m2.writes == 1);
}

static void test_policy_constants(void)
{
    CHECK(CORE_LOC_RELOCATE_THRESHOLD_M == HALF_MILE_M);
    CHECK(CORE_LOC_RELOCATE_THRESHOLD_M == 0.5 * 1609.344);
    CHECK(CORE_LOC_RELOCATE_CONSECUTIVE >= 2u);
    CHECK(CORE_LOC_MAX_ACCURACY_M <= 100.0);
}

static void test_names(void)
{
    CHECK(strcmp(core_fix_result_name(CORE_FIX_RELOCATED), "RELOCATED") == 0);
    CHECK(strcmp(core_boot_name(CORE_BOOT_EMPTY), "EMPTY") == 0);
}

int main(void)
{
    RUN(test_crc32_vector);
    RUN(test_codec_roundtrip_and_layout);
    RUN(test_codec_rejects_invalid_records);
    RUN(test_geo_validity_quantize_distance);
    RUN(test_setup_only_confirmed_valid_and_empty);
    RUN(test_passive_fix_never_creates_home);
    RUN(test_setup_quantizes_and_extremes);
    RUN(test_drift_below_threshold_never_writes);
    RUN(test_drift_wandering_to_just_below_boundary);
    RUN(test_boundary_just_over_relocates_after_consecutive_fixes);
    RUN(test_clear_relocation_one_mile_and_ten_miles);
    RUN(test_streak_must_be_consecutive_and_clustered);
    RUN(test_unconfirmed_invalid_inaccurate_fixes_ignored);
    RUN(test_restart_reload_and_drift_after_restart);
    RUN(test_restart_discards_pending_streak);
    RUN(test_explicit_relocation);
    RUN(test_explicit_reaffirm_cancels_pending_streak);
    RUN(test_dateline_jitter_does_not_relocate);
    RUN(test_dateline_crossing_relocation);
    RUN(test_polar_longitude_is_not_a_move);
    RUN(test_boot_classification_and_refusal_to_reset);
    RUN(test_torn_writes_leave_previous_home_intact);
    RUN(test_uncertain_commit_is_reloaded_before_next_decision);
    RUN(test_readback_mismatch_detected);
    RUN(test_failed_passive_relocation_does_not_retry_every_fix);
    RUN(test_read_error_during_write_preflight_blocks_write);
    RUN(test_stale_writer_rejected);
    RUN(test_policy_constants);
    RUN(test_names);
    TEST_SUMMARY("core_location");
}
