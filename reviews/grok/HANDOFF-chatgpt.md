# HANDOFF for ChatGPT / Codex: Flight Core (Grok) work in progress

Last updated: 2026-12-14 16:05 America/Phoenix (MST) by Grok / Flight Core.
Update this file at every milestone. If it disagrees with the git history, trust git and fix this file.

## 1. Goal
Airspace Personal: a desk aircraft tracker on the Waveshare ESP32-P4-WIFI6-Touch-LCD-7B (1024x600, ESP-IDF 5.4.5, LVGL 9.3).
Keith (owner) approved on 2026-12-14 integrating six features from a competitor review (Etsy "Local Air Traffic" unit) into the
current firmware work NOW, not later. Priority order:

1. **UI restyle**: dark navy chrome, thin cyan accent lines, one consistent small font.
   - Top bar: title, ALERT / EMRG / WX toggles, current range (tap = legend screen), settings button.
   - Range rings around home with N/E/S/W labels.
   - Bottom status bar: Wi-Fi status + IP, time since last data update, clock, range.
   - Aircraft symbols by ADS-B emitter category: light A1-A2, large A3-A4/A0, heavy A5, fighter A6, rotorcraft A7,
     glider/balloon B1-B4, UAV B6, ground vehicle C0-C2, obstruction/space C3/C4/B7. Emergency = red symbol.
   - Symbol legend screen opened by tapping the range control.
   - **HARD RULE (Keith):** the selected-aircraft side panel is NOT always on. Map is full width by default.
     Tapping a plane slides open a right-side panel (flight, altitude, ground speed, heading, distance, vertical speed,
     data age, operator, aircraft type when available). Tapping empty map closes it.
2. **Range presets** 1, 2.5, 5, 10, 25, 30, 40, 50 NM (already exist in firmware, plus 100) and an **altitude range filter**;
   settings persist in NVS.
3. **Find and follow** a flight by callsign / flight number, drawing a trail of its flown path (bounded ring buffer, watch RAM).
4. **Visual alerts** (no speaker): new-aircraft notice; red emergency banner for squawk 7500/7600/7700 or emergency flag.
5. **First-boot phone setup**: SoftAP captive portal for Wi-Fi credentials + home location, saved to NVS, reboot to normal.
6. Optional: free weather radar overlay toggle, off by default (RainViewer layer already exists in main/rain_layer.c, main/flight_radar.c).
Skip any aircraft photo database.

