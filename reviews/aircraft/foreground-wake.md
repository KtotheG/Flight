# Foreground dispatch after aircraft publication

Issue #1 handoff 7657438764. On 6e1fd52 the display may capture the
previous aircraft snapshot, then receive a fresh one while drawing or
checking SD storage. The wake was retained but a blocking foreground
request could start before the next draw. Running the new assertion
against the old dispatch with a simulated pending wake reproduced the
unexpected foreground call.

The guard checks the command queue and binary wake without consuming
either. It defers new foreground exchanges on an observed wake, including
after cache lookup, leaving download retry deadlines intact. The aircraft
provider scheduler, quota, retry logic and position-age rules are unchanged.

Ran `CJSON_DIR=/workspace/flight-tools/cjson bash host_tests/data/run_tests.sh`
on the patch over 6e1fd52 and on the same patch over combined tree
24ce72d742a3f0f28134f976b95913753a843c64. Both passed. Host tests extract
production code and simulate 512 combinations over six iterations,
including display contention, injected post-snapshot and storage wakes,
and deferred weather service. The image cache test verifies that a wake
inside the storage lookup defers both downloads and preserves retry
deadlines. It also exercises the missing-semaphore fallback.

A wake after the check or during an active request can still wait.
These are scheduling tests, not a measurement of provider cadence or
physical display age. Sustained 3–5 second acceptance remains open.
