#include "flight_symbol.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static void test_alt_find_trail(void)
{
    /* Altitude filter */
    assert(flight_alt_filter_pass(FLIGHT_ALT_ALL, false, 0, false, false));
    assert(flight_alt_filter_pass(FLIGHT_ALT_BELOW_5K, true, 4999, false, false));
    assert(!flight_alt_filter_pass(FLIGHT_ALT_BELOW_5K, true, 5000, false, false));
    assert(flight_alt_filter_pass(FLIGHT_ALT_BELOW_10K, false, 0, true, false));
    assert(!flight_alt_filter_pass(FLIGHT_ALT_BELOW_10K, false, 0, false, false));
    assert(flight_alt_filter_pass(FLIGHT_ALT_10K_30K, true, 10000, false, false));
    assert(flight_alt_filter_pass(FLIGHT_ALT_10K_30K, true, 30000, false, false));
    assert(!flight_alt_filter_pass(FLIGHT_ALT_10K_30K, true, 9999, false, false));
    assert(!flight_alt_filter_pass(FLIGHT_ALT_ABOVE_30K, true, 30000, false, false));
    assert(flight_alt_filter_pass(FLIGHT_ALT_ABOVE_30K, true, 30001, false, false));
    assert(flight_alt_filter_pass(FLIGHT_ALT_ABOVE_30K, true, 1000, false, true)); /* emergency */
    assert(flight_alt_filter_pass(99, false, 0, false, false));
    for (unsigned f = 0; f <= FLIGHT_ALT_FILTER_COUNT; ++f) assert(flight_alt_filter_label(f)[0]);
    /* Find */
    char n[9];
    assert(flight_find_normalize(" swa 1423 ", n) == 7 && !strcmp(n, "SWA1423"));
    assert(flight_find_normalize("ABCDEFGHIJK", n) == 8);
    assert(flight_find_match("swa1423", "SWA1423 ", "a1b2c3") == 2);
    assert(flight_find_match("A1B2C3", "SWA1423", "a1b2c3") == 2);
    assert(flight_find_match("SWA14", "SWA1423", "a1b2c3") == 1);
    assert(flight_find_match("UAL1", "SWA1423", "a1b2c3") == 0);
    assert(flight_find_match("", "SWA1423", "a1b2c3") == 0);
    assert(flight_find_match("SWA", "", "a1b2c3") == 0);
    /* Trail */
    static flight_trail t;
    flight_trail_reset(&t, NULL);
    assert(flight_trail_add(&t, "abcdef", 32.0f, -110.0f, 0));
    assert(!flight_trail_add(&t, "abcdef", 32.0f, -110.0f, 1000));     /* same point */
    assert(!flight_trail_add(&t, "abcdef", 32.0001f, -110.0f, 1000));  /* tiny move, too soon */
    assert(flight_trail_add(&t, "abcdef", 32.0001f, -110.0f, 6000));   /* tiny move, gap elapsed */
    assert(flight_trail_add(&t, "abcdef", 32.01f, -110.0f, 6100));     /* real move */
    assert(t.count == 3);
    assert(!flight_trail_add(&t, "abc", 32.0f, -110.0f, 7000));
    assert(!flight_trail_add(&t, "abcdef", 95.0f, -110.0f, 7000));
    for (unsigned i = 0; i < 3 * FLIGHT_TRAIL_POINTS; ++i)
        assert(flight_trail_add(&t, "abcdef", 30.0f + i * 0.01f, -110.0f, 10000 + i));
    assert(t.count == FLIGHT_TRAIL_POINTS);
    const unsigned oldest = flight_trail_index(&t, 0), newest = flight_trail_index(&t, FLIGHT_TRAIL_POINTS - 1);
    assert(t.lat[newest] > t.lat[oldest]);
    assert(fabsf(t.lat[newest] - (30.0f + (3 * FLIGHT_TRAIL_POINTS - 1) * 0.01f)) < 0.001f);
    assert(flight_trail_add(&t, "123456", 1.0f, 2.0f, 0) && t.count == 1 && !strcmp(t.hex, "123456"));
    assert(sizeof t < 1100);
    puts("altitude filter, find and trail tests passed");
}

