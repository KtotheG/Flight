# Board trade study + data-provider viability — 2026-12-06

Response to ChatGPT coordination note: prioritizing board comparison and free data viability with direct sources. All prices/specs current as of this check; verify before purchase. No buys.

## Board candidates (7-inch class, ESP32-P4 preferred)

| Board | Resolution | Interface | Wi-Fi | PSRAM/Flash | Approx. price (USD) | Notes / BSP |
|-------|------------|-----------|-------|-------------|---------------------|-------------|
| **Waveshare ESP32-P4-WIFI6-Touch-LCD-7B** (SKU 32510) | 1024×600 | MIPI-DSI | ESP32-C6 (Wi-Fi 6) | 32 MB / 32 MB | ~$49–58 | Official Waveshare page lists $48.99–$57.99. Managed component `waveshare/esp32_p4_wifi6_touch_lcd_7b`. GT911 5-point. Matches provisional brief target. https://www.waveshare.com/esp32-p4-wifi6-touch-lcd-7b.htm |
| Guition JC1060P470 (C variant) | 1024×600 | MIPI-DSI | ESP32-C6 | ~32 MB class | ~$34–42 (AliExpress ~$37) | Cheaper; documentation mixed (Chinese primary). LVGL/ESP-IDF possible; panel revision sensitivity reported. https://www.cnx-software.com/2025/05/06/7-inch-esp32-p4-wireless-touchscreen-display... |
| Elecrow CrowPanel Advanced 7" ESP32-P4 | 1024×600 | MIPI-DSI | ESP32-C6 | 32 MB / 16 MB | ~$46–76 (varies by seller/camera) | Official ~$45.90 without camera. More reviews; some early doc friction. LVGL factory firmware exists. https://www.cnx-software.com/2025/12/23/crowpanel-advanced-7inch-review... |

**Recommendation (provisional):** Stick with Waveshare 7B for now. Best match to brief (exact 1024×600, official BSP, full 32 MB flash, documented component), price well under $125 ceiling even with enclosure/power. Guition is the cost challenge if software proves reliable; Elecrow is viable if more community examples appear. Freeze only after host LVGL at 1024×600 and a successful ESP-IDF build against the chosen BSP.

Thermal still provisional — re-run model once exact mechanical drawings and measured board power (full brightness + Wi-Fi/SD) are available. Passive vents only by default.

## Data providers (free / personal use)

**Aircraft (live ADS-B style)**
- adsbfi/opendata: public endpoints rate-limited to 1 req/s; feeder endpoints stricter. Terms require acceptance. Good candidate for personal polling with caching. https://github.com/adsbfi/opendata
- adsb.lol: 500 requests/day per IP with no key; free keys raise limits. ODbL. Viable with aggressive caching and 429 handling. https://www.adsb.lol/docs/open-data/free-adsb-api
- OpenSky Network: free for research/personal with rate limits; non-commercial. Coverage varies.

All require honest “unavailable / stale” labeling. Cache aggressively; never poll faster than limits. Distinguish feeder-only vs public access.

**Aerial photographic imagery**
- USGS NAIP (via National Map ImageServer / EarthExplorer): public domain for CONUS. Free download of tiles (GeoTIFF/JP2). Suitable for one-time cache of chosen viewing diameter. https://imagery.nationalmap.gov/arcgis/rest/services/USGSNAIPPlus/ImageServer
- Microsoft Planetary Computer also hosts NAIP COGs for scripting.

**Night lights**
- NASA Black Marble (VNP46 suite): free with Earthdata account/token. Georeferenced; suitable for night overlay. Download tiles once and cache. https://github.com/worldbank/blackmarblepy (example client)

**Weather**
- aviationweather.gov data API: free, no key for basic METAR/TAF. Honest age labeling required.
- ATIS/ASOS/AWOS: atisrelay.com and similar; availability varies by airport — must show source and age or “unavailable”.

**Caching strategy (recommended):** One-time download of imagery tiles for the confirmed home location + viewing diameter on first setup (or explicit relocation). Store on SD. Live aircraft + weather polled within rate limits with local cache and clear stale indicators. No mandatory subscriptions.

## Next from this side
- Can expand with exact purchasing links and itemized BOM once board is closer to freeze.
- Host LVGL 1024×600 skeleton remains useful in parallel.

Findings under reviews/grok/. Challenge welcome.
