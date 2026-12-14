#include "flight_symbol.h"
#include <assert.h>
#include <stdio.h>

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
    assert(!flight_alert_scan(&st, a, 2, 100, out, sizeof out, &em) && !em);
    /* A new eligible aircraft gets a notice for FLIGHT_ALERT_NEW_SHOW_S. */
    a[2] = (flight_alert_input){"0a0b0c", "SWA9", "", false, true};
    const char *t = flight_alert_scan(&st, a, 3, 101, out, sizeof out, &em);
    assert(t && !em && strstr(t, "NEW AIRCRAFT") && strstr(t, "SWA9"));
    assert(flight_alert_scan(&st, a, 3, 110, out, sizeof out, &em));
    assert(!flight_alert_scan(&st, a, 3, 111, out, sizeof out, &em));
    /* A stale (ineligible) newcomer is not announced and not remembered. */
    flight_alert_input stale = {"ffffff", "OLD1", "", false, false};
    assert(!flight_alert_scan(&st, &stale, 1, 112, out, sizeof out, &em));
    stale.eligible = true;
    assert(flight_alert_scan(&st, &stale, 1, 113, out, sizeof out, &em) && strstr(out, "OLD1"));
    /* Emergency squawk wins and is red; a squawk on a stale record is ignored. */
    a[0].squawk = "7700";
    t = flight_alert_scan(&st, a, 3, 200, out, sizeof out, &em);
    assert(t && em && strstr(t, "EMERGENCY") && strstr(t, "AAL1") && strstr(t, "7700"));
    a[0].eligible = false;
    assert(!flight_alert_scan(&st, a, 3, 201, out, sizeof out, &em) && !em);
    a[1].emergency_flag = true;
    t = flight_alert_scan(&st, a, 3, 202, out, sizeof out, &em);
    assert(t && em && strstr(t, "N123"));
    /* Bounded memory: more than FLIGHT_ALERT_SEEN IDs wrap without overflow. */
    for (unsigned i = 0; i < 3 * FLIGHT_ALERT_SEEN; ++i) {
        char hex[7];
        snprintf(hex, sizeof hex, "%06x", i + 0x100000);
        flight_alert_input x = {hex, hex, "", false, true};
        flight_alert_scan(&st, &x, 1, 300 + i, out, sizeof out, &em);
    }
    assert(st.used == FLIGHT_ALERT_SEEN && st.next < FLIGHT_ALERT_SEEN);
    puts("symbol + alert tests passed");
    return 0;
}
