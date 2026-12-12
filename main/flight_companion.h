#ifndef FLIGHT_COMPANION_H
#define FLIGHT_COMPANION_H

#include <stdbool.h>
#include <stdint.h>

/* Only a previously responsive local ESP-Hosted link can request recovery.
 * AP association, DNS, WAN and provider failures are deliberately not inputs. */
typedef struct {
    bool seen_reply;
    bool locked;
    unsigned timeouts;
    int64_t healthy_since_ms;
    int64_t last_reply_ms;
} flight_companion;

static inline bool flight_companion_rearmed(const flight_companion *state)
{
    return state->healthy_since_ms > 0 &&
           state->last_reply_ms - state->healthy_since_ms >= 600000;
}

static inline bool flight_companion_sample(flight_companion *state, int64_t now_ms,
                                           bool replied, bool timed_out)
{
    if (replied) {
        state->seen_reply = true;
        state->timeouts = 0;
        /* A stalled monitor is not evidence of continuous health. Allow
         * the 5 s poll delay and up to one 5 s RPC deadline. */
        if (!state->healthy_since_ms || now_ms <= state->last_reply_ms ||
            now_ms - state->last_reply_ms > 10000)
            state->healthy_since_ms = now_ms;
        state->last_reply_ms = now_ms;
        if (flight_companion_rearmed(state)) state->locked = false;
        return false;
    }
    state->healthy_since_ms = 0;
    if (!state->seen_reply || !timed_out) {
        state->timeouts = 0;
        return false;
    }
    if (state->timeouts < 3) ++state->timeouts;
    return !state->locked && state->timeouts == 3;
}
#endif
