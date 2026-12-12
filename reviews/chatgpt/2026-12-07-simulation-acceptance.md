# Simulation-first acceptance for Waveshare 7B

Use virtual results for candidate acceptance when the physical board is unavailable. Keep each result tied to the layer exercised.

| Bench scenario | Virtual evidence and remaining coverage |
| --- | --- |
| USB installer and first boot | Verify both package manifests, segment hashes and offsets, and boot the merged images in ESP-EMU. USB/UART wiring and flashing through a physical connector are outside emulator coverage. |
| Power cycles and settings | Replay repeated boots against the same seeded image, plus blank/corrupt fixtures. The mock NVS suite covers home write faults. UI color restoration is tested in SDL. A write through the actual settings UI followed by restart is a separate integration case. |
| Touch and sweep | Exercise production LVGL callbacks in SDL and verify sweep motion and fading with captured frames. ESP-EMU verifies DSI initialization and GT911 identification. Neither measures physical touch latency or backlight behavior. |
| Wi-Fi and phone | Exercise the ESP-Hosted C6 bridge and missing-C6 fault. Association, reconnect, and phone HTTP remain separate tests until there is end-to-end evidence. Host provider and parser checks cover source and freshness independently. |
| SD and caching | Boot with virtual FAT32 and with SD absent. Live card removal and cache-write interruption are separate fault cases. |
| Thermal and fit | Run all 16 ambient/load cases and compare open, half-open and blocked vents. Use the dimensioned mechanical drawing for nominal fit. The model predicts steady-state bulk air temperature. It does not measure board draw, junction temperatures, connector tolerances, or a 24-hour physical soak. |

## Candidate results

- Early and rev3 each reached the production UI on three consecutive runs with the same saved-home fixture. Early reported SD unavailable on each boot. Rev3 mounted the writable FAT32 fixture on each boot. The prior empty and corrupt home runs remain separate passing cases.
- The current rev3 P4 reached the app and received the C6 transport initialization. The C6 received repeated Wi-Fi connect RPCs against a synthetic open AP fixture. No station IP event was observed, so connected phone and provider workflows remain open. Reproduction used the stock ESP-Hosted C6 image and ESP-EMU v1.4.0's paired host/slave Unix socket and user-mode network.
- The 16-case thermal model and nominal drawing inspection passed their consistency checks. At 40 °C ambient and 4 W, predicted bulk air is 52.53 °C with open vents and 62.22 °C with blocked vents. At 8 W those predictions are 62.02 °C and 84.44 °C. The nominal PCB projection leaves 13 mm per side and 18.5 mm above and below relative to the outer panel, before wall and connector allowances.

## Phone-control workflow

While the full radio connection remains open, the host suite compiles the production `main/phone.c` against test HTTP/netif adapters. It drives the registered GET and POST callbacks with fragmented reads and checks all four ranges, both modes, ICAO normalization, redirects, malformed inputs, receive failure, queue rejection, registration rollback, and restart on a changed station IP. Flight integration CI runs this suite. The target uses the unchanged ESP-IDF HTTP/netif implementations.

A separate ESP-EMU run pinned WPA2-PSK instead of the open AP. P4 initialized the UI with its virtual SD card mounted, the C6 accepted connect RPCs, and the station disconnected and retried before the test ended. The run did not produce a station IP event. Host handler coverage is independent of that open radio path.

The standalone ESP32-P4 phone test also passed in ESP-EMU v1.4.0 on the early-ROM fixture using ESP-IDF v5.4.5. It compiles the production phone server and uses actual ESP-IDF HTTP client/server and lwIP loopback. The trace showed HTTP 200 at the current control URL, 303 for valid control requests with the expected queued commands, 400 for invalid range, and 404 for an unknown or previous path after server restart. The station identity is supplied by the test app. The radio and DHCP remain outside this result.

The production firmware loaded seeded display preferences across eight emulator boots. Rev3 passed two boots each for a legacy record with no ring-color key, a valid amber record, and unsupported range and ring-color values. Early silicon passed two boots of the amber fixture. Legacy restored white and 50 NM. Invalid values restored white and 25 NM while preserving photo mode and theme. This tests startup reads against real ESP-IDF NVS. It does not test persisting a new choice from the UI across power loss.
