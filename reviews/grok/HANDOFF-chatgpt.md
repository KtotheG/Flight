# HANDOFF for ChatGPT / Codex: Flight Core (Grok) work in progress

Last updated: 2026-12-14 15:36 America/Phoenix (MST) by Grok / Flight Core.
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
| Feature 1 restyle + feature 4 visual alerts | grok/ui-restyle, PR #69 -> codex/integration | 2896c12f (code) + handoff doc commits | DONE on host. Owner polish applied: a plane tap shows ONLY the details panel (no control row, no extra bar); the panel anchors RIGHT and moves left only when the plane would be hidden; the highlight ring and the panel are the same plane. CI all green at 2896c12f (incl. production-network, simulator-sanitizers, p4 early/rev3). Awaiting independent review. Details: reviews/grok/2026-12-14-ui-restyle.md |
| Feature 2 altitude filter (+NVS) and feature 3 find/follow + trail (WIP, OWNED BY CHATGPT, see section 9) | grok/alt-follow, PR #70 (stacked on #69) | 7c901867 | DONE on host. Legend altitude row All/<10k/10-30k/>30k, NVS key "alt_filter"; FIND in the top bar (exact beats prefix), follow chip, 128-point trail ring buffer (30 m / 5 s rule, ~1 KB). Emergencies and the followed plane bypass the filter. CI green (production-network was pending at last check). reviews/grok/2026-12-14-alt-filter-find-follow.md |
| Feature 5 SoftAP captive portal setup (WIP, OWNED BY CHATGPT, see section 9) | grok/setup-portal, PR #71 (stacked on #70) | dffb3a15 | DONE on host; needs PHYSICAL validation (hosted C6 SoftAP in APSTA, iOS/Android captive sheet, reboot). Pure module components/flight_data/flight_portal.{h,c} + host_tests/phone/test_portal.c; ESP glue main/portal.{h,c}; flight_wifi_saved() in network.c; flight_ui_view.setup card. Shots e-setup-portal.png, e-setup-portal-phone.png, g-setup-screen.png. CI was starting at last check. reviews/grok/2026-12-14-setup-portal.md |
| MSI validation of the stack | Flight-Runner grok-b-rs.yml, brs.sh PIN dffb3a15 | run 49408403737 | PASS: host suites, sim x5 + shots a-g, ASAN/UBSAN, IDF early/rev3. App 1,520,000 B (early) / 1,519,344 B (rev3) of 8 MiB factory = 81.9% headroom; DIRAM 27.7% / 24.5%. PR #71 CI all green at dffb3a15. |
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
1. gh pr checks 69/70/71 -R KtotheG/Flight. production-network depends on live providers (AWC/adsb.fi) and flakes; re-run before treating it as a code failure.
2. MSI run 49408403737 PASSED and its numbers are posted on PR #71. Re-run B-RS (repin batch-b/brs.sh PIN, then update .github/workflows/grok-b-rs.yml through the GitHub connector, since the gh token cannot write workflows) after any new stack commit.
3. Independent review of #69, then #70, then #71 in that order (stacked; each later PR contains the earlier ones). Merge only after review, exact SHA, green CI. Never into main.
4. Physical (board arrives Dec 26-30): erase NVS, confirm the setup card and the Airspace-Setup-XXXX AP, join from a phone, confirm the captive sheet, save, confirm the reboot joins Wi-Fi and centers on home. Then normal boot: tap plane = right panel only; FIND; altitude filter persists across reboot.
5. Remaining: feature 6 is already present (WX toggle, off by default). Stale SD-card wording cleanup (section 8). Batch A A4 triage (B1).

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
Screenshots (host renders, 1024x600) in /workspace/flight-shots/restyle/ and reviews/grok/restyle/ on the branches:
a-full-map, b-plane-selected, c-legend, d-emergency-banner, e-setup-portal (+ -phone 390x844, Chrome headless of the
page dumped by FLIGHT_PORTAL_HTML=/tmp/portal.html from test_portal), f-follow-trail, g-setup-screen. Restyle shots: FLIGHT_SIM_RESTYLE_DIR=<dir> ./flight_simulator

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

