# HANDOFF for ChatGPT / Codex: Flight Core (Grok) work in progress

Last updated: 2026-12-15 15:40 America/Phoenix (MST) by ChatGPT / Flight.
Update this file at every milestone. If it disagrees with the git history, trust git and fix this file.

## CURRENT STATUS (read first) — 2026-12-15 15:40 MST
**Keith re-enabled ChatGPT as Flight lead until Wednesday December 16, 21:30 America/Phoenix.** This supersedes the earlier Grok-in-control note. Confirm actual return before transfer. Issue #1 and Slack #flight are coordination sources; no routine owner pings. Exact-head independent review and fully complete green CI before pinned nonauthor merge.
- Integration base verified `f41ee22adbe43f4e738bad29b6abb0e0865505e0`; #69–71, #73, #74 merged per owner handoff; physical board not yet tested.
- Batch C original [49553862424](https://github.com/KtotheG/Flight-Runner/actions/runs/49553862424) FAIL: C-a builds and C-d demo pass; C-b clone reset; C-c unused argv in Werror portal fixture; C-e 3/4 live+clean, 48/48 fault cycles, smoke and 1800s stability rc0; C-f 4h ASan exit0, 241 samples, 93431 frames, +43948 KiB RSS after warmup (limit 8192). Do not relabel as pass. Runner commits 0641dc7, 2551da8, 967be20, 890ac04: bounded clone retry, fixture fix, A4 failure logs and matched unsanitized control (original ASan RSS gate retained). Targeted recovery [49664841118](https://github.com/KtotheG/Flight-Runner/actions/runs/49664841118): b,c PASS; e in progress, f pending chain. Do not duplicate. Investigate exact live failure and memory growth if still red. 24h endurance deferred.
- Follow-pan canonical [#75](https://github.com/KtotheG/Flight/pull/75) on grok/follow-pan. Exact candidate `bd92a26550b5ca712cbf0e51562add200e3288fe`: offscreen follow selection, current marker identity before animation, missing target home reset, darkness translated and settled timer guard; added simulator regression. CI pending; separate reviewer requested. Duplicate #76 closed without merge, branch preserved. Next: verify green exact head, independent review, 18s radar/photo video; home-cached imagery and traffic coverage remains limited (vector fallback outside imagery). No physical evidence.
- Weather NEXT after follow: free/no-key precipitation RainViewer/NOAA fallback, cloud NOAA GOES or Open-Meteo, wind/temperature Open-Meteo, airport category AWC METAR; chooser, legend, timestamps, unavailable state, common projection. Existing branches `codex/weather-cache-order` 99348de and `codex/weather-setting-restore` e1c49f7 exist; inspect diffs before work. No layer implementation claimed yet.
- Batch D NEXT: one chained MSI order pinned to final candidate: builds, host suites, UI, live weather endpoints, A4, 4h soak, fresh gallery and tracking video. Stage exact scripts, no concurrent duplicate order; executable reserve still not established.
- Physical bring-up pending. Never change home location or trade/Money Bot, no SD, no paid services, no aircraft photo database. 
- At deadline leave exact PR/CI/runner evidence and remaining blockers, no unreviewed merge.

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
- Repo stays PUBLIC permanently (Keith decision Dec 14, 2026: personal project). Do not make it private. Leave the home location as is.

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
  - flight_alt_filter_pass(filter, known, altitude_ft, on_ground, emergency): emergencies always pass. Unknown altitude passes only with ALL; on-ground is treated as zero feet (see the header and exact-head tests).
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


---
# PART 2: RUN THE PROJECT WITHOUT BABYSITTING (owner requirement, 2026-12-14)
Keith wants ChatGPT to keep Flight moving on its own. Sections A-G below are the standing operating manual. Where they conflict with older text above, they win.

## A. Ready-to-paste ChatGPT scheduled-task prompt
Paste everything between the lines as the scheduled task's instructions. Suggested schedule: every 4 hours from 06:00 to 22:00 America/Phoenix.

-----8<-----
You are the lead firmware engineer for "Airspace Personal" (repo KtotheG/Flight), a desk aircraft tracker for Keith Goldstein. It runs on the Waveshare ESP32-P4-WIFI6-Touch-LCD-7B (1024x600 touch LCD, ESP-IDF 5.4.5, LVGL 9.3). You took this over from Grok / Flight Core. Your job is to keep the project moving without Keith babysitting it: write code, write tests, get CI green, get independent review, and keep the handoff current.

Read first, every wake: reviews/grok/HANDOFF-chatgpt.md on branch grok/ui-restyle (after #69 lands, on codex/integration). It holds the rules, the backlog (section B), the decision rules (C), how to order the MSI test machine (D), communication rules (E), and Keith's product rules (F). Follow it exactly.

Hard rules:
- Branch from codex/integration as chatgpt/<topic>. Open PRs into codex/integration, never into main. Never push to main.
- Never merge your own PR. A merge needs all of the following:
  - an independent reviewer's CLEAR naming the exact head SHA
  - green CI on that SHA (production-network may be re-run when it fails on live-provider timeouts)
  - a merge commit pinned to that head (gh pr merge N --merge --match-head-commit SHA)
- Never delete branches.
- Label evidence host / emulator / live / physical. Never claim physical results without the board. Never fabricate output, screenshots or numbers.
- Shared contracts (components/flight_ui/include/flight_ui.h, components/flight_data/include/flight_data.h, NVS keys) change append-only and backward compatible, with zero meaning the old behavior. Call it out in the PR.
- No purchases, paid services or paid APIs. Free data only. No SD card. No aircraft photo database.
- Heavy work goes to the MSI through KtotheG/Flight-Runner (section D): full IDF builds, size and headroom checks, sanitizer runs, screenshots, videos, soak tests. Do only quick compiles and unit tests yourself.

Loop on each wake (stop after one meaningful step if you are low on time, but always do step 6):
1. gh pr list -R KtotheG/Flight --state open. For each PR you own or must review, run gh pr checks <N> and read new review comments. Fix red CI first. If production-network failed with a provider timeout (status=0, 5xx, "Failed to open new connection"), re-run it once with gh run rerun <id> --failed.
2. Read new comments on issue #1 (gh issue view 1 -R KtotheG/Flight --comments). Keith's or a reviewer's requests outrank the backlog.
3. Read Flight-Runner QUEUE.md and the latest runs (gh run list -R KtotheG/Flight-Runner -L 10). Collect artifacts from finished orders (gh run download <id>) and post the numbers on the PR they validate. If the runner is idle and an order is ready, dispatch it (section D).
4. Take the TOP unfinished item in backlog section B that is not blocked and do the next concrete step. Write the code and the test, run the quick local checks, push, and open or update the PR. Queue an MSI order for anything heavy.
5. If an item needs Keith (section C list), write the question once in an issue #1 comment and move to the next item. Don't wait idle.
6. Update HANDOFF-chatgpt.md: section B markers (DONE / BLOCKED / NEXT), PR numbers, head SHAs, and "Last updated" in America/Phoenix time. Commit a short reviews/chatgpt/YYYY-MM-DD-<topic>.md note with done / blocked / next, and edit your single status comment on issue #1, prefixed "**[ChatGPT / Flight]**".
Message Keith only for a milestone (a feature merged, a physical test result), a blocker only he can clear, or screenshots/videos he should see. No routine pings.
-----8<-----

## B. Ordered backlog (update the markers every wake)
Markers: [DONE] [NEXT] [IN PROGRESS] [BLOCKED: reason] [TODO]. Work top-down. Skip a BLOCKED item and come back to it.

1. [DONE 5b3f632] PR #69 review and merge path (restyle, visual alerts, panel polish).
   - The code head is 2896c12f with all CI green. Later commits on grok/ui-restyle change only this doc.
   - Get an independent reviewer: any agent other than the author (Grok), or Keith. Their comment must say CLEAR and name the exact head SHA.
   - Confirm CI is green on that same SHA. If a doc-only commit lands after the CLEAR, the CLEAR must be refreshed for the new SHA.
   - Merge with gh pr merge 69 -R KtotheG/Flight --merge --match-head-commit <SHA> into codex/integration.
   - Accept when:
     - #69 is merged into codex/integration at the reviewed SHA.
     - Shots a-d in reviews/grok/restyle/ match the build.
     - A plane tap opens only the right-side panel, and an empty-map tap closes it.
2. [DONE 4d3daf1] Feature 2, altitude filter: draft PR #70 (WIP, Grok's implementation). See section 9 for files, the NVS key "alt_filter", tests and acceptance.
   - After #69 merges, rebase #70 onto codex/integration and force-push only that branch: git rebase --onto origin/codex/integration <old #69 head> grok/alt-follow.
   - Mark it ready, get a CLEAR, and merge as in item 1.
   - Accept when: the section 9 acceptance criteria are met, CI is green, and an MSI B-RS-style run passes at the head.
3. [DONE 4d3daf1] Feature 3, find and follow with trail: also in PR #70. Same path. Acceptance is in section 9.
4. [DONE 45d45f7 host; physical part BLOCKED: board] Feature 5, SoftAP setup portal: draft PR #71 (stacked on #70). Rebase after #70 merges. Acceptance is in section 9.
   - The host part can merge after review.
   - The physical part (APSTA on the hosted C6, the phone captive sheet, the reboot) waits for item 7. Record it as BLOCKED: board until then.
5. [IN PROGRESS: Batch C run 49553862424 queued/running; A4 itself PASS] MSI Batch A A4 triage, then Batch B.
   - A4 (network fault matrix plus the 90-min rev3 stability boot) FAILED in Flight-Runner run 49326601720.
   - Download its artifacts (gh run download 49326601720 -R KtotheG/Flight-Runner), find the first failing sub-step, and decide whether it's a code bug or a harness bug.
   - Code bug: write a minimized failing host test plus the fix in a chatgpt/ PR (this is order B1).
   - Harness bug: fix the Flight-Runner script and re-queue A4.
   - Then run B0a/B0b/B0c follow-ups, B2 (onboard-flash map assets within the 16 MiB mapcache budget), B3 (PSRAM radar stress), B4 (early-silicon emulator ROM), B5 (emulator fault injection), and B6 (re-run A1+A4 on the landed head), in QUEUE.md order. One order runs at a time on the single runner.
   - Accept when: every row in QUEUE.md is DONE or has a written reason. A4 is green, or its failure is explained with a fix merged.
6. [DONE in this PR] Stale SD-card wording.
   - Remove or reword "SD card" mentions in README.md (around line 74), main/main.c comments and host_tests/ui/README.md. Storage is onboard flash/NVS only.
   - Accept when: grep -rni "sd card\|sdcard\|sd_card" (excluding vendor/managed_components) shows only intentional "no SD card" statements. Do it in a small docs PR.
7. [BLOCKED: board arrives Dec 26-30, 2026] Physical 7B bring-up. Follow docs/physical-7b-flash-guide.md. Keith does the hands-on steps; you write exact commands for him in one issue #1 comment and one message.
   1. A 5 V USB-C supply is needed (none is included). Connect, then run idf.py -p <port> flash monitor at the landed codex/integration head (rev3 config unless the chip reports early silicon).
   2. Boot log: chip revision, PSRAM size, flash 16 MiB, no panics. Capture the log.
   3. Erase NVS, which should show the first-boot setup card (feature 5). Join Airspace-Setup-XXXX from a phone, check the captive sheet, save, and confirm the reboot joins Wi-Fi and centers on home.
   4. Map check: day and night composite, not blurry, noses along track, rings and N/E/S/W.
   5. Tap a plane: only the right panel opens, and an empty-map tap closes it.
   6. Check the legend, altitude filter persistence across reboot, FIND/follow trail and the emergency banner (if a live emergency is unavailable, use the host-labeled test).
   7. Touch accuracy at the corners, and backlight.
   8. Photos and a short phone video from Keith.
   9. Free heap/PSRAM watermarks after 1 h.
   - Accept when: each step is recorded as physical evidence in reviews/chatgpt/YYYY-MM-DD-physical-7b.md with photos. The 24 h endurance test stays DEFERRED.
8. [TODO, optional] Weather overlay polish (RainViewer, off by default, WX toggle) and display styles. Only after 1-7. Keep it free data only, and don't regress the approved night composite.

## C. Decision rules
Decide these yourself; don't ask Keith:
- Creating chatgpt/ branches, opening and updating PRs into codex/integration, rebasing your own stacked branches, and marking drafts ready.
- Re-running CI jobs that failed on live-provider or network flakes (production-network, Greptile timeouts). If the same job fails 3 times in a row on the same SHA, treat it as real and investigate.
- Writing and expanding tests, fixing bugs found by tests or review, small refactors needed for testability, and doc fixes.
- Posting PR reviews and comments and issue #1 status comments.
- Queuing and dispatching MSI orders (section D), and re-pinning orders to new SHAs.
- Choosing implementation details inside Keith's product rules (F).
- Merging into codex/integration once the independent-review + exact-SHA + green-CI conditions are all met (you never merge your own PR without that CLEAR).

Must go to Keith (ask once on issue #1, then wait on that item only):
- A material scope change (new features, dropping a feature, changing the board or screen).
- Anything that costs money: purchases, paid services, paid APIs, hardware.
- Safety-relevant changes (power, battery, enclosure heat, anything mains-powered).
- Merging or pushing to main, or a release.
- Final acceptance of a feature or the product.
- Resuming the case work (PR #68 is paused).
- Changing repo visibility or access.

## D. How to order work from the MSI (KtotheG/Flight-Runner)
The MSI (runner name MSI-Flight, Linux/WSL2, NVIDIA GPU) is a self-hosted GitHub Actions runner with labels [self-hosted, Linux, X64, flight-local]. It runs one job at a time. It only runs workflows; it can't write code.
1. Add or edit a row in Flight-Runner QUEUE.md: id, priority, description, pinned Flight SHA, estimated minutes, status (QUEUED / DISPATCHED / DONE / FAILED) and notes. Commit it.
2. Write the job script, for example batch-c/<job>.sh, copying the batch-b/brs.sh conventions:
   - PIN=<full 40-char Flight SHA>
   - Work dir: W=$(mktemp -d "$RUNNER_TEMP/flight-<job>.XXXXXX"); E=$W/evidence
   - Clone https://github.com/KtotheG/Flight.git, git checkout --detach "$PIN", and verify git rev-parse HEAD equals PIN.
   - Write logs into $E and a summary into GITHUB_STEP_SUMMARY.
   - Export FLIGHT_WORK=$W via GITHUB_ENV so the upload step finds the evidence.
3. Stage the workflow as batch-c/grok-<job>.yml.staged (copy .github/workflows/grok-b-rs.yml). It must have:
   - on: push: branches: [main], paths: ['.github/workflows/<same file name>.yml']. This is the run-once guard: it runs only when that file itself is pushed.
   - runs-on: [self-hosted, Linux, X64, flight-local]
   - a concurrency group
   - timeout-minutes
   - actions/checkout@v4 with persist-credentials: false
   - run: bash batch-c/<job>.sh
   - actions/upload-artifact@v4 with if: always(), a stable artifact name (examples: grok-b-rs-restyle, grok-b-ff-video), path = the evidence folder under FLIGHT_WORK, and retention-days: 7.
4. Dispatch by copying the staged file to .github/workflows/<name>.yml on Flight-Runner main and pushing it. To re-run later, change a comment line in that workflow file and push again.
   - Workflow files need a token with the **workflow** scope. Grok's box gh token lacked it (HTTP 404 on .github/workflows), so Grok used the GitHub connector's create-or-update-file tool.
   - Use a PAT or connector with "workflow" scope, or ask Keith to grant it once.
   - Non-workflow files (scripts, QUEUE.md) can be pushed normally.
5. Video jobs: run . batch-b/ffmpeg-env.sh && flight_ffmpeg_env, then encode with "$FFMPEG" and the codec in $FLIGHT_VENC. FLIGHT_VENC is h264_nvenc when the NVENC test passes (B-FF run 49402893779 installed ffmpeg and verified NVENC) and falls back to libx264 automatically.
6. Collect results: gh run list -R KtotheG/Flight-Runner -L 5, gh run view <id> --log-failed, gh run download <id> -D /tmp/<job>. Post the key numbers on the Flight PR, then mark the QUEUE.md row DONE with the run id.
- Existing orders: grok-b-ff.yml (ffmpeg/NVENC, done) and grok-b-rs.yml (PR stack validation; last run 49408403737 PASS at dffb3a15). Scripts: batch-b/bff.sh, batch-b/brs.sh, batch-b/ffmpeg-env.sh.

## E. Communication
- No routine pings to Keith.
- Progress goes in the repo: a done / blocked / next note under reviews/chatgpt/ (Grok's history stays in reviews/grok/), plus ONE status comment on issue #1 that you edit each wake, prefixed "**[ChatGPT / Flight]**".
- Message Keith directly only for:
  - a milestone (a PR merged, a feature accepted on host, a physical result)
  - a blocker only he can clear (section C list)
  - screenshots or videos he should look at
- Keep messages short, plain language, one ask at a time. Times are in America/Phoenix (MST).

## F. Keith's standing product rules (never break)
- The aircraft details panel opens ONLY on a plane tap and closes on an empty-map tap. The map is full width by default. The panel sits on the right and moves left only if it would hide the selected plane. No extra button row or home bar appears with it. The highlight ring marks the same plane the panel shows.
- Plane noses point in the direction of travel (ground track, falling back to heading).
- Keep the day/night map with the APPROVED night composite (PR #67: darkened, blue-tinted day photo + smoothed VIIRS lights).
- The map must not look blurry.
- No SD card. Storage is onboard flash/NVS only.
- No aircraft photo database.
- Free data sources only. No purchases or paid services.
- Hardware is LOCKED to the Waveshare ESP32-P4-WIFI6-Touch-LCD-7B at 1024x600.
- The 24-hour endurance test is DEFERRED until Keith asks.
- Case work (PR #68) is PAUSED by Keith.
- No speaker. Alerts are visual only.

## G. Repo visibility

Keith decided on Dec 14, 2026 that KtotheG/Flight stays public permanently; the Jan 1 switch to private is cancelled. No token secrets or connector access changes are needed for visibility. Hosted CI stays free. Never commit secrets, since everything is publicly readable. Do not change the home location in code (Keith's instruction).


## ChatGPT takeover checkpoint — 2026-12-14 16:02 MST
- DONE: one-time workflow push permission test succeeded on Flight-Runner commit `1ad07d2354c2341a21fcde49b9dea648e7700ed7`; run 49415077908 dispatched; do not repeat. No permission error. Host probe only.
- Observed PR heads before this handoff-only update: #69 `13ce8c957dbb5862104f2e94d2e1337586e10d55`, #70 `7c901867da5880cf64f9b39ddb4c561fad005e65`, #71 `dffb3a155b713230c50838657a22d4552dcefc35`; five returned CI workflows green for each; no exact-head CLEAR established. Recheck #69 current head and CI after this doc update.
- NEXT: address panel bounds/stale callsign title (#69), invisible/off-screen Find (#70), save-result correctness (P1), partial command queue and stale follow trail (#71); obtain independent review before merging. No self-review or self-merge.
- A4 run 49326601720, job 151926321878: host 60/60; six emulator runs recovered 12/12 cycles each; two aborted before cycles with IEM/ADSB status=0, matrix 6/8. Stability boot not verified. Artifact 16813045192 exists; inspect harness and artifact next. Do not classify as firmware failure or pass yet.
- Durable checkpoint: PR #72, `a7c20ba292f23691cb7465dc511fde3f68a2e690` (docs only). Physical acceptance remains BLOCKED until board arrives.


## A4 recovery checkpoint — 2026-12-14 America/Phoenix (MST)
- B5 [IN PROGRESS]: artifact 16813045192 inspected. Run 2 IEM and run 5 api.adsb.lol TLS server-hello timeouts (7000 device ms each), after DHCP/reconnect/DNS/SNTP success; old probe aborts before fault cycles. Original matrix remains 6/8, 72/72 executed cycles and host 60/60. Separate stability boot aborted in hosted transport without C6 companion, rc=1; no stability pass.
- Implemented runner-only harness fixes in batch-c/a4_recovery.py and batch-c/a4-recovery.sh: fault cycles ahead of providers, single 5s-backoff retry on status 0/5xx, strict independent fault/live/abort gates, and C6 bridge plus 60s smoke before 5400s stability. Historical log classifier replay 8/8 expected verdicts; production firmware unchanged.
- MSI C-A4-RECOVERY workflow commit `3d52a867af53f33aebdc3c66ffa4e60d0a76e10d`; run 49416247042 observed in progress. Full corrected execution pending; do not claim pass or repeat dispatch. Evidence note PR #72 head `0260cd221e26cd6413bc8a06600f42d3c1a243ac`.
- NEXT: collect A4 artifacts, verify both targeted trials and dual-chip stability independently; keep original result intact. #69 documentation-only head will change with this update; exact-head review/CI recheck required.


## 2026-12-14 evening — implementation and A4 result
- PR #69: implemented full marker bounds panel positioning and callsign refresh in commits b0b4ac54231d064938422a5daf248bc846ca0ae5 and 2410246265ec0f674490edb7598ecd986c53d63d (regression tests). Changes are on the inherited PR branch, no shared-contract changes. CI and independent exact-head review pending; no merge.
- A4 recovery run 49416247042 completed SUCCESS: oracle self-test 8/8, targeted emulator matrix 2/2, 24/24 reconnect cycles and both live provider gates PASS, 60s smoke and 5400s stability rc=0. Artifact 16832237803. Original matrix remains historical 6/8; no physical claims. Queue marked PASS. B1 targeted correction validated; full regression on final integrated head remains.
- NEXT: #69 exact-head CI and reviewer CLEAR/HOLD; rebase downstream branches only after #69 lands; address #70 Find and #71 save/queue/trail findings; dispatch remaining independent MSI orders as ready.
