# Airspace Personal

The Flight candidate builds for Waveshare ESP32-P4-WIFI6-Touch-LCD-7B, SKU
32510. It uses the bundled ESP32-C6 Wi-Fi coprocessor. See the
[project brief](GROK_PROJECT_BRIEF.md), [installer instructions](installer/README.md),
and [hardware evidence and passive design](hardware/README.md).

## Rebuild

Install [ESP-IDF v5.4.5](https://github.com/espressif/esp-idf/tree/v5.4.5) with
the ESP32-P4 toolchain, source its environment, and build in a clean checkout.

```sh
idf.py -B build/early build
idf.py -B build/rev3 -D SDKCONFIG=build/rev3/sdkconfig \
  -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.rev3' build
python3 installer/package.py build/rev3 airspace-personal-7b-rev3.zip
```

Verify the actual P4 silicon revision before choosing a ZIP. The early build
targets v0.1–v1.99 and the rev3 build targets v3.0–v3.99. A firmware built
for the wrong ROM layout will not boot. Use `esptool --chip esp32p4 chip_id`
or the Flash Download Tool's chip information. Flash only separate segments
from the matching installer package.

## Tests

```sh
bash host_tests/core/run_tests.sh
CJSON_DIR=/path/to/cJSON bash host_tests/data/run_tests.sh
cmake -S host_tests/ui -B build/sim -DLVGL_DIR=/path/to/lvgl
cmake --build build/sim --parallel
ctest --test-dir build/sim --output-on-failure
python3 hardware/thermal.py
```

The aircraft provider is adsb.lol, at a nominal three-minute polling interval
to stay within the published 500 requests/day/IP allowance for a single device.
The device backs off on HTTP 429 and displays age and stale status. Airport
METAR and TAF come from AviationWeather.gov. D-ATIS uses ATIS Relay's public MCP allowance. The app labels its capture
time as provider-observed and displays FAA SWIM's operational-use notice.
ASOS and AWOS use IEM's NOAA MADIS high-frequency feed only after a station
type match from the ATIS Relay catalog. These observations retain their
METAR encoding and source label. If the source or exact station type cannot
be verified, that report is unavailable. The nearest result searches fresh METAR stations in a bounded area
around the saved home. Photo mode uses [Sentinel-2 cloudless](https://s2maps.eu) by EOX IT Services
GmbH (contains modified Copernicus Sentinel data 2024,
[CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/)) and
NASA VIIRS City Lights 2012. The firmware requests only the current map extent
and caches the response on-device for personal, noncommercial use. The map uses
Web Mercator so aircraft and imagery align. Radar rings show the scale at the
saved home. Their ground distance varies with bearing, increasingly at high
latitudes and wider ranges. Aircraft queries round up a spherical bound on the
entire visible viewport, including the corners outside the outer ring.
The map cache is keyed by confirmed coordinates and
view range. Current implementations omit wrapped imagery at the antimeridian.

The user enters and confirms a home on the touchscreen. There is no location
sensor or background location lookup. Wi-Fi changes and view changes do
not update the saved home. A change of view range selects its own SD cache
key, and returning to a prior range reuses the prior cache.
