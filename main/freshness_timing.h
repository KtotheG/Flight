#ifndef FLIGHT_FRESHNESS_TIMING_H
#define FLIGHT_FRESHNESS_TIMING_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int64_t https_started_us;
    int64_t received_us;
    int64_t published_us;
} flight_freshness_marks;

typedef struct {
    int64_t previous_ui_submit_us;
    int64_t last_submitted_receipt_us;
    int64_t previous_snapshot_submit_us;
    int64_t last_log_us;
} flight_freshness_tracker;

typedef struct {
    int64_t https_us;
    int64_t receipt_to_publication_us;
    int64_t publication_to_ui_submit_us;
    int64_t ui_submit_interval_us;
    int64_t snapshot_submit_interval_us;
} flight_freshness_sample;

/* Called after successful UI submissions. Skipped samples still advance
   the trackers so the reported intervals are not biased by the log throttle.
   A negative interval indicates there is no previous comparable submission. */
static inline bool flight_freshness_observe(flight_freshness_tracker *tracker,
                                            flight_freshness_marks marks,
                                            int64_t submitted_us,
                                            flight_freshness_sample *sample)
{
    if (submitted_us <= tracker->previous_ui_submit_us) return false;
    int64_t previous_ui = tracker->previous_ui_submit_us;
    tracker->previous_ui_submit_us = submitted_us;
    if (marks.https_started_us < 0 || marks.received_us <= 0 ||
        marks.received_us < marks.https_started_us || marks.published_us < marks.received_us ||
        marks.published_us > submitted_us ||
        marks.received_us <= tracker->last_submitted_receipt_us)
        return false;

    int64_t previous_snapshot = tracker->previous_snapshot_submit_us;
    tracker->previous_snapshot_submit_us = submitted_us;
    tracker->last_submitted_receipt_us = marks.received_us;
    if (tracker->last_log_us && submitted_us - tracker->last_log_us < INT64_C(30000000))
        return false;
    tracker->last_log_us = submitted_us;
    *sample = (flight_freshness_sample){
        .https_us = marks.received_us - marks.https_started_us,
        .receipt_to_publication_us = marks.published_us - marks.received_us,
        .publication_to_ui_submit_us = submitted_us - marks.published_us,
        .ui_submit_interval_us = previous_ui ? submitted_us - previous_ui : -1,
        .snapshot_submit_interval_us = previous_snapshot ? submitted_us - previous_snapshot : -1,
    };
    return true;
}

#endif
