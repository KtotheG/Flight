#include "freshness_timing.h"

#include <assert.h>
#include <stdio.h>

int main(void)
{
    flight_freshness_tracker tracker = {0};
    flight_freshness_sample sample;
    const flight_freshness_marks first = {100000, 400000, 450000};
    assert(flight_freshness_observe(&tracker, first, 480000, &sample));
    assert(sample.https_us == 300000);
    assert(sample.receipt_to_publication_us == 50000);
    assert(sample.publication_to_ui_submit_us == 30000);
    assert(sample.ui_submit_interval_us == -1);
    assert(sample.snapshot_submit_interval_us == -1);

    assert(!flight_freshness_observe(&tracker, first, 500000, &sample));
    assert(!flight_freshness_observe(&tracker, (flight_freshness_marks){1000, 0, 750000}, 1000000, &sample));
    assert(!flight_freshness_observe(&tracker, (flight_freshness_marks){1500000, 2500000, 2000000}, 3000000, &sample));
    assert(!flight_freshness_observe(&tracker, (flight_freshness_marks){1500000, 2000000, 4500000}, 4000000, &sample));

    /* A real, first submission skipped by the throttle still counts toward
       the snapshot cadence. Its later redraw is not a new observation. */
    const flight_freshness_marks skipped = {28100000, 28400000, 28500000};
    assert(!flight_freshness_observe(&tracker, skipped, 29000000, &sample));
    assert(!flight_freshness_observe(&tracker, skipped, 30500000, &sample));

    const flight_freshness_marks next = {31000000, 31200000, 31320000};
    assert(flight_freshness_observe(&tracker, next, 31520000, &sample));
    assert(sample.https_us == 200000);
    assert(sample.receipt_to_publication_us == 120000);
    assert(sample.publication_to_ui_submit_us == 200000);
    assert(sample.ui_submit_interval_us == 1020000);
    assert(sample.snapshot_submit_interval_us == 2520000);

    assert(!flight_freshness_observe(&tracker, first, 62000000, &sample));
    assert(!flight_freshness_observe(&tracker, (flight_freshness_marks){61000000, 62000000, 63000000}, 61999999, &sample));
    assert(!flight_freshness_observe(&tracker, next, 62500000, &sample));
    puts("Aircraft freshness timing passed: ordering, duplicates, rate limit, and separate cadences");
}
