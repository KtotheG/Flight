#ifndef FLIGHT_FRESHNESS_FLUSH_H
#define FLIGHT_FRESHNESS_FLUSH_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int64_t submitted_us;
    int64_t last_callback_started_us;
    int64_t last_callback_returned_us;
} flight_flush_observation;

typedef struct {
    int64_t pending_submission_us;
    int64_t callback_start_us;
    flight_flush_observation completed;
} flight_flush_tracker;

/* Call on each production UI submission. Zero means the new submission is
   not sampled and supersedes any pending observation. */
static inline void flight_flush_arm(flight_flush_tracker *tracker, int64_t submitted_us)
{
    tracker->pending_submission_us = submitted_us;
    tracker->callback_start_us = 0;
}

static inline void flight_flush_start(flight_flush_tracker *tracker, int64_t now_us)
{
    if (tracker->pending_submission_us > 0 && now_us >= tracker->pending_submission_us)
        tracker->callback_start_us = now_us;
}

static inline void flight_flush_finish(flight_flush_tracker *tracker, int64_t now_us)
{
    if (!tracker->callback_start_us || now_us < tracker->callback_start_us) return;
    tracker->completed = (flight_flush_observation){
        .submitted_us = tracker->pending_submission_us,
        .last_callback_started_us = tracker->callback_start_us,
        .last_callback_returned_us = now_us,
    };
    flight_flush_arm(tracker, 0);
}

static inline bool flight_flush_take(flight_flush_tracker *tracker, flight_flush_observation *out)
{
    if (!tracker->completed.submitted_us) return false;
    *out = tracker->completed;
    tracker->completed.submitted_us = 0;
    return true;
}

#endif
