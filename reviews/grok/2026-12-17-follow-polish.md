# FC-26 follow polish (Grok, 2026-12-17)

Branch `grok/follow-polish` from `codex/integration` @ `80bada81`. Host and simulator evidence only (no 7B hardware yet).

## 1. Details panel flicker in follow mode

**Root cause.** `render_detail()` picked the panel side from the followed marker's
*instantaneous* screen x. In follow mode the feed moves the plane once per second and the
camera eases toward it, so for 4 to 8 frames after every update the marker overlapped the
right-hand panel column (x + 94 > 620) and the panel jumped to the left, then back once the
camera caught up. In the PR #75 video (`follow-camera.mp4`), the panel flipped right/left
every second from t = 3 s to 13 s.

**Fix.** While following, the side is locked: keep the current side, and a newly followed
selection takes the default right-hand side. The followed marker settles at the screen
centre, clear of either panel, so no side change is ever needed during follow.

**Regression.** `test_follow_panel_steady` (simulator `--test`) follows a plane that jumps
every second for 300 frames. The panel must stay visible and on one side, and its inner pixels
(inset by the 8 px corner radius) must be identical for 270 frames. With the fix reverted,
the test fails with "detail panel changed side 19 times".

## 2. Weather radar, sectional, and Open-Meteo/METAR filled while following

- `flight_map_offset(home, east, north)` builds a viewport translated from home with the
  *same* Mercator scale (half_height), so a layer fetched for it is an exact translation of the
  home projection. `flight_map_anchor_of` recovers the anchor, and `flight_view_anchored_shift`
  places it at a whole-pixel offset from the basemap.
- `flight_layer_anchor_update` anchors on the camera target, which is the followed plane.
  Rasters recentre after 0.2 radius (60 px), and the Open-Meteo/METAR samples after
  1.0 radius, rate-limited to 2 min because the grid already carries a one-screen margin.
  An "exact" recentre every 20 s removes any remaining strip once the view settles. When
  follow ends, the anchor snaps back to home.
- **Sectional:** two PSRAM slots. A pinned HOME composite makes the return home instant
  with no refetch, and an AWAY composite holds the latest anchor. The UI shows the slot that
  leaves the smaller uncovered strip, at that slot's own anchor, and the previous composite
  stays on screen until the new one lands. Memory is 2.4 MB at home and 4.8 MB while
  following, and the AWAY slot is released once back home. The worst case is 2 slots, 2
  retired buffers, and 1 in-flight buffer. Each replaced buffer is freed one locked pass later.
- **Rain:** fetched for the anchored viewport through the existing front/back buffers,
  published with `view->rain_anchor_*`. No extra memory.
- **Open-Meteo / METAR:** fetched for the anchored viewport. Samples are shifted back to
  home-relative coordinates, so they keep panning through `flight_view_project()`.

**Tests (ASan/UBSan):**
- `test_follow_view` covers offset round trips, sub-pixel geo equivalence, anchor policy,
  old-to-new hand-over continuity, and a 60 s follow coverage simulation (gap 0 once settled).
- `test_sectional` checks that anchored plans equal the home plan shifted by exactly the
  anchor's pixels. It also covers the follow state machine: pinned home, in-place recentre,
  late results, exact recentre, return home with no fetch, AWAY release, range change, and
  no leaks.
- `radar/test.c` checks anchored rain plan alignment.
- Simulator `test_follow_anchored_layers` checks that the rain and sectional objects sit at
  the anchored shift for every anchor and frame and return to (0, 0) at home.

**Known limit.** When follow ends, the camera eases home in about 1 s. For views between the
far anchor and home, neither composite covers the whole screen, so a strip of basemap can
show for a few frames. With the very fast simulated plane in the demo video
(0.28 radius/s, about 20 times a real jet at 25 NM), the leading edge can trail by a few
pixels between recentres.

## Evidence
- Video: `follow-polish.mp4` (18 s, 1024×600, host simulator). The sectional is a mosaic of
  live FAA VFR Sectional tiles (zoom 9, fetched 2026-12-17). Rain and wind are synthetic, and
  the airports come from a live METAR fixture.
- Panel inner pixels in that video changed in 0 of 300 follow frames.

## Greptile review of 6d2178ed (3/5): fixes
- P1 radar restarts: `flight_radar_building()` reports a part-downloaded composite. The rain layer keeps requesting that viewport until it publishes or fails, then moves to the latest anchor. This is tested in radar/test.c.
- P1 home chart missing: after the wanted (away) chart is held, the sectional also fetches the home chart if no slot holds it. This is tested with Sectional turned on while following far away, then stopping follow offline.
- P2 near-home exact recentre: exact recentres no longer snap back to (0, 0), so a settled near-home view clears to a 0 px gap. This is tested.
- P2 backoff across anchors: the sectional failure backoff now applies to every anchor of the same home. This is tested with 5 anchor changes inside the 120 s wait.
