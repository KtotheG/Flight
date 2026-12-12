# Aircraft freshness remains open · 2026-12-12

Host baseline `b6dc3cea683aaf1ed068dd368fea74a67220f9ac`. No firmware changes.
Historical paired runs recorded 122/175 nearest-marker frames with snapshot age
within five seconds. Only **68/175** positions were that recent. A fresh
snapshot contained an older position in 54 of those frames.

## Timing from archived paired runs

[Data from adsb.fi](https://adsb.fi). [Six prior runs and CI links](https://github.com/KtotheG/Flight/blob/411070cb925ccbef1df3d5d7ce72932e2bda6cd8/reviews/timing/README.md).
Recovered provider time and same-track steps from the original runner-stamped
UART logs. Cross-checked every published position, fetch timestamp and
available frame timestamp against the numeric extracts at `411070c`.
These were six different experimental builds and runner loads. They cannot
measure current firmware performance or the upstream service's intrinsic
update rate. The earlier [Phoenix study](../grok/2026-12-10-aircraft-pipeline.md)
reported source advancement but did not time the display.

| Measurement | Median | In band |
|---|---:|---:|
| Provider timestamp step between publications in one run | 10,000 ms | 0/175 |
| Same aircraft position timestamp step at successive draws | 9,783 ms | 2/130 |
| Position age at provider snapshot | 868 ms | 152/175 |
| Position age at runner FETCH | 3,935 ms | 127/175 |
| Snapshot age at runner FRAME | 4,179 ms | 122/175 |
| Position age at runner FRAME | 5,857 ms | 68/175 |

Steps use 3–5 s inclusive. Ages use 0–5 s inclusive. There were 181 primary
fetches and publications, six without observed frames. This gives 175
within-run publication gaps and, separately, 175 frames. The trial sets
same-track delta to -1 when comparison is unavailable, including first
frames and identity changes. The 130 comparable pairs include 14 unchanged
positions. Neither in-band step also met the position age threshold.
The 95th percentile position age at FRAME was 30,047 ms and the maximum
61,429 ms. [Full distributions](stats.txt) use nearest-rank p95.

[Numeric rows](paired.csv) use Unix milliseconds except sequence and
same-track delta (ms). FETCH and FRAME use runner UTC when UART messages
arrived. FRAME follows the nearest marker draw and final flush callback.
The extraction checks the frame position against device UTC minus reported
age and verifies every comparable delta. Position age equals observation
UTC minus position timestamp. Snapshot age subtracts provider time instead.
Do not use simulated UTC as observation time or scale ages by emulator speed.
Runner logging delay and provider clock skew remain unknown. This cannot
establish physical panel latency or a stale-marker defect. In particular,
production age uses seen_pos plus time since receipt and excludes the
provider-to-receipt offset measured here.

## Reproduce offline

From repository root with cJSON 1.7.19, LVGL 9.3.0, the existing simulator
build using host_tests/ui/lv_conf.h and pkg-config for SDL2 and libcurl.
This run used SDL 2.30.12 and the dummy driver.

```sh
export LVGL_DIR=/workspace/flight-tools/lvgl CJSON_DIR=/workspace/flight-tools/cjson
export LVGL_BUILD=/workspace/Flight/build/simulator
export PKG_CONFIG_PATH=/workspace/flight-tools/sdl/lib/pkgconfig
bash host_tests/data/run_tests.sh
python3 host_tests/aircraft/stats.py < reviews/aircraft/paired.csv
bash host_tests/aircraft/run.sh
python3 host_tests/aircraft/replay.py
```

Existing data suite passed including cadence, quota, expiry, display wake
and foreground dispatch. [Three-frame synthetic check](frames.txt) passed
exact replay, a source update with a held position and exclusion of a 61 s
position. Timestamp replay result on this host, in integer milliseconds
(0 means below clock resolution in this sample):

```
175 timestamp pairs verified with 64 marker draws each
parser ms (min median p95 max) 0 0 1 1
parser through SDL final flush ms (min median p95 max) 13 14 25 36
```

Replay reconstructs the nearest position's seen_pos from each archived
provider/position pair. All coordinates and IDs are synthetic, with 63
extra synthetic tracks to fill the map. Each frame must round-trip its
timestamps and receive all marker draw events. The measurement starts
after input is read and ends at LV_EVENT_FLUSH_FINISH on the last flush.
It includes the production near parser, acceptance, expiry, map projection
and UI with forced full refresh. No network, RTOS contention, weather,
imagery, wall-clock playback or physical display is included. Do not add
these durations to the runner data to claim live results.

The original logs are optional for regenerating paired.csv in this workspace.

```sh
cd /workspace/work
python3 air55/host_tests/aircraft/extract.py b94c6f0=previous32.log fd45333=fd32.log \
  1d3c70e=head33.log 90c71f6=slot34.log 0832401=lane35/reuse.log 9cb73e8=lane35/stack.log \
  | diff - air55/reviews/aircraft/paired.csv
```

## Live attempt and limits

The [public API terms](https://github.com/adsbfi/opendata/blob/main/README.md)
checked Dec 12 specify personal use, attribution and at most one request per
second. Explicit `bash host_tests/aircraft/run.sh --live` uses the Phoenix
fixture at 25 NM radius (50 NM query), at most 31 attempts spaced four seconds
apart, no retries or fallback, stop on first error. Both initial and approved
network retry stopped on attempt one (curl receive failure, HTTP 0). A header
diagnostic reported CONNECT tunnel 403 from the proxy. No fresh payload was
available. No conclusions about provider availability follow.

F rows give frame index, monotonic start and receipt, receipt UTC, provider
UTC, monotonic and UTC final flush, body bytes and retained records. P rows
give each drawn position's age at provider and flush, adjacent draw identity
match flag and position timestamp delta (ignore delta if unmatched).
Times are milliseconds. Compare provider steps separately from matched
position steps. Repeat on a network permitting the personal API and on the
target with synchronized clocks before considering gate closure. Independent
review pending.