## 9. TAKEOVER GUIDE for features 2, 3, 5 (ChatGPT owns these from 2026-12-14 15:40 MST)
Status as of handoff: Grok already wrote all three. They are **WIP for ChatGPT**: host tests and CI are green, with no independent review and no physical test.
They live on their own branches as stacked draft PRs. Your job is to review them, finish them and validate them. Do not rewrite from scratch unless review finds a real defect.
- Feature 2 + 3: branch grok/alt-follow, PR #70, head 7c901867da5880cf64f9b39ddb4c561fad005e65 (contains #69).
- Feature 5: branch grok/setup-portal, PR #71, head dffb3a155b713230c50838657a22d4552dcefc35 (contains #69 + #70).
- Land in order #69 -> #70 -> #71 into codex/integration only after independent review, the exact SHA and green CI. If #69 changes, rebase #70 and #71 onto it (git rebase --onto).
- MSI validation of dffb3a15: Flight-Runner run 49408403737 PASS. 81.9% factory headroom, DIRAM 27.7% (early) / 24.5% (rev3).

### Feature 2: altitude filter (range presets already exist)
- Data: components/flight_ui/include/flight_symbol.h. The enum is FLIGHT_ALT_ALL, FLIGHT_ALT_BELOW_5K, FLIGHT_ALT_BELOW_10K, FLIGHT_ALT_10K_30K, FLIGHT_ALT_ABOVE_30K, FLIGHT_ALT_FILTER_COUNT.
  - flight_alt_filter_label(filter)
  - flight_alt_filter_pass(filter, known, altitude_ft, on_ground, emergency): emergencies always pass. Unknown altitude or on-ground passes only for ALL or below-band filters (see the header).
- UI: components/flight_ui/flight_ui.c has the altitude row in the legend (opened by tapping the range control). Buttons emit the action FLIGHT_UI_ALT_FILTER (appended to flight_ui_action in flight_ui.h) with value = enum. flight_ui_set_alt_filter(ui, filter) sets the checked state.
- Firmware: main/main.c. The global is alt_filter. NVS namespace is the existing settings one, key **"alt_filter"** (u8), written in save_settings() and read with the other settings at boot.
  - draw() skips tracks that fail flight_alt_filter_pass. The followed plane and emergencies bypass the filter.
  - Render calls flight_ui_set_alt_filter.
- Tests:
  - host_tests/phone/test_symbol.c test_alt_find_trail() covers band edges 4999/5000/10000/30000/30001, unknown, ground and emergency.
  - host_tests/ui/simulator.c test_restyle() checks that the legend altitude row emits FLIGHT_UI_ALT_FILTER and the checked state follows.
  - host_tests/data/test_dispatch.c has a stub macro for flight_ui_set_alt_filter.
- Acceptance:
  - Choosing a band hides out-of-band traffic within one refresh.
  - The choice survives a reboot (NVS).
  - Emergencies are never hidden.
  - ALL is the default on fresh NVS.

### Feature 3: find by callsign, follow, trail
- Data (flight_symbol.h):
  - flight_find_normalize(in, out[9]) uppercases and strips spaces and dashes.
  - flight_find_match(query, callsign, hex) returns 0 (none), 1 (prefix) or 2 (exact). Exact beats prefix.
  - flight_trail is a static ring with FLIGHT_TRAIL_POINTS 128 float lat/lon pairs, about 1 KB, no heap. flight_trail_reset(t, hex) and flight_trail_add(t, hex, lat, lon, now_ms) keep a point if it moved at least FLIGHT_TRAIL_MIN_STEP_DEG (~30 m) or FLIGHT_TRAIL_MIN_GAP_MS (5 s) has passed. A hex change resets the ring.
- UI:
  - FIND button in the top bar opens the find panel (textarea, its own keyboard, Find/Cancel). It emits FLIGHT_UI_FIND with text = query.
  - The follow chip shows view.follow. trail_layer draws view.trail / view.trail_points (appended flight_ui_view fields; FLIGHT_UI_TRAIL_POINTS 128).
- Firmware (main.c): globals find_query[9], follow_hex[7], follow_trail.
  - FLIGHT_UI_FIND normalizes into find_query.
  - draw() picks the best match, selects it and sets follow_hex, or shows "Flight X not in range".
  - Each refresh adds the followed plane's position to the trail, projected into the view.
  - FLIGHT_UI_TRACK to another plane, or an empty-map tap, clears follow.
- Tests:
  - test_symbol.c test_alt_find_trail() covers normalize, exact/prefix, ring wrap at 128, the min-step/min-gap rule and the hex reset.
  - simulator test_restyle() covers the FIND flow, the follow chip and trail, and that an empty-map tap clears follow. It renders shot f-follow-trail.
