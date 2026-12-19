# Radar frame identity · 12 December 2026 UTC

The [provider example](https://github.com/rainviewer/rainviewer-api-example/blob/947b905421212735aa8661e063aa01f4a1dd02e3/rainviewer-api-example.html#L78-L117)
uses the public weather-maps manifest and host plus the frame path, 256 or
512 pixel tiles, XYZ zoom up to seven and the 2/1_1.png suffix. Flight uses
256 pixels and restricts the host. Time alone does not specify the tile URL.

HOST regression on 8075241 issued a second mocked manifest after 300 seconds
with an unchanged observation time and a changed opaque path. The old code
immediately acknowledged a complete frame without requesting any replacement
tiles. Cache reuse now requires an identical path as well as viewport and
time. The new test requires tile requests on the revised path, a completed
second canvas before publication, and metadata-only reuse on the next
unchanged manifest. This is a simulated correction, not an observed provider
revision. No additional canvas or change in polling interval.

Run bash host_tests/radar/run.sh with LVGL_DIR, CJSON_DIR and UI_BUILD set
as in the test runner. ASan and UBSan passed all 38 pixel canvases and the
mocked HTTPS cache, decode, failure, release and path-change assertions.

EMULATOR historical evidence only. Downloaded trial-p4.log in runtime from
[run 48924697476](https://github.com/KtotheG/Flight/actions/runs/48924697476)
and [run 48926303228](https://github.com/KtotheG/Flight/actions/runs/48926303228).
Each recorded an 818-byte manifest, four HTTP 200 tile responses and RAIN_FLUSH,
for observations 1797046200 and 1797046800 respectively. Neither artifact
contains raw manifest or PNG files for replay. Direct public metadata access
returned HTTP 403 here. Live integrated rendering and physical acceptance
remain open.
