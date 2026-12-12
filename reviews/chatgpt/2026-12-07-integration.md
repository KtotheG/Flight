# Airspace Personal v0.4.0 candidate evidence

The candidate source is integrated at `1555423`. The GitHub review is
[Flight PR #3](https://github.com/KtotheG/Flight/pull/3). Grok's core and the
PR #2 correction were included on the integration branch. An independent
integration review is requested. Main remains unmerged.

| Check | Result |
| --- | --- |
| Historical v0.3 core, session policy, dual-slot and mock NVS workflows | Passed |
| Reviewed core on GCC ASan and UBSan | 52 cases, 36,832 checks, four passing test executables. Leak detection disabled locally because LeakSanitizer failed under the sandbox tracer. |
| Portable data regressions | Passed with GCC warnings as errors and UBSan. Covers empty and malformed data, report identity and freshness, ASOS/AWOS taxonomy, coordinate projection, antimeridian handling and cache-key material. |
| 1024×600 LVGL 9 SDL pointer workflow | Passed. Real SDL events drive range, mode, theme, aircraft selection, all five tabs, keyboard, report scrolling, relocation confirmation/cancel and offline fixture state. Screenshot includes decoded live-source aerial JPEG and VIIRS PNG fixtures. |
| Exact Waveshare 7B build | ESP-IDF v5.4.5, Waveshare BSP 2.0.0, LVGL 9.3.0 and ESP-Hosted 1.4.7. Both P4 ROM revisions compiled and linked. Each app is approximately 1.42 MB in an 8 MB partition. |
| ESP-EMU v1.4.0 | Both builds reach the production UI. Rev3 accepts a seeded NVS record, rejects a corrupt one and reports absent SD. Rev3 also mounts a FAT32 SD image and survives a missing C6 with the card mounted. |
| C6 bridge | Emulated stock ESP-Hosted 1.4.7 C6 responds to P4 SDIO and Wi-Fi RPC startup on the final firmware build. No provisioned network association was exercised. |
| Installer | Both ZIPs reopen and all extracted segment hashes match. Instructions use the GUI Flash Download Tool and keep the NVS partition separate. |
| Passive enclosure | Manufacturer dimensions cross-checked. The 16-case thermal matrix and rear vent layout are review artifacts. Physical fit, actual workload power and steady-state temperatures remain open. |

See [build and test excerpts](validation.log), [the SDL framebuffer](sdl-1024x600.png),
[the emulator runner](../../host_tests/emulator/README.md), and
[the thermal table](thermal.csv). Individual packages contain checksums.
The official Espressif emulator showed DSI startup and the real GT911 driver
reading a simulated idle controller. It does not establish physical touch,
panel orientation, radio performance or card durability. Wokwi documents P4
preview boards but no exact 7B kit for this workflow. esp32sim lists draft P4
support with a Waveshare 3.5-inch board demo. Neither was used to make test
claims. [ESP-EMU coverage](https://github.com/espressif/esp-emulator/blob/main/docs/guides/FEATURES.md).
[Wokwi hardware coverage](https://docs.wokwi.com/guides/esp32).
[esp32sim](https://github.com/mikroverk/esp32sim).

## Data observed over HTTPS from the host

- adsb.lol returned positioned aircraft and normal fields including `seen_pos`
  and ground altitude at the JFK-area probe point. The default interval is
  180 seconds, up to 480 requests per day from one device.
  [Provider limits](https://www.adsb.lol/docs/open-data/free-adsb-api).
- AviationWeather.gov returned a KJFK TAF with ISO UTC issue time and
  validity, and geographic METAR results including KJFK, KLGA and KEWR.
  [API](https://aviationweather.gov/data/api/).
- ATIS Relay returned KJFK D-ATIS and an empty report for KSMQ. The same
  public MCP route classified KSMQ as ASOS and KBLM as AWOS-3PT. The shared
  rate budget allocates at most 72 D-ATIS and 24 catalog requests per day
  in steady state. [ATIS Relay MCP](https://atisrelay.com/developers/mcp).
- Iowa Environmental Mesonet returned high-frequency NOAA MADIS rows
  with a `MADISHF` marker for KSMQ and KBLM. The firmware requires that
  marker, exact ICAO and catalog type, and labels the METAR encoding.
  [IEM source](https://mesonet.agron.iastate.edu/request/download.phtml).
  [NOAA MADIS source](https://madis.ncep.noaa.gov/madis_OMO.shtml).
- A matching bbox request returned a 592×488 USGS NAIP JPEG and a
  592×488 NASA VIIRS City Lights 2012 PNG at EPSG:3857. Both were decoded
  through production LVGL widgets. NAIP availability is US-region dependent.
  [USGS service](https://imagery.nationalmap.gov/arcgis/rest/services/USGSNAIPPlus/ImageServer).
  [NASA GIBS](https://www.earthdata.nasa.gov/data/tools/gibs).

## What the emulator found

The pinned ESP-Hosted RX task returned when the C6 probe failed, aborting
an early-ROM image. Suspending that failed task kept the UI responsive.
With an emulated SD card mounted, the same fault deinitialized the entire
SDMMC driver and triggered a queue assertion on the next SD operation.
The build now isolates the C6 failure and teardown to slot 1. A subsequent
rev3 run with the same SD image and absent C6 passed without the assertion.
This derives two targeted source fixes during CMake configure while leaving
the registry package and checksum lock intact.

## Remaining validation

Run real USB flashing, backlight and touch calibration, live Wi-Fi and
phone controls, reconnect and switching networks, and SD removal/cache
reuse on the exact board. Record p95 UI latency, minimum free heap and
sustained full-load power. Complete the 24-hour passive-enclosure procedure,
physical fit checks and independent review before release.
