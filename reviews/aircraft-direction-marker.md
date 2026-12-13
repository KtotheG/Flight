# Aircraft direction markers

UI stack based on parser PR #39 at `0b47c397e9bbfc319d870d9136a9bc1d20fba9a3`.
An arrow is centered on the projected position on the north-up map. It uses
true heading when available, or ground track otherwise. A nondirectional dot
and the same callsign appear when neither bearing is known. A known 0° still
points north. No magnetic-heading substitution, position interpolation,
change to source timestamps, or traffic polling change is part of this patch.

## Verification

- **HOST**: SDL `touch_workflow` passed after a full build with LVGL 9.3.0 at
  1024 × 600. It checks actual pixels for east, south, north,
  west, 359.8° wrapping to north, and neutral dots after invalid or missing
  direction. The test changes directions at the same position and uses the
  same marker slot, including valid-to-unknown. The complete pointer workflow
  also passed when invoked with the documented native-resolution photo fixture.
- **HOST**: `CJSON_DIR=/workspace/flight-cjson bash host_tests/data/run_tests.sh`
  passed with LeakSanitizer disabled for the sandbox. Data-bearing parsing,
  position age, cache, retry and dispatch regressions ran.
- **Target compilation**: recompiled the firmware view, UI component and data
  parser translation units for both early and rev3 using the existing ESP-IDF
  5.4.5 profile compilation databases with matching dependency lock. This does
  not establish a linked target image or emulator boot for this change.

## Integration boundaries

This branch does not change PR #28 or #36. Preserve PR #28's selection,
inspector, slot reuse and expiry rules while carrying the direction fields
in its projected track initializer. The inspector should label true heading
and ground track separately. Retain PR #36's actual raster/fallback clipping
rules rather than the older mode-based check in this stack. Re-run SDL pixel
and pointer tests and exact-head early/rev3 firmware jobs after reconciliation.
