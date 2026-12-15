# Grok / Flight Core: altitude filter (feature 2) + find/follow trail (feature 3)

Evidence label: **host** (LVGL simulator, host tests). Stacked on PR #69 (grok/ui-restyle). Review #69 first.

## Done
- Altitude filter: ALL, < 5k, < 10k, 10k-30k and > 30k ft, picked in the legend (tap the range control). Shown in the bottom bar as `RANGE 25 NM  |  ALT < 10k ft`. Persists in NVS key `alt_filter` (u8; absent or invalid means ALL). Emergencies and the followed plane always pass. On-ground counts as 0 ft. Unknown altitude is hidden while a band is active.
- Find: a FIND button in the top bar opens a search screen (callsign, flight number or ICAO hex). The query is normalised to A-Z/0-9, max 8. The next draw resolves it: an exact callsign or hex match wins, otherwise a callsign prefix. If nothing matches, the status shows "Flight X not in range".
- Follow: the found plane is selected, its panel opens, a "FOLLOWING ..." chip appears, and its flown path is drawn as a fading cyan trail under the markers. The trail is a fixed ring of 128 points (`flight_trail`, about 1 KB in main plus 1 KB of projected points in the UI). A point is added when the plane moves 30 m or more, or every 5 s. Closing the panel, tapping the map or picking another plane stops following.
- Contracts appended only: `FLIGHT_UI_ALT_FILTER`, `FLIGHT_UI_FIND`, `flight_ui_view.follow/trail/trail_points`, `FLIGHT_UI_TRAIL_POINTS`, `flight_ui_set_alt_filter()`. Helpers are in `flight_symbol.h` (header-only).

## Tests (host)
- `host_tests/phone/test_symbol.c`: filter band edges, emergency bypass, unknown and ground altitude, query normalisation, exact vs prefix matching, trail dedupe, gap timing, invalid input, ring wrap keeping the newest 128, reset on a new hex, and the size bound.
- Simulator `test_restyle`: altitude pick from the legend and the bottom-bar text, the find panel emitting FLIGHT_UI_FIND "SWA1423", the follow chip and trail rendering, and the chip clearing.
- `host_tests/data/test_dispatch.c`: stub for the new render call.

## Screenshots (host)
reviews/grok/restyle/f-follow-trail.png, c-legend.png (altitude row)

## Next
Feature 5 (SoftAP setup portal) is stacked on this branch.
