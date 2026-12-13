# Aircraft freshness telemetry

For a bench image, enable `CONFIG_FLIGHT_FRESHNESS_TELEMETRY=y` under
**Flight diagnostics** in ESP-IDF menuconfig or in a bench-only defaults
overlay. The standard firmware leaves this disabled.

The serial `flight_timing` record samples the first production UI submission
of a matching snapshot, at most once every 30 seconds. It does not log aircraft
identifiers, positions, or request URLs. A previous-range snapshot or a
replay keeping an old receipt anchor does not generate an extra observation.

| Field | Clock or source |
| --- | --- |
| `oldest_provider_age_ms` | Largest provider `seen_pos` among retained snapshot positions presented to the UI. This is age at provider snapshot time. An empty snapshot reports −1. |
| `https_us` | Entire HTTPS exchange through local receipt of the response body. Includes connection establishment as needed, request transport and server time. |
| `receipt_to_publication_us` | Local body receipt to accepted publication under the traffic lock. Includes decode, filter/sort, quota processing if applicable, and lock wait. |
| `publication_to_ui_submit_us` | Publication to the return of the first matching production render call, sampled at the display lock. |
| `ui_submit_interval_us` | Gap from the immediately previous successful UI submission, including routine redraws. |
| `snapshot_submit_interval_us` | Gap from first submission of the preceding snapshot observed on the UI path. This can include coalesced updates. |

An interval of −1 indicates that no previous comparable submission was
observed. UI submission occurs before LVGL/display flush. The serial record
does not measure one-way network time, flush completion or pixels reaching
the physical display. Do not add the whole HTTPS round trip to provider age
and present it as an exact source-to-display latency.

## Verification

- **HOST**: `ASAN_OPTIONS=detect_leaks=0 CJSON_DIR=/workspace/flight-cjson bash host_tests/data/run_tests.sh`
  passed. The deterministic clock cases cover phase ordering, first submission,
  duplicates, an absent snapshot, out-of-order inputs and differentiated
  cadence after rate-limited records.
- **TARGET compile**: recompiled production `main.c` against the ESP-IDF 5.4.5
  early and rev3 compilation databases with telemetry set to both 0 and 1.
  This compiles both branches of the option. Full firmware CI builds the
  release default; no target timing values were collected in this run.
