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

## Optional LVGL handoff observation

With the same bench option enabled, a second serial record can be paired with
the sampled UI submission by `ui_submit_mono_us`. The record reports two
intervals, `submit_to_next_last_flush_return_us` and
`next_last_flush_callback_us`. The second is measured from the start to the
return of the final flush callback in the refresh. If another production UI
submission intervenes before that refresh, the observation is discarded.
A refresh with no flush produces no observation.

The measurement uses the public LVGL 9.3 display events and
`lv_display_flush_is_last`. LVGL's `call_flush_cb` emits
`LV_EVENT_FLUSH_START` immediately before the configured flush callback and
`LV_EVENT_FLUSH_FINISH` after it returns. Neither event replaces the ESP-LVGL
port's DSI callback or interrupt handler. The Waveshare 7B BSP's submission
lock and the LVGL timer task both use the ESP-LVGL port mutex. The event
only saves timestamps under that lock. Serial logging occurs later, outside
the lock.

The second record represents a following refresh callback handoff. A refresh
can include unrelated widget or animation updates, and LVGL does not report
which aircraft snapshot the callback's pixels represent. This measurement
ends at software callback return. DPI transfer acknowledgments and physical
panel scanout are separate. The host fixture uses actual LVGL display events
with small partial buffers and a deterministic fixture clock, so it verifies
the observed event ordering and cancellation, not Waveshare panel timing.

**HOST**: `ctest --test-dir /tmp/flight-freshness-flush-ui --output-on-failure`
passed the production SDL touch workflow and the LVGL flush fixture. The
portable data suite also passed. **TARGET compile**: production `main.c`
compiled on early and rev3 with the diagnostic on and off. A full bench link
and Waveshare execution with the option enabled remain separate evidence.