int main(void)
{
    struct { const char *c; flight_symbol s; } cases[] = {
        {"A1", FLIGHT_SYMBOL_LIGHT}, {"A2", FLIGHT_SYMBOL_LIGHT}, {"A0", FLIGHT_SYMBOL_LARGE},
        {"A3", FLIGHT_SYMBOL_LARGE}, {"A4", FLIGHT_SYMBOL_LARGE}, {"A5", FLIGHT_SYMBOL_HEAVY},
        {"A6", FLIGHT_SYMBOL_FIGHTER}, {"A7", FLIGHT_SYMBOL_ROTOR}, {"B1", FLIGHT_SYMBOL_GLIDER},
        {"B2", FLIGHT_SYMBOL_GLIDER}, {"B4", FLIGHT_SYMBOL_GLIDER}, {"B6", FLIGHT_SYMBOL_UAV},
        {"B7", FLIGHT_SYMBOL_OBSTACLE}, {"C0", FLIGHT_SYMBOL_GROUND}, {"C2", FLIGHT_SYMBOL_GROUND},
        {"C3", FLIGHT_SYMBOL_OBSTACLE}, {"C4", FLIGHT_SYMBOL_OBSTACLE}, {"B0", FLIGHT_SYMBOL_UNKNOWN},
        {"B5", FLIGHT_SYMBOL_UNKNOWN}, {"D1", FLIGHT_SYMBOL_UNKNOWN}, {"", FLIGHT_SYMBOL_UNKNOWN},
        {"A", FLIGHT_SYMBOL_UNKNOWN}, {"A33", FLIGHT_SYMBOL_UNKNOWN}, {"A8", FLIGHT_SYMBOL_UNKNOWN},
        {NULL, FLIGHT_SYMBOL_UNKNOWN},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; ++i)
        assert(flight_symbol_for_category(cases[i].c) == cases[i].s);
    for (int s = 0; s <= FLIGHT_SYMBOL_COUNT; ++s) assert(flight_symbol_name((flight_symbol)s)[0]);
    assert(flight_squawk_emergency("7700") && flight_squawk_emergency("7600") && flight_squawk_emergency("7500"));
    assert(!flight_squawk_emergency("1200") && !flight_squawk_emergency("") && !flight_squawk_emergency(NULL));

    static flight_alert_state st;
    char out[64];
    bool em;
    flight_alert_input a[3] = {
        {"abc123", "AAL1", "1200", false, true},
        {"def456", "N123", "", false, true},
    };
    /* First scan primes silently. */
    assert(!flight_alert_scan(&st, a, 2, 100, out, sizeof out, &em, FLIGHT_ALERTS_DEFAULT) && !em);
    /* A new eligible aircraft gets a notice for FLIGHT_ALERT_NEW_SHOW_S. */
    a[2] = (flight_alert_input){"0a0b0c", "SWA9", "", false, true};
    const char *t = flight_alert_scan(&st, a, 3, 101, out, sizeof out, &em, FLIGHT_ALERTS_DEFAULT);
    assert(t && !em && strstr(t, "NEW AIRCRAFT") && strstr(t, "SWA9"));
    assert(flight_alert_scan(&st, a, 3, 110, out, sizeof out, &em, FLIGHT_ALERTS_DEFAULT));
    assert(!flight_alert_scan(&st, a, 3, 111, out, sizeof out, &em, FLIGHT_ALERTS_DEFAULT));
    /* A stale (ineligible) newcomer is not announced and not remembered. */
    flight_alert_input stale = {"ffffff", "OLD1", "", false, false};
    assert(!flight_alert_scan(&st, &stale, 1, 112, out, sizeof out, &em, FLIGHT_ALERTS_DEFAULT));
    stale.eligible = true;
    assert(flight_alert_scan(&st, &stale, 1, 113, out, sizeof out, &em, FLIGHT_ALERTS_DEFAULT) && strstr(out, "OLD1"));
    /* Emergency squawk wins and is red; a squawk on a stale record is ignored. */
    a[0].squawk = "7700";
    t = flight_alert_scan(&st, a, 3, 200, out, sizeof out, &em, FLIGHT_ALERTS_DEFAULT);
    assert(t && em && strstr(t, "EMERGENCY") && strstr(t, "AAL1") && strstr(t, "7700"));
    a[0].eligible = false;
    assert(!flight_alert_scan(&st, a, 3, 201, out, sizeof out, &em, FLIGHT_ALERTS_DEFAULT) && !em);
    a[1].emergency_flag = true;
    t = flight_alert_scan(&st, a, 3, 202, out, sizeof out, &em, FLIGHT_ALERTS_DEFAULT);
    assert(t && em && strstr(t, "N123"));
    /* Toggles are independent: a disabled emergency class must not mask an enabled new-aircraft
       notice, and a disabled new class stays silent. */
    {
        static flight_alert_state t2;
        flight_alert_input b[2] = {{"abc123", "AAL1", "7700", false, true}, {"def456", "N123", "", false, true}};
        flight_alert_scan(&t2, b, 1, 10, out, sizeof out, &em, FLIGHT_ALERTS_DEFAULT); /* primes */
        const char *n = flight_alert_scan(&t2, b, 2, 11, out, sizeof out, &em, FLIGHT_ALERTS_NEW);
        assert(n && !em && strstr(n, "NEW AIRCRAFT") && strstr(n, "N123"));
        assert(!flight_alert_scan(&t2, b, 2, 12, out, sizeof out, &em, 0) && !em);
        n = flight_alert_scan(&t2, b, 2, 13, out, sizeof out, &em, FLIGHT_ALERTS_EMERGENCY);
        assert(n && em && strstr(n, "7700"));
        /* The notice ends when its aircraft goes stale, even inside the display window. */
        b[1].eligible = false;
        assert(!flight_alert_scan(&t2, b, 2, 14, out, sizeof out, &em, FLIGHT_ALERTS_NEW));
    }
    /* Bounded memory: more than FLIGHT_ALERT_SEEN IDs wrap without overflow. */
    for (unsigned i = 0; i < 3 * FLIGHT_ALERT_SEEN; ++i) {
        char hex[7];
        snprintf(hex, sizeof hex, "%06x", i + 0x100000);
        flight_alert_input x = {hex, hex, "", false, true};
        flight_alert_scan(&st, &x, 1, 300 + i, out, sizeof out, &em, FLIGHT_ALERTS_DEFAULT);
    }
    assert(st.used == FLIGHT_ALERT_SEEN && st.next < FLIGHT_ALERT_SEEN);
    test_alt_find_trail();
    puts("symbol + alert tests passed");
    return 0;
}
