# RainViewer precipitation cache host checks

This ports the prior #25 tile projection, pixel sampling and restricted
manifest path handling (8b6b2dd) onto b6dc3ce. Scope here is the download
and publication module. The application owns scheduling and UI behavior.

[RainViewer personal-use example](https://github.com/rainviewer/rainviewer-api-example/tree/947b905421212735aa8661e063aa01f4a1dd02e3)
and [provider API](https://www.rainviewer.com/api.html). Keep this optional
and off by default. Show RainViewer.com attribution, UTC observation time,
stale state and coverage caveat. Tile addresses disclose the viewed region.
Blank areas may lack coverage. This is regional information for personal
use and cannot establish safe conditions.

* Past radar only, Universal Blue, fixed HTTPS hosts, 256 px, zoom 0–7.
  At most eight tiles per complete frame. One exchange per poll, one
  second minimum between exchanges, five minutes after successful
  publication for the same viewport. Expired data or a different viewport
  can trigger an earlier refresh. HTTP 403/429 blocks all viewports for at
  least an hour. Longer Retry-After delta seconds extend the block.
* Two reusable 2,457,600-byte PSRAM canvases at most. One 262,145-byte
  HTTP response allocation at a time. The JSON tree, TLS and LVGL decoder
  require additional transient memory. Metadata is capped at 8192 bytes,
  eight nesting levels and 256 commas. Decode requires 256×256 PNG with
  samples of at most eight bits and a bounded inflate output.
* Poll outside the display lock. Serialize the result handoff with the
  next request. Publish under the lock using the current viewport. Hide
  cached pixels on viewport mismatch or invalid time. Mark stale offline,
  on failure or at 900 seconds. Hide at 1800 seconds.

With CJSON_DIR pointing to cJSON 1.7.19, LVGL_DIR to LVGL 9.3.0 and
UI_BUILD to the built host_tests/ui CMake directory, ran these commands.

```text
bash host_tests/data/run_tests.sh
Flight data parser and freshness regressions passed
ICAO parser short-input bounds checks passed
Aircraft pipeline cadence, staleness, nearest-first, quota and squawk tests passed
Map cache framing and truncation checks passed
Radar view: 0 lookups, 0 requests
Photo cache revalidation, offline reuse and retry deadline passed
Display wake passed: 500 arrival phases, coalescing, FIFO, timeout and allocation fallback
Startup AWC requests: 1
AWC reuse, station isolation and shared throttling passed
Foreground dispatch passed 128 states over six draws each

bash host_tests/radar/run.sh
Radar pixels passed: 38 canvases, nearest BGRA, alpha, clipped edges and seam ownership
Radar passed: manifest, mocked HTTPS, LVGL decode, cache, OOM, 429, invalid depth, viewport switch
```

The ASan/UBSan harness also checks rollback, 403 after a partial frame,
opaque identifiers, corrupt paths and the two-canvas allocation ceiling.
Host tests use fixture HTTPS and mock BSP locks, clock, connectivity and
PSRAM allocation. No new live provider check, target build, simultaneous
aircraft/map memory measurement or physical test here.

## CI execution

Flight integration runs this same sanitizer harness after building the SDL
simulator. It uses the existing pinned checkouts and simulator library.
The runner exits on any sanitizer failure. The workflow command passed
locally with leak detection disabled for the traced Cloud sandbox.

## Weather radar control

Weather radar is available on the bare map, next to Controls. Its label
shows Off, On (45%), or On (75%). The independent map style control in
the toolbar says Map: Radar or Map: Photo.

The 1024×600 SDL pointer workflow passed. It enabled weather radar from
the bare map, checked each label and matching overlay state, and verified
that the map mode is separate. The overlay in this test is synthetic.
