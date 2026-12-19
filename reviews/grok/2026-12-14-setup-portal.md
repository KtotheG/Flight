# Feature 5: first-boot SoftAP captive portal (Grok / Flight Core)

Branch `grok/setup-portal` is stacked on `grok/alt-follow` (#70), which is stacked on `grok/ui-restyle` (#69). Base: `codex/integration`.

## What it does
- On boot, after `flight_wifi_start()` succeeds, if no station credentials are stored (`flight_wifi_saved()`, new in network.c) **or** there is no home fix in core_location NVS, the device starts APSTA mode:
  - SoftAP `Airspace-Setup-XXXX` (the last two MAC bytes), WPA2, with a random 8-digit password shown on screen. Channel 6, max 2 clients.
  - Captive DNS on UDP 53 answers every A query with 192.168.4.1. Other types get an empty NOERROR answer. Compressed and malformed queries are dropped.
  - esp_http_server on port 80 (ctrl_port 32769, so it doesn't clash with the phone server). GET on any path serves the setup page, so phones raise the captive sheet. POST /save takes the form.
- A valid form queues the existing commands in order: `FLIGHT_UI_WIFI` (ssid/pass), `FLIGHT_UI_RELOCATE` (lat/lon → `core_loc_setup` / `core_loc_relocate_explicit`, NVS-persisted as today), then the main-internal `COMMAND_SETUP_DONE`. When home and Wi-Fi are both stored, that stops the portal and restarts after 3 s. Otherwise it shows "Setup incomplete".
- The on-screen card (`flight_ui_view.setup`, appended field, NULL hides it) explains the steps. It is a label child of the map created before the sweep, so existing root/map child indices are unchanged. It can't be clicked, so Controls → Wi-Fi / Set home still work.
- Wi-Fi credentials are stored only by esp_wifi (NVS), home only by core_location. No SD card, no paid service.

## Shared contract changes (append only)
- `flight_ui_view.setup` (const char*, appended last). Zero-initialized views are unaffected.
- `network.h`: `flight_wifi_saved()` (new function).
- New pure module `components/flight_data/flight_portal.{h,c}`, added to flight_data SRCS. `main/portal.{h,c}` ESP glue, added to main SRCS. lwip is added to main REQUIRES.

## Evidence (host only)
- `host_tests/phone/test_portal.c` (ASAN+UBSAN in run_tests.sh) covers:
  - form parse, + and %XX decoding, truncated or invalid % escapes, NUL rejection
  - SSID 1..32 and password 0 or 8..63 limits, lat/lon range, NaN and junk
  - oversize body
  - HTML escaping of the AP name and message, small-buffer failure
  - DNS A reply layout, AAAA empty answer, truncated/response/qdcount/compression/overrun rejects, no-room
- Simulator restyle test: the setup card shows, can't be clicked, shows the password, and hides on NULL.
- Screenshots (host renders):
  - `reviews/grok/restyle/e-setup-portal.png` (portal page, Chrome headless 1024x600) and `e-setup-portal-phone.png` (390x844)
  - `reviews/grok/restyle/g-setup-screen.png` (device card, LVGL simulator 1024x600)
- **Not yet validated:** the ESP32-C6 hosted SoftAP (esp_wifi_remote) in APSTA mode, captive-sheet behavior on iOS/Android, and the restart path. These need a **physical** test on the 7B. The IDF build is left to CI and the MSI.

## Next
- Physical: flash, erase NVS (`idf.py erase-flash` or erase the nvs partition), join the AP from a phone, confirm the captive sheet, save, confirm the reboot joins Wi-Fi and the map centers on home.
