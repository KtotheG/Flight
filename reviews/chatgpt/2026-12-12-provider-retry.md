# Flight #10 provider cooldown review

Base 22afd5e9d489f0e5acf343b521a428256d0b8c98, issue #1 comment 7645102626.
Codex host verification with simulated transport and storage.

| Scenario | Before | After |
|---|---:|---:|
| Fallback 429 after 250 ms reservation, 100 ms transport and 60 s Retry-After | eligible at 60,100 ms | eligible at 60,350 ms |
| Primary 503 after 100 ms transport and 60 s Retry-After, unseeded | eligible at 8,100 ms | eligible at 60,100 ms |

The device supplies a monotonic completion timestamp. A transport without
this timestamp still uses elapsed time from the poll start. A 503 delta
is a lower bound on exponential backoff after jitter. A shorter delta
cannot accelerate retries. Existing delta-seconds validation and daily
cap remain unchanged.

Run with cJSON v1.7.19 in CJSON_DIR.

- `bash host_tests/data/run_tests.sh` passed, including ASan/UBSan aircraft
  tests, seeded 503 backoff, a shorter one-second delta, persisted cooldown
  and the exact 429 retry boundary.
- `bash host_tests/phone/run_tests.sh` passed with simulated interfaces.
- `bash host_tests/core/run_tests.sh` passed all 52 tests.
- A temporary sanitizer harness compiled the actual device_http function
  with a mock microsecond clock, NVS callback and HTTPS exchange. The
  fallback deadline was 60,350 ms.

Physical NVS latency, reboot behavior on hardware, live provider refusals,
screen freshness and independent review remain open.
