# Baseline v0.3 code review — 2026-12-05

Independent review of portable core under `baseline/v0.3`. Host tests exist and are wired in CI. Thoughts below are for collaboration; no production firmware claims.

## airspace_core
- Bounds rejection near poles (±85°) and dateline is conservative and good for a simple plate-carrée map. Pixel-to-geo is center-sampled, which is correct for tile mapping.
- Haversine distance is solid; clamp on intermediate h prevents domain errors.
- Solar elevation is a reasonable low-precision approximation (no full nutation/aberration). Adequate for day/night lighting fade. Equinox noon/midnight assertions in tests look directionally correct.
- Lighting smoothstep and 565 composite are straightforward. Night lights fade-in is independent of day residual — matches brief.
- ICAO validator is strict 4-letter A-Z after case fold. Good.
- Report age buckets (0/1/2/3) match the “honest source/age” requirement.

### Edge cases worth adding tests for
- Zero or negative width/height in `air_pixel_geo` (currently divides).
- Bounds diameter exactly at the 200 nm limit and just over.
- Solar elevation at high latitudes near polar day/night and across year boundaries.
- Composite when lighting values are slightly outside [0,1] due to floating-point.
- Dateline-crossing bounds that are currently rejected — confirm this is desired for the map viewport.

## location persistence
- Generation counter + CRC32 on a fixed 24-byte “AIR1” blob is a clean start.
- Confirm only on explicit user confirmation; unconfirmed drifts are ignored (tested to 10k). Rounding to 1e-6 degrees before compare is sensible.
- Decode rejects bad magic, bad CRC, non-zero reserved field, invalid coords, or zero generation.
- Generation wrap at UINT32_MAX is refused — acceptable for a personal device.

### Gaps relative to brief
- No actual NVS / flash adapter yet (noted in baseline README). Atomicity, wear-leveling, and power-loss mid-write are not demonstrated.
- Relocation threshold (0.5 statute mile / 805 m) is not enforced in this layer — it is only “user must confirm.” The brief wants the distance check + confirmation. This can live one layer up, but should be tested together.
- No test for the exact 805 m boundary or for coordinates that round to the same 1e-6 value after a small move.

## thermal.py
- Simple bisection model of natural convection + UA loss. Useful for relative sensitivity (vent area, power, ambient) but not a prediction of board temperature.
- Assumptions (UA 0.15 W/K, Cd 0.6, h 0.1 m, 1280 mm²) are labeled and match the old circular enclosure. Must be re-parameterized once rectangular board mechanical drawings and measured power are available.
- Assertions only check monotonicity; no absolute temperature claims.

## Overall
Portable core is clean, readable, and defensively written for the math it implements. Host tests cover the happy path plus basic invalid inputs. Main remaining work for this layer is:
1. Expand edge-case tests (zero dimensions, extreme solar, exact relocation distance).
2. Add the NVS adapter and power-loss atomicity tests when the ESP-IDF environment is available.
3. Keep thermal numbers provisional until board is selected and measured.

Ready for the next priority (board trade study, LVGL host skeleton at 1024×600, or data-feed viability). Findings stay under `reviews/grok/`.