- Acceptance:
  - Typing "swa 1423" or "SWA14" finds SWA1423 when it's in range. Otherwise you get a notice.
  - The followed plane stays selected with its panel on the right, and the trail grows with no memory growth (static 1 KB).
  - Picking another plane or tapping empty map stops following.

### Feature 5: first-boot SoftAP captive portal
- Pure, host-tested: components/flight_data/include/flight_portal.h and flight_portal.c (in flight_data SRCS).
  - flight_portal_parse(body, len, &form) reads the fields s, p and loc ("lat, lon"). SSID must be 1..32. Password must be empty or 8..63. Lat/lon must be in range. Body max is FLIGHT_PORTAL_BODY_MAX.
  - flight_portal_result_text, flight_portal_page(out, cap, ap_name, message, error) (HTML-escaped), flight_portal_done_page.
  - flight_portal_dns_reply(query, len, out, cap, ip) answers A with ip, gives other types an empty NOERROR, and rejects malformed or compressed queries.
- ESP glue: main/portal.c and portal.h.
  - flight_setup_portal_start(submit, ap, cap, pass, cap) sets APSTA. The SoftAP is "Airspace-Setup-XXXX" (MAC bytes), WPA2, random 8-digit password, channel 6.
  - esp_http_server on :80 uses ctrl_port 32769 (the phone page uses :8080). GET of any path serves the page; POST /save handles the form.
  - A UDP 53 DNS task serves 192.168.4.1.
  - flight_setup_portal_stop() shuts it down.
- network.c/.h: flight_wifi_saved() is new (esp_wifi_get_config STA ssid non-empty).
- main.c:
  - start_wifi() starts the portal when there are no saved Wi-Fi credentials or no home.have_home.
  - setup_submit() queues FLIGHT_UI_WIFI (text=ssid, second=pass), FLIGHT_UI_RELOCATE (text=lat, second=lon) and COMMAND_SETUP_DONE (0x1000, handled before the switch in handle_command). This stops the portal and calls esp_restart() after 3 s if home and Wi-Fi are stored.
  - Persistence: Wi-Fi goes to esp_wifi NVS, home goes to core_location NVS. There are no new keys.
  - view.setup holds the on-screen instruction card (appended flight_ui_view field; a label on the map, not clickable).
- Tests:
  - host_tests/phone/test_portal.c runs under ASAN/UBSAN from host_tests/phone/run_tests.sh. FLIGHT_PORTAL_HTML=/tmp/portal.html dumps the page.
  - simulator test_restyle() checks the setup card is shown, not clickable, shows the password and hides on NULL. It renders shot g-setup-screen.
  - Shot e: google-chrome --headless=new --window-size=1024,600 --screenshot=e-setup-portal.png file:///tmp/portal.html
- Acceptance:
  - Physical on the 7B: erase NVS and the card appears. A phone joins the AP and the captive sheet opens (or http://192.168.4.1). Save leads to a reboot, then STA joins and the map centers on home.
  - Bad input shows an error and keeps the form.
  - A normal boot with stored settings never starts the AP.
- Open risks to check in review:
  - The hosted ESP32-C6 (esp_wifi_remote) may not support APSTA. If not, fall back to AP-only during setup.
  - start_wifi reads home.have_home from the wifi task (benign race at boot).
  - The password travels over the WPA2 AP only.

### Commands
    CJSON_DIR=/tmp/cjson bash host_tests/phone/run_tests.sh      # test_symbol, test_portal (ASAN/UBSAN), phone handlers
    cmake -S host_tests/ui -B build/sim -DLVGL_DIR=/tmp/lvgl && cmake --build build/sim -j && SDL_VIDEODRIVER=dummy ctest --test-dir build/sim
    FLIGHT_SIM_RESTYLE_DIR=/tmp/shots SDL_VIDEODRIVER=dummy ./build/sim/flight_simulator   # shots a,b,c,d,f,g (BMP -> ffmpeg PNG)
    gh pr checks 70 -R KtotheG/Flight; gh pr checks 71 -R KtotheG/Flight
    # Heavy builds and size checks: MSI. Repin Flight-Runner batch-b/brs.sh PIN=<sha> (gh api contents PUT), then edit .github/workflows/grok-b-rs.yml through the GitHub connector to trigger it.
