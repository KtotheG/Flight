/* Host tests for the NVS backend of core_location, run against test/mock/nvs.h.
 * Proves: drift causes zero nvs_set_blob/nvs_commit calls; restart reload; fault handling. */
#include "core_location_nvs.h"
#include "test_harness.h"

#include <string.h>

#define HOME_LAT 33.448400
#define HOME_LON (-112.074000)

static core_fix_t fx(double lat, double lon, double acc, bool c) { core_fix_t f = { { lat, lon }, acc, c }; return f; }

static void test_blank_install_setup_then_drift_has_zero_nvs_writes(void)
{
    mock_nvs_reset();
    core_loc_nvs_t n = { 0 };
    core_loc_t l;
    CHECK(core_loc_nvs_open(&n) == ESP_OK);
    CHECK(core_loc_init(&l, core_loc_nvs_ops(&n)) == CORE_BOOT_EMPTY);
    CHECK(mock_nvs.set_blob_calls == 0 && mock_nvs.commit_calls == 0);
    CHECK(core_loc_setup(&l, fx(HOME_LAT, HOME_LON, 0, true)) == CORE_FIX_SETUP_DONE);
    CHECK(mock_nvs.set_blob_calls == 1 && mock_nvs.commit_calls == 1);
    CHECK(mock_nvs_has("home0") && !mock_nvs_has("home1"));

    unsigned gets = mock_nvs.get_blob_calls;
    for (int i = 0; i < 10000; i++) {
        double j = (double)(i % 50) * 1e-5; /* up to ~55 m wobble */
        core_loc_observe(&l, fx(HOME_LAT + j, HOME_LON - j, 5 + (i % 90), true));
    }
    CHECK(mock_nvs.set_blob_calls == 1);       /* zero NVS writes from 10,000 drift fixes */
    CHECK(mock_nvs.commit_calls == 1);
    CHECK(mock_nvs.get_blob_calls == gets);    /* and no NVS access at all */
}

static void test_restart_reload_through_nvs(void)
{
    mock_nvs_reset();
    core_loc_nvs_t n = { 0 };
    core_loc_t l;
    CHECK(core_loc_nvs_open(&n) == ESP_OK);
    CHECK(core_loc_init(&l, core_loc_nvs_ops(&n)) == CORE_BOOT_EMPTY);
    CHECK(core_loc_setup(&l, fx(HOME_LAT, HOME_LON, 0, true)) == CORE_FIX_SETUP_DONE);
    core_loc_nvs_close(&n); /* power cycle: RAM state gone, "flash" (mock) persists */

    core_loc_nvs_t n2 = { 0 };
    core_loc_t r;
    CHECK(core_loc_nvs_open(&n2) == ESP_OK);
    CHECK(core_loc_init(&r, core_loc_nvs_ops(&n2)) == CORE_BOOT_READY);
    core_geo_t g; uint32_t gen;
    CHECK(core_loc_get_home(&r, &g, &gen) && gen == 1 && g.lat == HOME_LAT && g.lon == HOME_LON);

    /* relocation alternates keys: home1, then home0 */
    CHECK(core_loc_relocate_explicit(&r, fx(40, -100, 0, true)) == CORE_FIX_RELOCATED);
    CHECK(mock_nvs_has("home1") && mock_nvs.set_blob_calls == 2);
    CHECK(core_loc_relocate_explicit(&r, fx(41, -101, 0, true)) == CORE_FIX_RELOCATED);
    CHECK(mock_nvs.set_blob_calls == 3 && mock_nvs.commit_calls == 3);
    core_loc_nvs_close(&n2);
    core_loc_nvs_t n3 = { 0 };
    core_loc_t r3;
    CHECK(core_loc_nvs_open(&n3) == ESP_OK && core_loc_init(&r3, core_loc_nvs_ops(&n3)) == CORE_BOOT_READY);
    CHECK(core_loc_get_home(&r3, &g, &gen) && gen == 3 && g.lat == 41.0 && g.lon == -101.0);
}

static void test_nvs_read_error_is_not_blank(void)
{
    mock_nvs_reset();
    core_loc_nvs_t n = { 0 };
    core_loc_t l;
    CHECK(core_loc_nvs_open(&n) == ESP_OK);
    mock_nvs.fail_get = 1;
    CHECK(core_loc_init(&l, core_loc_nvs_ops(&n)) == CORE_BOOT_ERROR);
    CHECK(core_loc_setup(&l, fx(HOME_LAT, HOME_LON, 0, true)) == CORE_FIX_STORE_ERROR);
    CHECK(mock_nvs.set_blob_calls == 0 && mock_nvs.commit_calls == 0);
    mock_nvs.fail_get = 0;
    CHECK(core_loc_setup(&l, fx(HOME_LAT, HOME_LON, 0, true)) == CORE_FIX_SETUP_DONE); /* recovers without erase */
}

