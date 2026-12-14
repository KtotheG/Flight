# Grok / Flight Core: UI restyle (feature 1) + visual alerts (feature 4), PR #69

Evidence label: **host** (LVGL 9.3 SDL simulator on the box and GitHub CI). Nothing here is emulator, live or physical.

## Done
- Navy/cyan chrome, one font (LVGL default Montserrat) everywhere.
- Top bar: title, ALERT / EMRG / WX toggles, range control (opens the symbol legend), settings.
- Bottom status bar: Wi-Fi + IP (`flight_wifi_ip()`), time since the last aircraft snapshot, clock (UTC, labelled, because the device has no time-zone data yet), range.
- Range rings with N/E/S/W and per-ring distance labels.
- Aircraft symbols by ADS-B emitter category (`flight_symbol.h`): light, large, heavy, fighter, rotorcraft, glider/balloon, UAV, ground vehicle, obstruction/space. Unknown keeps the original silhouette. Noses still follow ground track (falling back to heading). Emergencies are drawn red.
- Legend screen (tap the range control). It also has the range preset buttons.
- **Keith's rule:** the map is full width by default. Tapping a plane opens the details panel, and tapping empty map closes it (`map_clicked`). The panel still moves to the side away from the selected plane (existing behaviour, so it never covers the plane).
- Feature 4: `flight_alert_scan()` raises a new-aircraft notice (10 s, first scan after boot primes silently) and a red emergency banner for 7500/7600/7700 or the provider emergency flag. It is gated by `flight_aircraft_alert_eligible` (fresh position only), with a bounded 128-ID memory. The ALERT/EMRG toggles persist in NVS key `alerts` (u8; absent means both on).
- Parser: `flight_aircraft.category` from readsb `category` (A0-D7, else "").

## Shared contracts (backward compatible, appended only)
- `flight_ui_track`: `category`, `emergency`. `flight_ui_view`: `wifi`, `updated`, `clock`, `alert`, `alert_emergency`. NULL or zero keeps the old behaviour.
- `flight_ui_action`: `FLIGHT_UI_ALERTS` appended after `FLIGHT_UI_RING_RGB`. New `flight_ui_set_alerts()`.
- `flight_aircraft.category` appended. `network.h`: `flight_wifi_ip()` added.
- Simulator test: the radar-caption lookup index moved from -4 to -8 (four chrome objects appended to root).

## Tests (host)
- `host_tests/phone/test_symbol.c`: category mapping, squawk codes, alert priming, new notice timeout, stale gating, emergency priority, bounded memory. Run from `host_tests/phone/run_tests.sh`.
- `host_tests/data`: category parse (valid kept, malformed dropped). Fixture updated.
- `host_tests/ui/simulator.c` `test_restyle`: full-width default, tap-to-open, empty-map close (and no emit without a selection), legend open, range preset from the legend, alert toggles, emergency banner on and hidden by EMRG off, bottom bar text.
- Box: simulator ctest PASS, data PASS, phone PASS. GitHub CI on the head: see the PR checks.

## Screenshots (host simulator, 1024x600, radar mode, synthetic traffic)
reviews/grok/restyle/a-full-map.png, b-plane-selected.png, c-legend.png, d-emergency-banner.png

## Blocked / pending
- Flash and PSRAM headroom: the MSI order B-RS (Flight-Runner, workflow grok-b-rs.yml) builds early+rev3 and records `idf.py size` plus factory-partition headroom. Results are not in yet. The new static RAM is small: alert state about 1 KB, plus 10 inputs x 64 tracks of pointers.
- (e) The setup-portal screenshot belongs to feature 5 (not started).

## Next
Feature 2 (altitude filter + NVS), feature 3 (find/follow with a bounded trail), feature 5 (SoftAP captive portal), feature 6 (the WX toggle already drives the existing free RainViewer layer, off by default).
