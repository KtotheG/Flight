# Night composite for the night map (grok/map-night-composite)

Status: implemented, host + ESP-IDF builds pass. Not merged; needs independent review.
Stacked on #64 `grok/map-night-smooth` (dd04aaa0), which is stacked on #63 `grok/map-fallback-basemap` (976efacb).

## Problem
The owner said the night view looks very blurry. At night the old path put a black overlay (darkness up to 237/255, about 93 %)
over the sharp 10 m/px Sentinel-2 day photo and added the ~500 m/px VIIRS lights on top. The terrain detail was crushed,
so only the soft glow was left.

## Change
- Night and twilight are rendered at runtime from assets already stored. No new stored image, no flash budget change.
- Day photo: mild 5x5 unsharp mask, 55 % saturation, gain 0.40, deep-blue tint (R 0.72, G 0.86, B 1.25) plus lift (2, 5, 14).
- Mix: day blended toward that night picture by t = sqrt(min(darkness, 237) / 237). Twilight therefore sits between day and night.
- Glow: the smoothed VIIRS buffer from #64 is added at lights_opacity * 45 %.
- The composite goes into one 1024x600 XRGB8888 buffer and replaces the photo source. The black overlay and the separate lights layer are hidden while it is shown.
- It is rebuilt only when the photo, the lights, darkness or lights opacity change.
- Fallback: if the decode or an allocation fails, or the lights could not be smoothed, the previous #64 rendering is kept.
- No NVS/settings, main, workflow or stored asset changes.

## PSRAM (calculated, not measured on hardware)
- Persistent: composite buffer 1024*600*4 = 2,457,600 B, plus the existing #64 lights buffer of the same size.
- Transient during a rebuild: 3 packed RGB scratch buffers, 3 * 1,843,200 = 5,529,600 B, freed right after.
- Peak extra while rebuilding: about 8.0 MB. Steady-state extra: about 2.46 MB.

## Evidence (host simulator only, Tucson fixtures; nothing run on hardware)
- Host simulator ctest: 2/2 passed. Radar host tests passed.
- New test: a synthetic day image with a hard edge (step 160), rendered at full night (darkness 237).
  - The edge step on screen is 60 with the composite. The dark side is R 15 / B 37, so it is dim and blue.
  - Negative control: the same test compiled against #64's flight_ui.c fails with step 11.
  - The test also checks that the plain day photo comes back when darkness returns to 0.
  - Limit: the test uses no lights layer, because #64 only smooths file sources.
- ESP-IDF 5.4.5 esp32p4 builds: default and rev3 defaults both completed, with no flight_ui warnings.
- Simulator screenshots, mini harness with the real flight_ui.c. The #64 renders are byte-identical to grok-map-fixes/after.
  - Mean gradient magnitude outside the UI overlays, as a sharpness proxy:
    - night 25 NM: #64 5.7, composite 64.3
    - night 50 NM: #64 5.9, composite 53.2
    - twilight 25 NM: #64 17.7, composite 82.3
- Side-by-sides: /workspace/flight-shots/grok-night-composite/side-by-side/sim-*.png

## Not measured
- Physical 7B, PSRAM heap on device, rebuild time on device, Phoenix fixtures.

## Review fixes after HOLD on e93e6efd (review comment 7706557167)

Done (host only):
- Teardown use-after-free: `flight_ui_destroy` now calls `release_night` before `lv_obj_delete(ui->root)`, so the photo object is still alive when the composite is detached.
- Test stack-use-after-scope: the edge test's `edge_dsc` is now `static`.
- Failure latch: a failed build is remembered together with its photo, lights, darkness and lights opacity. It is not retried until one of those inputs changes. Until then the #64 path is used.
- Partial decode: `decode_bgr` zeroes the scratch and records which pixels the incremental JPEG decoder wrote. If any pixel is missing, the decode is rejected and the #64 path is used.
- New host tests:
  - Failure latch: a truncated 1024x600 JPEG (embedded fixture) gets 1 build attempt over 5 renders, then exactly 1 more after the darkness changes. The photo widget falls back to the file source.
  - Teardown: a second UI is destroyed while its night composite buffer is live.
- CI: added one job, `simulator-sanitizers`, to `.github/workflows/flight-integration.yml`. It builds the simulator with ASAN+UBSAN and runs ctest and the radar regressions. No other workflow change.

Evidence (host):
- ASAN+UBSAN simulator (`detect_leaks=1`): `--test` passes and ctest passes 2/2. The radar regressions pass under sanitizers.
- Negative control: e93e6efd built with ASAN fails with `stack-use-after-scope`.
- Plain build: ctest passes 2/2.
- The simulator day, twilight, night 25 NM and night 50 NM frames are byte-identical to the 60a061b7 renders.
- ESP-IDF 5.4.5 esp32p4 build completed.

Not measured: device PSRAM and timing, physical 7B.
