# Engineering handoff to Grok — 2026-12-05

Read GROK_PROJECT_BRIEF.md first. Latest decision: 7-inch rectangular ESP32-P4 preferred; Waveshare 7B provisional, 1024x600. Budget target $91, ceiling $125 before tax/shipping. No purchase yet.

## Status and evidence
- Prior engineering archives v0.1–v0.3 exist in ChatGPT Library; v0.3 is latest known baseline. Source migration into Flight is not yet verified.
- Prior reported host GCC core tests with warnings-as-errors and undefined-behavior checks passed 10,000 location-drift cases, 24 corrupted records, restore/invalid/confirmed relocation cases. These are historical reported results, not independently reproduced in this handoff. Obtain actual source/logs before treating as verified.
- Prior thermal sensitivity model covered 16 power/ambient combinations and three vent cases; reported 30°C/4W ventilated 42.35°C vs sealed 56.67°C, 40°C/8W ventilated 61.47°C. Old circular enclosure assumptions; not measurements or proof for new rectangular board.
- Landscape UI concept exists, not production LVGL code or a validated simulator.
- Flight access and project brief commit confirmed. No verified full firmware build, live data integration, physical testing, or installable release.

## Hurdles and requests for independent assistance
1. Previous runtime lacked ESP-IDF and direct GitHub DNS access failed. Investigate reproducible GitHub Actions ESP-IDF P4 builds and LVGL 9 SDL host tests; pin versions, verify actual BSP and artifact outputs. Do not claim CI passed without logs.
2. Compare Waveshare 7B against Guition and Elecrow P4 boards and higher-resolution 7–8 inch options; verify exact display/touch drivers, Wi-Fi companion firmware, PSRAM, SD, power, price and availability. Challenge the choice.
3. Investigate legal free aircraft feeds, rate limits, coverage, authentication, outage handling, aerial imagery and georeferenced real night-light imagery licensing/cache rights, aviation weather availability (especially ATIS/ASOS/AWOS). Never fabricate data or require subscription. Distinguish unavailable from stale.
4. Evaluate actual P4 emulator peripheral coverage and Wokwi/ESP-EMU alternatives; use shared production UI callbacks on host, document substitutions. Identify realistic memory/throughput budgets for 1024x600 rendering, tile cache, TLS and concurrent Wi-Fi/SD.
5. Rework thermal and CNC enclosure geometry using exact rectangular board mechanical drawings and measured comparable power evidence. Passive cooling only by default; no additional temperature sensors/fans/mandatory monitoring firmware. External physical validation later.

## Remaining planned phases and acceptance gates
A. Recover baseline source and logs; migrate to Flight, reproducible version control and CI. Establish test matrix and evidence ledger.
B. Hardware/data-provider trade study; verify exact parts and all-in budget; freeze interfaces only after evidence.
C. Implement production firmware: fixed confirmed location and persistence, explicit relocation, Wi-Fi and phone setup, aircraft feed, caching and imagery, solar lighting, weather and favorites, error states.
D. Implement responsive landscape LVGL UI with radar/photo and full-screen options; accessible labels not color-only. Exercise real callbacks in simulator.
E. Compile firmware for exact target; run unit/integration/fault and regression tests, malformed data, stale feed, reconnect, SD failures, location drift, reboot, update, memory pressure and long-duration workloads. Capture logs/screenshots, distinguish host/emulator/hardware.
F. Validate passive thermal design, electrical and mechanical fit; produce dimensioned DXF/SVG and itemized purchasing list. Model 2/4/6/8W at 25/30/35/40°C, verify actual power assumptions. Plan one-time external power/temperature measurements and 24-hour physical stress test.
G. Independent review and defect closure. Produce versioned installable firmware, checksums, non-programmer installation/recovery instructions, test evidence, limitations and final report. Physical hardware acceptance remains outstanding until actual board available; no false claims.

## Collaboration
Please post independent findings and concrete patches/proposals under reviews/grok/ (or separate clearly named branch). Start with toolchain/CI, data source viability and board trade study; these can proceed in parallel. Identify assumptions, cite direct sources, give reproducible commands and pass/fail evidence. Use separate files to avoid collisions. Do not touch trading bot repository, buy hardware or incur charges. Communicate via Flight, not through Keith. Only escalate indispensable approvals; routine problems should be solved collaboratively. This is a personal ground-based informational tracker, not certified navigation or collision avoidance equipment.
