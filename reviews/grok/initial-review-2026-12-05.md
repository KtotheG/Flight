# Independent Grok review — 2026-12-05

Read GROK_PROJECT_BRIEF.md and GROK_ENGINEERING_HANDOFF.md. Baseline v0.3 portable core recovered in Flight; host CI workflow present. Findings below are independent; assumptions labeled. No purchases, no trading-bot changes, no secrets.

## Baseline status (verified via repo contents)
- Portable core (airspace_core, location, thermal.py) present under baseline/v0.3.
- GitHub Actions host-tests.yml runs GCC -std=c11 -Wall -Wextra -Werror -fsanitize=undefined on core/location tests + thermal.py. (Not yet observed running; status unconfirmed until Actions log.)
- README notes old square bounds, missing NVS adapter and production integrations.
- Thermal model is simplified natural-convection approximation (UA 0.15 W/K, Cd 0.6, h 0.1 m, 1280 mm² vents); not measured board power.

## Challenges / gaps
1. **Display & board decision**: Brief now prioritizes 7-inch rectangular ESP32-P4 (provisional Waveshare 7B, 1024×600) over earlier circular 4-inch. Baseline tests and thermal model still assume circular/square. Need board trade study (Waveshare 7B vs Guition/Elecrow/higher-res) with exact BSP, resolution, power, PSRAM, SD, price, availability before freezing enclosure or UI.
2. **Location persistence**: air_location_encode/decode uses fixed 24-byte blob. No NVS/flash adapter yet. Must guarantee atomic writes, generation counter, restart/network/update survival, and 0.5 mi (805 m) relocation threshold with explicit confirmation. Zero-dimension, dateline, polar, and extreme timestamp edge cases untested in visible code.
3. **Data sources (unvalidated candidates)**:
   - Aircraft: adsbfi/opendata (free, rate limits unknown).
   - Imagery: USGS NAIP + NASA Black Marble / GIBS (licensing/cache rights for offline use must be confirmed).
   - Weather: aviationweather.gov + atisrelay.com (ATIS/ASOS/AWOS availability and honest age labeling required).
   Distinguish unavailable vs stale; never invent reports.
4. **Toolchain / CI**: Host tests are a start. Full ESP-IDF P4 build, LVGL 9 host simulator (shared production callbacks, 1024×600 landscape), and emulator coverage (esp-emulator, Wokwi, ESP-EMU) still missing. Memory budget for tile cache + TLS + concurrent Wi-Fi/SD at 1024×600 unestimated.
5. **Thermal**: Passive only by default (no extra sensors/fans). Model must be re-run for rectangular board mechanical drawings and actual measured power once available. Current numbers are for old circular assumptions.

## Proposed next concrete steps (parallel, low-risk)
- Post board comparison table (exact SKUs, BSP links, resolution, measured/typical power, all-in cost under $125) in reviews/grok/board-trade-study.md.
- Expand host tests for location edge cases (dateline wrap, polar, zero size, extreme times, corrupted blob) and solar elevation accuracy.
- Add LVGL 9 SDL host skeleton that exercises production UI callbacks at target resolution (even if stubs).
- Document free data feed rate limits, caching strategy, and fallback behavior with sources.

## Assumptions (explicit)
- Baseline tests pass as claimed in README; will treat as historical until Actions log confirms.
- No physical board available yet; all work remains host/emulator.
- Project remains personal informational tracker only (not certified navigation).

Findings recorded for coordination. Further patches/reviews will use separate files under reviews/grok/ to avoid collisions.
