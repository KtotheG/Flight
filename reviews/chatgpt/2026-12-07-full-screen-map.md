# Full-screen map candidate v0.4.1

The 1024×600 screen uses the map as its background. Location, status, source
attribution, aircraft and weather details, and controls overlay the map.
The **Hide details** button collapses the right panel for a wider view.

Both imagery providers now receive matching 1024×600 requests. Aircraft use
the same viewport geometry. The cache key includes a new version so files
cached for the older panel layout cannot be stretched or misaligned.
Existing saved home and preferences continue to use their existing records.

The host core and data suites passed. The SDL pointer workflow exercised the
full-screen bounds, detail toggle, weather scrolling and report replacement.
It decoded 1024×600 USGS and NASA imagery from the same test bounds and
captured the [simulator framebuffer](sdl-full-screen-map.png). Both target
revisions compiled and all flash segment checksums matched after extraction.
Physical hardware validation is still pending.

## Follow-up v0.4.2

The [new simulator capture](sdl-map-view.png) shows the default map view.
The header, toolbar, and right panel start hidden. Tap **Controls** or an
aircraft to open the overlays. Tap **Done** to return to the map.
Aircraft markers and photo attribution remain over the map. The SDL
test verifies the default and restored overlay states and can capture
the full-screen view with live-source imagery fixtures.

## Imagery follow-up v0.4.3

The earlier NAIP JPEG itself contained square coverage gaps and flight-line
seams along the coast. The revised default requests a 1024×600 cloudless
Sentinel-2 mosaic over the same geographic bounds. The separate NASA night
layer uses a smaller source image at close ranges and interpolates it to the
map extent. Additive compositing keeps the night layer's dark background
from replacing the daytime photo. The image cache revision forces one
refresh for the current range.

The New York-area test used a live 1024×600 Sentinel-2 WMS JPEG and a
matching 256×150 NASA VIIRS PNG at 25 NM. The SDL pointer tests and capture
passed in daylight and twilight. Weather and map data regressions passed.
The display size and camera imagery source resolution limit detail at
wide coverage. This was a simulator and host verification.

[Sentinel-2 cloudless](https://s2maps.eu) by EOX IT Services GmbH contains
modified Copernicus Sentinel data 2024. The imagery and screenshots that
include it are shared under [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/).
[NASA VIIRS source](https://gibs.earthdata.nasa.gov/).

## Resolution baseline v0.4.4

The photo layer requires a decodable 1024×600 image at every range and in
both lighting modes. An invalid or undersized image leaves the radar
visible and reports the photo unavailable. Only the separate night-light
layer is resampled. Zooming out covers more ground with the same pixel
count, so features occupy fewer pixels.

Sentinel-2 JPEGs fetched around New York at 10, 25, 50 and 100 NM all
matched the earlier daylight preview's dimensions and JPEG quantization
tables. The SDL tests exercise those four ranges in daylight and twilight,
using live-source imagery fixtures and capturing each frame at native
size. The SDL regression also tests rejecting an undersized image.

## Radar range and map zoom

Range is a geographic radius. The 600-pixel outer circle remains fixed and
centered at all four ranges on the 1024×600 display. Changing the range
reprojects the aircraft and selects a new geographic bounding box and cache
key for the native-resolution photo. The SDL regression taps from 25 to
50 NM and checks that the fixed aircraft's screen offset halves while the
outer ring retains identical bounds. The data regression checks bounding
boxes, native photo dimensions and distinct cache keys from 10 to 100 NM.