static void test_nvs_malformed_blob_lengths(void)
{
    uint8_t good[24];
    core_record_t r = { 33448400, -112074000, 1 };
    CHECK(core_record_encode(&r, good) == CORE_REC_OK);
    static const size_t lens[] = { 1, 23, 25, 32 };
    for (unsigned i = 0; i < sizeof lens / sizeof *lens; i++) {
        uint8_t big[64];
        memset(big, 0, sizeof big);
        memcpy(big, good, 24);
        mock_nvs_reset();
        mock_nvs_poke("home0", big, lens[i]);
        core_loc_nvs_t n = { 0 };
        core_loc_t l;
        CHECK(core_loc_nvs_open(&n) == ESP_OK);
        CHECK(core_loc_init(&l, core_loc_nvs_ops(&n)) == CORE_BOOT_CORRUPT); /* present but wrong size, other slot blank */
        CHECK(core_loc_setup(&l, fx(1, 1, 0, true)) == CORE_FIX_NOT_ALLOWED);
        CHECK(mock_nvs.set_blob_calls == 0);
        /* a valid record in the other slot rescues boot; wrong-size slot is overwritten safely later */
        mock_nvs_poke("home1", good, 24);
        CHECK(core_loc_init(&l, core_loc_nvs_ops(&n)) == CORE_BOOT_READY);
        CHECK(core_loc_relocate_explicit(&l, fx(2, 2, 0, true)) == CORE_FIX_RELOCATED);
        core_loc_nvs_close(&n);
    }
}

static void test_nvs_write_faults(void)
{
    mock_nvs_reset();
    core_loc_nvs_t n = { 0 };
    core_loc_t l;
    core_geo_t g; uint32_t gen;
    CHECK(core_loc_nvs_open(&n) == ESP_OK);
    CHECK(core_loc_init(&l, core_loc_nvs_ops(&n)) == CORE_BOOT_EMPTY);
    CHECK(core_loc_setup(&l, fx(HOME_LAT, HOME_LON, 0, true)) == CORE_FIX_SETUP_DONE);

    mock_nvs.fail_set = 1;
    CHECK(core_loc_relocate_explicit(&l, fx(10, 10, 0, true)) == CORE_FIX_STORE_ERROR);
    mock_nvs.fail_set = 0;
    CHECK(core_loc_get_home(&l, &g, &gen) && gen == 1);

    mock_nvs.fail_commit = 1; /* commit fails, nothing persisted */
    CHECK(core_loc_relocate_explicit(&l, fx(10, 10, 0, true)) == CORE_FIX_STORE_ERROR);
    mock_nvs.fail_commit = 0;
    core_loc_nvs_close(&n);
    CHECK(core_loc_nvs_open(&n) == ESP_OK && core_loc_init(&l, core_loc_nvs_ops(&n)) == CORE_BOOT_READY);
    CHECK(core_loc_get_home(&l, &g, &gen) && gen == 1 && g.lat == HOME_LAT);

    mock_nvs.fail_commit = 2; /* data persisted but error reported: uncertain durability */
    CHECK(core_loc_relocate_explicit(&l, fx(11, 11, 0, true)) == CORE_FIX_STORE_ERROR);
    mock_nvs.fail_commit = 0;
    CHECK(core_loc_relocate_explicit(&l, fx(11, 11, 0, true)) == CORE_FIX_UNCHANGED); /* reload adopted it */
    CHECK(core_loc_get_home(&l, &g, &gen) && gen == 2 && g.lat == 11.0);
    CHECK(core_loc_relocate_explicit(&l, fx(12, 12, 0, true)) == CORE_FIX_RELOCATED);
}

static void test_nvs_open_and_ops_guards(void)
{
    mock_nvs_reset();
    core_loc_nvs_t n = { 0 };
    mock_nvs.fail_open = 1;
    CHECK(core_loc_nvs_open(&n) == ESP_FAIL && !n.opened);
    mock_nvs.fail_open = 0;
    CHECK(core_loc_nvs_open(&n) == ESP_OK && n.opened);
    CHECK(core_loc_nvs_open(&n) == ESP_ERR_INVALID_ARG); /* double open */
    CHECK(core_loc_nvs_open(NULL) == ESP_ERR_INVALID_ARG);
    core_loc_nvs_close(&n);
    core_loc_nvs_close(&n); /* idempotent */
    core_loc_nvs_close(NULL);
    core_loc_t l;
    CHECK(core_loc_init(&l, core_loc_nvs_ops(&n)) == CORE_BOOT_ERROR); /* closed handle is an error, not blank */
}

static void test_baseline_v03_key_names_are_readable(void)
{
    /* Same namespace/keys/record layout as baseline/v0.3. Byte-level equivalence with the baseline
     * encoder is proven in test_baseline_compat.c; here we only check key names via the NVS path. */
    uint8_t blob[24];
    core_record_t r = { 32400000, -111200000, 1 };
    CHECK(core_record_encode(&r, blob) == CORE_REC_OK);
    mock_nvs_reset();
    mock_nvs_poke("home0", blob, 24);
    core_loc_nvs_t n = { 0 };
    core_loc_t l;
    core_geo_t g;
    CHECK(core_loc_nvs_open(&n) == ESP_OK && core_loc_init(&l, core_loc_nvs_ops(&n)) == CORE_BOOT_READY);
    CHECK(core_loc_get_home(&l, &g, NULL) && g.lat == 32.4 && g.lon == -111.2);
}

int main(void)
{
    RUN(test_blank_install_setup_then_drift_has_zero_nvs_writes);
    RUN(test_restart_reload_through_nvs);
    RUN(test_nvs_read_error_is_not_blank);
    RUN(test_nvs_malformed_blob_lengths);
    RUN(test_nvs_write_faults);
    RUN(test_nvs_open_and_ops_guards);
    RUN(test_baseline_v03_key_names_are_readable);
    TEST_SUMMARY("core_location_nvs");
}
