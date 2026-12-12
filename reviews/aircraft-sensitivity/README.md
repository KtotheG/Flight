# Aircraft freshness sensitivity · 2026-12-12 UTC

For the six earlier [paired captures](../timing/README.md), faster drawing alone cannot deliver sustained freshness. The first row is observed. The rest are counterfactuals with fixed archived inputs, request timing and identities. These are alternatives, not additive savings. They do not measure #31's effect.

| Nearest-marker scenario | Median position age (ms) | Within five seconds / 175 | Also advanced 3–5 seconds / 130 comparable observations |
|---|---:|---:|---:|
| Archived FRAME | 5857 | 68 | 0 |
| Halve each PUBLISH to SUBMIT wait | 5473 | 75 | 0 |
| Remove that wait completely | 4963 | 88 | 0 |
| Replace FETCH to FRAME with synthetic host cost | 3949 | 127 | 1 |
| No delay after FETCH | 3935 | 127 | 1 |
| At provider snapshot itself | 868 | 152 | 2 |

Of 107 observed late positions, 23 were already late at the source, 25 crossed the limit by FETCH, and 59 more by FRAME. Six more publications without frames are excluded. Source step is between position timestamps of the same aircraft across adjacent frames. Longest streaks in results.txt count observed frames meeting the age threshold only, split at trial boundaries, without assuming continuous wall-clock coverage. The historical runner includes emulator and UART overhead. The 6–18 second provider timestamp gaps reflect sampling on those runners, not evidence of the service's inherent update frequency. Avoid scaling position ages by emulator speed or assigning the entire FETCH offset to network time.

The synthetic host check used the UI, parser and map from combined tree 7441674a5aa2bd2f2cd961f4ddaee3518de61204, artificial geometry, 64 markers per frame and SDL dummy final flush. Parser through flush took median 14 ms and p95 22 ms. No foreground weather load, physical hardware or live feed. For the next comparison hold polling constant and measure matched BEGIN, FETCH, PUBLISH, SUBMIT, panel flush and provider timestamps on the actual target. Compare same-track age and advancement jointly.

## Reproduction

Use the evidence checkout at 161ac4f and a separate combined source checkout. Run in this directory. The sensitivity calculation uses recorded host.txt. Replaying on another host will change timings.

```sh
python3 -B sensitivity.py "$EVIDENCE" | diff - results.txt
export LVGL_DIR=/workspace/flight-tools/lvgl CJSON_DIR=/workspace/flight-tools/cjson
export LVGL_BUILD=/workspace/work/detail-ui PKG_CONFIG_PATH=/workspace/flight-tools/sdl/lib/pkgconfig
bash replay.sh "$EVIDENCE" "$PRODUCT" > replay-local.txt
tail -3 replay-local.txt
```
