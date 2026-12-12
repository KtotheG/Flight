#include "flight_companion.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    flight_companion state = {0};
    for (int i = 0; i < 30; ++i)
        assert(!flight_companion_sample(&state, i * 5000, false, true));
    assert(!flight_companion_sample(&state, 151000, true, false));
    /* A quick API error breaks the consecutive timeout streak. */
    assert(!flight_companion_sample(&state, 160000, false, true));
    assert(!flight_companion_sample(&state, 170000, false, true));
    assert(!flight_companion_sample(&state, 171000, false, false));
    assert(!flight_companion_sample(&state, 181000, false, true));
    assert(!flight_companion_sample(&state, 191000, false, true));
    assert(flight_companion_sample(&state, 201000, false, true));
    assert(!flight_companion_sample(&state, 206000, true, false));
    /* After exhausting the restart budget another outage cannot form a reset loop. */
    state = (flight_companion){.locked = true};
    assert(!flight_companion_sample(&state, 1000, true, false));
    for (int i = 1; i <= 10; ++i)
        assert(!flight_companion_sample(&state, i * 10000, false, true));
    for (int i = 0; i < 120; ++i)
        assert(!flight_companion_sample(&state, 110000 + i * 5000, true, false));
    assert(state.locked);
    assert(!flight_companion_sample(&state, 710000, true, false));
    assert(!state.locked);
    assert(flight_companion_rearmed(&state));
    state = (flight_companion){.locked = true};
    assert(!flight_companion_sample(&state, 5000, true, false));
    assert(!flight_companion_sample(&state, 605000, true, false));
    assert(state.locked && !flight_companion_rearmed(&state));
    for (int i = 1; i <= 120; ++i) {
        assert(!flight_companion_sample(&state, 605000 + i * 5000, true, false));
        assert(state.locked == (i < 120));
    }
    assert(!flight_companion_sample(&state, 1215000, false, true));
    assert(!flight_companion_rearmed(&state));
    assert(!flight_companion_sample(&state, 1225000, false, true));
    assert(flight_companion_sample(&state, 1235000, false, true));
    puts("Companion startup, intermittent failures, outage and recovery lock passed");
}