## 2. Keith's hard product rules (never break)
- Side panel only opens on a plane tap and closes on an empty-map tap.
- No SD card. Map imagery and data live in onboard flash / NVS.
- Plane noses point in the direction of travel (ground track, falling back to true heading).
- Day/night map with the APPROVED night composite (PR #67: darkened blue-tinted Sentinel-2 day photo + VIIRS glow) must stay.
- Map must not look blurry.
- No aircraft photo DB. Free data sources only. No purchases, no paid services. No trading-bot changes.
- Fewer pings to Keith: milestones, blockers, images only. Keith gives final acceptance.

## 3. Repo workflow (KtotheG/Flight)
- Branch from codex/integration (head 660edc56f835f1f89648e8e1403c86f3de0ac013 at start) using grok/... branches.
- PRs go into codex/integration, NEVER main (main = 0ad0e0d). Never merge your own PR.
- Merge only after independent review, against the exact head SHA, with green CI on that SHA. Reviewer merges with a merge commit pinned to the verified head.
- Preserve all branches (never delete).
- Evidence is labeled host / emulator / live / physical. Never fabricate. Nothing is physical until the board arrives.
- Shared contracts (components/flight_ui/include/flight_ui.h, flight_data.h, NVS keys): change only backward compatibly
  (append enum values / struct fields at the end, zero = old behavior) and call it out in the PR.
- Post done/blocked/next notes under reviews/grok/ and a comment on issue #1 prefixed "**[Grok / Flight Core]**".

## 4. Current state (update me)
| Item | Branch / PR | Head | Status |
|---|---|---|---|
| Feature 1 restyle + feature 4 visual alerts | grok/ui-restyle, PR #69 -> codex/integration | see PR head | DONE on host. CI green except live-provider production-network flake. MSI B-RS PASS (app 1.50 MB of 8 MiB factory, 82.1% headroom; DIRAM 26%/23%). Awaiting independent review. Details: reviews/grok/2026-12-14-ui-restyle.md |
| Feature 2 altitude filter (+NVS) | - | - | NOT STARTED (range presets already exist) |
| Feature 3 find/follow + trail | - | - | NOT STARTED |
| Feature 5 SoftAP captive portal setup | - | - | NOT STARTED (main/phone.c is a LAN control page, not provisioning) |
| Feature 6 weather overlay | existing | - | Exists (RainViewer). Top-bar WX toggle now drives it, off by default |
| Case | PR #68 grok/case-slim-7b | - | PAUSED by Keith |
| Earlier merged | #63 fallback basemap 492ef968, #64 night smoothing 5ebb0f35, #65 docs 21200097, #67 night composite 660edc56 | | MERGED into codex/integration |

What already exists in codex/integration (do not rebuild):
- Range presets 1/2.5/5/10/25/30/40/50/100 NM: ranges[] in components/flight_ui/flight_ui.c, phone page main/phone.c, persisted by main/main.c.
- Weather radar overlay (RainViewer, free): main/rain_layer.c, main/flight_radar.c, 3-state toggle rain_clicked() in flight_ui.c.
- Phone control page (LAN HTTP on :8080, NOT SoftAP provisioning): main/phone.c.
- Aircraft data incl. squawk, emergency, altitude: components/flight_data/include/flight_data.h (flight_aircraft).
- Selected-aircraft detail panel: render_detail() in flight_ui.c. Today it shows when a track is tapped, and the
  sidebar/toolbar are hidden by default (show_controls(ui,false)). It closes via a Close button; empty-map tap close is TO ADD.

Design decisions for feature 1 (implemented in PR #69):
- New flight_ui_view fields and flight_ui_track fields are APPENDED (category, emergency, altitude, wifi/ip, data age,
  clock, alert text). Zero-initialized callers keep old behavior.
- New flight_ui_action values APPENDED after FLIGHT_UI_RING_RGB (alerts/emergency toggles, altitude filter, follow).
- New root children are created AFTER existing ones so host_tests/ui/simulator.c child-index assertions
  (lv_obj_get_child(root, 3/4...)) and click coordinates keep working.
- Symbols drawn as vector glyphs per category, rotated by track bearing (nose = direction of travel).

Files touched by PR #69: components/flight_ui/flight_ui.c (create_chrome, draw_symbol, map_clicked, legend, alerts),
components/flight_ui/include/flight_ui.h, components/flight_ui/include/flight_symbol.h (new, header-only symbols + alert scan),
components/flight_data/flight_data.c + include/flight_data.h (category), main/main.c (view fields, alerts NVS key "alerts", FLIGHT_UI_ALERTS),
main/network.c/.h (flight_wifi_ip), host_tests/ui/simulator.c (test_restyle + FLIGHT_SIM_RESTYLE_DIR screenshots),
host_tests/phone/test_symbol.c (new) + run_tests.sh, host_tests/data/test_aircraft_pipeline.c + fixtures/squawk.json, host_tests/data/test_dispatch.c (stub).

Exact next steps for a takeover:
1. Check PR #69 CI (gh pr checks 69 -R KtotheG/Flight) and Flight-Runner run "Flight Grok B-RS" artifacts (grok-b-rs-restyle: headroom-*.txt, idf-size-*.txt, shots/). Post the numbers in the PR.
2. Feature 2: add an altitude band filter (min/max ft, e.g. presets All / <10k / 10-30k / >30k) in the legend or settings; new action appended (FLIGHT_UI_ALT_FILTER), NVS key "alt_filter"; filter in main.c draw() before tracks[]. Host test in simulator + test_dispatch stub.
3. Feature 3: search by callsign (keyboard exists: ui->keyboard), follow = keep selected + recentre optional; trail = fixed ring buffer (e.g. 64 points x lat/lon float = 512 B) per followed aircraft only; draw as polyline in map coordinates. Test bounded memory.
4. Feature 5: SoftAP + captive portal (esp_wifi AP mode, DNS hijack, esp_http_server form for SSID/password/lat/lon) when NVS has no Wi-Fi/home; save to NVS and esp_restart(). Host test with phone fakes (host_tests/phone/fakes). Screenshot (e): render the portal HTML (no browser on the box; MSI or CI).
5. Each feature: its own grok/ branch off codex/integration (or stacked on grok/ui-restyle if it needs the chrome), PR into codex/integration, reviews/grok note, issue #1 comment.

## 5. How to build / test / render (host)
    git clone --depth 1 --branch v9.3.0 https://github.com/lvgl/lvgl.git /tmp/lvgl
    git clone --depth 1 --branch v1.7.19 https://github.com/DaveGamble/cJSON.git /tmp/cjson
    bash host_tests/core/run_tests.sh
    CJSON_DIR=/tmp/cjson bash host_tests/data/run_tests.sh
    CJSON_DIR=/tmp/cjson bash host_tests/phone/run_tests.sh
    cmake -S host_tests/ui -B build/simulator -DLVGL_DIR=/tmp/lvgl && cmake --build build/simulator -j
    ctest --test-dir build/simulator --output-on-failure        # SDL_VIDEODRIVER=dummy
    LVGL_DIR=/tmp/lvgl CJSON_DIR=/tmp/cjson UI_BUILD=$PWD/build/simulator bash host_tests/radar/run.sh
    # Sanitizers: see .github/workflows/flight-integration.yml job simulator-sanitizers (ASAN+UBSAN build in build/simulator-san)
    # Screenshots: simulator.c capture() writes BMP; env FLIGHT_SIM_AIRCRAFT_DIR, FLIGHT_SIM_RADAR_25/50 select captures.
    # Target build (ESP-IDF 5.4.5): idf.py set-target esp32p4 && idf.py build && idf.py size   (do it on the MSI, not the box)
Required screenshots (1024x600) to /workspace/flight-shots/restyle/: full map, plane selected + panel, legend,
emergency banner, setup portal page.

## 6. MSI (the workhorse) via KtotheG/Flight-Runner
- Queue: Flight-Runner QUEUE.md. Orders are workflow files .github/workflows/grok-*.yml with job scripts under batch-a/ / batch-b/.
- Staged order = file like batch-b/grok-b-ff.yml.staged; dispatch = copy it to .github/workflows/<name>.yml and push.
  Each workflow has a paths-filter run-once guard so it runs once on push. Same self-hosted runner labels as grok-batch-a.yml (runner MSI-Flight, Linux/WSL2).
- Batch A run 49326601720: COMPLETED 2026-12-14. A7, A6, A1, A2+A3, A5 success; A4 (network fault matrix + stability boot) FAILED: triage needed (B1).
- B-FF dispatched 2026-12-14 (run 49402893779, success). B-RS (PR 69 validation) runs 49402906593 (IDF fail, fixed) and 49404302342 (all PASS).
- Batch B: B-FF first (install free ffmpeg, test NVENC, redo demo videos; batch-b/bff.sh), then B0a-B6 as listed in QUEUE.md.
  Video jobs source batch-b/ffmpeg-env.sh and use $FLIGHT_VENC.
- Routine flight-msi-queue-feeder (muted, expires Dec 17) collects results.
- Usage rule: heavy builds/tests/screenshots/size checks go to the MSI, not the box.

## 7. Hardware
- Board: Waveshare ESP32-P4-WIFI6-Touch-LCD-7B, Keith ordered (Amazon B0FVGBQR81), arrives Dec 26-30, 2026.
  No power supply included: needs its own 5 V USB-C supply. Physical test pending. Flash guide: docs/physical-7b-flash-guide.md.

## 8. Open known issues
- Case PR #68: hardware/check_fit FAILs (frame lip overlaps glass bounding box; kickstand detents overlap shell when closed). Case PAUSED by Keith.
  Agreed direction when resumed: cord exits the back face of the case body (panel-mount USB-C or cord through kickstand slot), side ports stay open, no speaker grille.
- Stale SD-card wording to clean: README.md:74, main/main.c, host_tests/ui/README.md.
- Batch A A4 failure needs triage.
- Repo is temporarily public; it returns to private Jan 1 (routine set).
