# Aircraft pipeline evidence — 2026-12-10

Branch `grok/aircraft-pipeline`, based on `codex/integration` `2fd8fc389e696386488aa8dad4d128c498f4b506`.
Pipeline commit: `ac459055774cb11c652bdcc3381be8ec431a7649`.
CI below ran on `569465eb79839fc7d0081a128318a11bfbdb5e6d` and was green (11/11) before this paragraph was added.
Adding the URLs creates a later documentation commit. That commit does not change the feed.
Its own check runs are whatever the pull-request head shows after this file update.
This note is host and VM evidence. It is not an emulator run and not a physical-board run.

## What changed

adsb.fi is the primary provider at a 4 s start-to-start interval (`FLIGHT_FEED_INTERVAL_MS`).
adsb.lol is the fallback only after adsb.fi has failed and is still in backoff.
The UI task copies a snapshot. The HTTPS call runs on `flight_traffic`.
Position time is the provider `now` minus `seen_pos`. The map drops a position
once that age exceeds 60 s. The 64-aircraft cap keeps the nearest to home.
Squawk, emergency, and readsb `dbFlags` (military = bit 0) are on `flight_aircraft`.
`flight_aircraft_alert_eligible` is true only when the record is positioned and
the provider-derived age is at most 30 s. `ownOp` is not parsed.

## Contract other branches consume

Appended to `flight_aircraft` (zero-initialized if an older caller does not set them):

- `squawk[5]` — four octal digits, or empty when absent or invalid
- `emergency` — `FLIGHT_EMERGENCY_UNKNOWN` when absent; `FLIGHT_EMERGENCY_NONE` is a real value and is not zero
- `db_flags` — `-1` when the parser saw no `dbFlags`; otherwise the readsb bitfield
- `military` — true only when `db_flags` was present and `db_flags & 1`
- `positioned`
- `position_time_ms` — provider `now` minus `seen_pos`, Unix milliseconds; 0 if the provider omitted `now`
- `distance_nm` — from home after `flight_traffic_parse_near`; `-1` from the old `flight_traffic_parse`

Appended to `flight_traffic`: `provider_now_ms`, `provider_skew_ms`, `provider_time_known`, `provider[16]`.

`flight_traffic_parse` keeps its old signature and provider order, and still rejects `seen_pos` above 120.
Production uses `flight_traffic_parse_near`, which orders by distance from home and rejects `seen_pos` above 60.
New feed API: `components/flight_data/include/flight_feed.h`.

## Provider decision

adsb.fi public API, read 2026-12-10 from
https://raw.githubusercontent.com/adsbfi/opendata/main/README.md
(base URL `https://opendata.adsb.fi/api/`, also https://github.com/adsbfi/opendata/blob/main/README.md):

- `GET /v3/lat/{lat}/lon/{lon}/dist/{nm}` up to 250 NM
- public endpoints limited to 1 request/second; HTTP 400/401/403/404/429 count toward that limit
- personal, non-commercial; cite adsb.fi and link https://adsb.fi
- no daily cap is stated; the service can suspend access

4 s is inside the requested 3–5 s gate and is 0.25 of the published 1/s limit.
A request is never started on the same provider sooner than 1 s.

adsb.lol keyless, read 2026-12-10 from
https://www.adsb.lol/docs/open-data/free-adsb-api
(page text: published and updated 2026-12-04):

- 500 requests/day/IP, no key
- fixed 24 h bucket aligned to the Unix epoch
- over-quota HTTP 429 includes `Retry-After`
- ODbL 1.0: https://www.adsb.lol/docs/privacy-license
- point URL already used by this repo: `https://api.adsb.lol/v2/point/{lat}/{lon}/{nm}`

500 requests cannot sustain 4 s all day (about 33 minutes). The fallback therefore
counts every attempt, persists the count in NVS (`ac_quota`), and refuses further
adsb.lol calls until the next UTC day. It is not on the success path.

Field meanings: https://github.com/wiedehopf/readsb/blob/dev/README-json.md
(`seen_pos`, `squawk`, `emergency`, `dbFlags`: `military = dbFlags & 1`).
Live adsb.fi `now` on this VM was Unix milliseconds (`1796911490001`), not the
seconds the readsb file format describes. The parser accepts both.

## ECC

`opendata.adsb.fi` presented a P-256 leaf this session (OpenSSL  `s_client`,
verify return code 0): subject `CN=adsb.fi`, SAN `DNS:adsb.fi, DNS:*.adsb.fi`,
issuer Google Trust Services WE1, public key prime256v1. `sdkconfig.rev3` sets
`CONFIG_MBEDTLS_HARDWARE_ECC=n` with TLS verification left on. That is the same
line as PR #7 `codex/connectivity-guard` commit `f08fef56acf4b37fffb48220379c44b782074312`.
PR #7 is not merged here; this branch copies that one setting because the
integration rev3 profile does not have it. This session did not re-run ESP-EMU
and did not flash a board.

## Host tests

Command, on this VM, gcc 13.3.0, cJSON v1.7.19:

```
CC=gcc CJSON_DIR=/tmp/cjson bash host_tests/data/run_tests.sh
```

```
Flight data parser and freshness regressions passed
ICAO parser short-input bounds checks passed
Aircraft pipeline cadence, staleness, nearest-first, quota and squawk tests passed
```

`host_tests/data/test_aircraft_pipeline.c` drives `flight_feed_poll` through a
mock HTTP callback (no sockets). It checks:

- five provider fetches at 0, 4, 8, 12 and 16 s, and no fetch on the in-between calls that only expire and redraw
- adsb.lol is not called on that success path
- position time `1796911490001 - 3250` for `seen_pos` 3.25, which is not the device receipt time
- age 3.25 s at receipt, not eligible 28 s later; `seen_pos` 45 kept but not alert-eligible; `seen_pos` 61 dropped by the near parser and kept by the legacy parser
- an unpositioned squawk 7700 is absent; a crafted unpositioned record is not alert-eligible
- 70 provider-order records, farthest first, reduce to the nearest 64
- HTTP 429 uses `Retry-After` 120 s, and 60 s when the header is absent
- HTTP 503 backs off 8 s then 16 s; timeout and status 0 are separate classes on that same backoff
- HTTP 404 backs off; a 200 with `{` does not replace the previous snapshot
- failure jitter stays within ±10% of 8 s
- the 500th adsb.lol request is allowed and the next one is not; a stored blob restores that cap; the next UTC day starts at zero
- after adsb.fi recovers, later polls do not stay on adsb.lol
- a range-change expedite waits for the 1 s floor and does not skip a failure backoff

CI wiring: `host_tests/data/run_tests.sh` (called by `.github/workflows/flight-integration.yml`)
and a new `aircraft` job in `.github/workflows/host-tests.yml`.

GitHub Actions on `569465eb79839fc7d0081a128318a11bfbdb5e6d`, all success. Pull-request runs:

- Flight integration (host data/pipeline tests, LVGL simulator, ESP-IDF 5.4.5 `p4` early and rev3 firmware builds): https://github.com/KtotheG/Flight/actions/runs/48566633499
  - host job: https://github.com/KtotheG/Flight/actions/runs/48566633499/job/149223068773
  - p4 (early): https://github.com/KtotheG/Flight/actions/runs/48566633499/job/149223069014
  - p4 (rev3): https://github.com/KtotheG/Flight/actions/runs/48566633499/job/149223068293
- Portable core tests, including the new `aircraft` job: https://github.com/KtotheG/Flight/actions/runs/48566633447
  - aircraft job: https://github.com/KtotheG/Flight/actions/runs/48566633447/job/149223067693
  - host job: https://github.com/KtotheG/Flight/actions/runs/48566633447/job/149223068421
- Location storage fault tests: https://github.com/KtotheG/Flight/actions/runs/48566633209
- Mock NVS adapter: https://github.com/KtotheG/Flight/actions/runs/48566633139

The same SHA also passed the push runs of the three workflows that trigger on push:
https://github.com/KtotheG/Flight/actions/runs/48566576860,
https://github.com/KtotheG/Flight/actions/runs/48566577060,
https://github.com/KtotheG/Flight/actions/runs/48566576738.
Flight integration does not run on push. These are CI results, not a board run. The rev3 firmware build compiled with `CONFIG_MBEDTLS_HARDWARE_ECC=n`; it did not open a TLS session.

## Live sustained poll (this VM, not the device)

Program `/tmp/adsb_poll.py`. User-Agent `AirspacePersonal/0.4 research`.
One preliminary `dist/100`, then `dist/25` every 4.0 s for 300 s.
Center 33.4484, -112.0740. No adsb.lol requests.

- started `2026-12-10T14:10:27.626770Z`, finished `2026-12-10T14:15:27.764099Z`
- 100 NM probe: HTTP 200, 72,896 bytes, 0.268 s, `cache-control: no-store`
- 76 timed polls, all HTTP 200, gaps min = median = max = 4.0 s
- 25 NM bodies 29,712–38,920 bytes, all `cache-control: no-store`
- position stamp = provider `now` minus `seen_pos`
- of 75 polls after the baseline, 75 contained at least one aircraft whose stamp moved forward by more than 500 ms (fraction 1.0)
- of 4,908 repeat aircraft observations, 3,914 had a newer stamp (0.7975). The rest kept the same position inside a new snapshot
- `seen_pos` over 4,992 positioned rows: min 0.0 s, p10 0.074 s, p50 0.463 s, p90 8.706 s, p99 46.190 s, max 60.36 s
- 84 distinct hexes

Rate: 77 adsb.fi requests in a little over 5 minutes, about 0.25/s, under the published 1/s limit.
The 60.36 s sample is outside `FLIGHT_POSITION_STALE_S` and would be dropped.

## Review follow-up

Independent review on `7694d5c` (https://github.com/KtotheG/Flight/pull/10#pullrequestreview-6287878135) held three defects. The host tests now cover each one. This is still not a board run.

- Quota import returns `FLIGHT_FEED_QUOTA_UNSYNCED` and does not change the feed when `device_now_s` is before `FLIGHT_FEED_MIN_TRUSTED_UTC` (2024-01-01, the same instant as `CORE_SOLAR_MIN_SYNCED_UTC`). The worker imports only after that, and it does not fetch while a saved blob is still waiting on the clock. Version 2 of the NVS blob stores `cooldown_until_s`. A reboot test loads an exhausted adsb.lol day plus a 120 s adsb.fi cooldown at monotonic 5000 ms and asserts the next poll waits with zero HTTP calls. An import at epoch leaves the counter at zero, and a later unsynced import does not wipe a count already restored.
- Home, range and generation are one `flight_feed_fix` published and read under the traffic mutex. `identity` changes only when those fields change. After the fetch the worker publishes only when `flight_feed_fix_same` matches the captured identity. The interleaving test relocates from 33.44840,-112.07400 / 25 NM / generation 1 to 40.63916,-73.76394 / 50 NM / generation 2 while a request is held, and the URL built from the capture stays on the old home.
- `flight_feed_poll` adds the transport `elapsed_ms` before applying Retry-After. A 429 with 4 s elapsed and `Retry-After: 10` is not eligible again until 14 s after the start, and the persisted deadline is 14 s after the pre-request clock. The device callback records `esp_timer` around `flight_https_exchange`.

The live Phoenix sample was not passed through `flight_aircraft_alert_eligible`. Its `seen_pos` max was 60.36 s, which this parser removes, and its p99 was 46.2 s, which is kept on the map and is not alert-eligible. The per-aircraft gate is the host test, not that sample.

## Re-review follow-up

Re-review of `0e2d884` (https://github.com/KtotheG/Flight/pull/10#pullrequestreview-6294588151):

- ESP-IDF 5.4.5 `esp_http_client_get_header` reads request headers. The device now records response `Retry-After` from `HTTP_EVENT_ON_HEADER` during `esp_http_client_fetch_headers`. The host test feeds that adapter function the header name and value. The feed accepts a delta up to 86,400 s, the same ceiling as the header parser, instead of clamping a daily cooldown to 3,600 s.
- NVS load queries the stored length and decodes both a 20-byte version-1 record and a 40-byte version-2 record. A 20-byte blob whose version is not 1 is rejected. The regression builds the 20-byte record explicitly and imports an exhausted adsb.lol count from it.

These checks still do not open a live 429 and do not run NVS on the device.

## Re-review, durability and fetch time

Additional hold on `0e2d884` (https://github.com/KtotheG/Flight/pull/10#pullrequestreview-6294596886):

- A metered adsb.lol attempt is counted and committed before the request is sent. If that commit fails, the count is rolled back and nothing is sent. If the device resets after the commit and before HTTP, the saved count is already consumed. An observed cooldown is committed before another request is allowed; a failed commit holds the next request. The host test covers both fault points. The worker calls `nvs_commit` itself. It no longer waits for the UI loop, so a weather or imagery fetch cannot widen that window.
- `fetched_at` is the completion `time(NULL)`, not elapsed milliseconds rounded up. A 100 ms request that finishes in the same UTC second stays `FLIGHT_CURRENT`. Request spacing still uses the monotonic completion time. The host test is `test_same_second_fetch_is_current`.

## Range integration with PR #12

Codex review of `acfcd202` (https://github.com/KtotheG/Flight/pull/10#issuecomment-7638010306): the raw selection stays on the snapshot for generation, stale, and previous-range checks. The provider URL uses `flight_map_traffic_radius_nm`, then clamps to 1..250 NM. A 50 NM viewport is 100 NM on the wire, not 500. A 2.5 NM fractional half-height is 5 NM. A viewport bound of 855 NM is requested as 250 NM. Host tests cover those three.

Those tests ran in CI on `f8a99bb09e1938fe823eb72b6cc7161d86e007bc` (7/7 green):

- Flight integration: https://github.com/KtotheG/Flight/actions/runs/48894894771
- Portable core tests: https://github.com/KtotheG/Flight/actions/runs/48894894642
- Location storage: https://github.com/KtotheG/Flight/actions/runs/48894894631
- Mock NVS: https://github.com/KtotheG/Flight/actions/runs/48894894723

This paragraph was added after that run. The commit that contains it is documentation only.

## Reboot retry floor

Hold on `9be1a56` (https://github.com/KtotheG/Flight/pull/10#issuecomment-7645598269). Live deadlines stay exact. The saved cooldown is the truncated UTC completion plus the delay in whole seconds, plus one second. A 503 with `Retry-After: 60` that finishes at UTC S+999 ms is stored as S. Imported at S+2 s, 59000 ms remain, which covers the 58999 ms still required. The scheduling change is `1284f7130349e6dbb0e85f6007cff4ae5bf5bcd2` from `codex/reboot-retry-floor`, fast-forwarded onto this branch. Host data tests passed locally with gcc and cJSON 1.7.19, including `test_provider_retry_deadlines`.

## Replay freshness

Hold on `f701e0e` (https://github.com/KtotheG/Flight/pull/10#issuecomment-7646621497). Repeating a snapshot with the same provider `now` was replacing the receipt time, so position age started over. `flight_traffic_accept_snapshot` keeps the first receipt for that timestamp. The scheduling change for this rule is `3fb52c4d4ed5cea5acf8f8503d20ffe93bb38f3b`.

A provider clock that steps backward and then advances while staying behind the last accepted timestamp is still rejected. The held snapshot remains, and the display copy expires positions after 60 s, so the screen does not keep advertising those tracks. `refresh_failed` is set on the rejected update. Accepting the older series once the held snapshot had expired would open a new receipt and present a recorded stream as fresh. Recovery is the first snapshot whose provider time reaches the last accepted value. Unknown clocks and a change of provider stay incomparable and are published. The caller applies the check only when the location generation and the raw range match.

`f701e0e` changed only the evidence note. No workflow run is recorded for that SHA. This branch also conflicts with `codex/integration` in the workflow files, `main/main.c`, `main/network.c`, `sdkconfig.rev3`, the flight_data CMake file, and `host_tests/data/run_tests.sh`. Those conflicts belong with the combined-tree handoff.

## Merge with codex/integration @ 128f534

Hold on `4e4d6bb` (https://github.com/KtotheG/Flight/pull/10#issuecomment-7647433736). `git merge-tree --write-tree` conflicted only in `components/flight_data/CMakeLists.txt`, `host_tests/data/run_tests.sh`, and `sdkconfig.rev3`. The component list now builds the feed, the header parser, and the map cache. The host runner keeps the pipeline binary and adds the cache binary. `sdkconfig.rev3` keeps `CONFIG_MBEDTLS_HARDWARE_ECC=n`; integration already had that line.

`main/main.c` and both workflow files auto-merged. The traffic worker, viewport radius, quota commit, and replay check are still in `main.c`, alongside the cache inspection and the 16384-byte LVGL task stack. `main/network.c` keeps response `Retry-After` capture and image framing; a duplicate `errno.h` include from the merge was removed. The production-network probe CMake already compiles `flight_http_headers.c` and `flight_cache.c` when those files exist. Flight integration still runs on pull requests that touch the firmware paths, and it also pushes to `main` and `codex/integration`.

Host data tests on this merge, with gcc and cJSON 1.7.19, passed the parser, ICAO, pipeline, and cache framing checks. Flash metadata for the two firmware profiles was not compared here.

## Radar view does not touch hidden map layers

Follow-up `9616c2e20f45868732905f7e2305b026558a0591` on `5808b30`. `refresh_map` returns before `stat` and HTTPS when photo mode is off or the card is absent, and clears the two source paths. The draw path passes a photo only while photo mode is on. The map-status label is already hidden outside photo mode.

The host test extracts the production function. Six hundred one-second radar calls with a mounted card, missing files, and failed HTTPS make 0 `stat` calls and 0 downloads. The previous path made 1200 `stat` calls and 4 downloads. Returning to photo mode keeps the 300 s retry deadline, re-inspects a cached pair while offline, and clears the paths again in radar mode. Host data tests passed locally with gcc and cJSON 1.7.19, including that case.

## Marker press identity

`5a99df057671435883fff7ca2d591b78dcedbd1f` on `codex/track-touch-identity`, parent `128f534`. Cherry-picked here. A press records the marker. A redraw that hides the marker or puts a different ICAO in that slot clears the press, so the release does not select the new occupant. The same ICAO staying in the slot still selects. `flight_ui` is zeroed on create, so the press flag starts clear. SDL touch workflow passed locally with LVGL 9.3.0 and `SDL_VIDEODRIVER=dummy`: reassignment of `abcdef` to `123456` does not emit, disappearance does not emit, and a following redraw of the same aircraft selects `abcdef`. The committed test drives the center slot. The flag is per marker.

## Stalled UTC still ages positions

`2e13353a231efc63be3d3cfc85428feeef54d74a` on `721deaf`. Position age is `seen_pos` plus the greater of elapsed UTC and elapsed uptime since receipt. The two clocks are not added. An exact replay keeps the original monotonic receipt. A smaller later uptime sample does not rewind the elapsed high-water mark.

With UTC held at the receipt second, aircraft `a1b2c3` (`seen_pos` 3.25 s, receipt at monotonic 100 ms) is still alert-eligible at monotonic 26850 ms (age 30.00 s) and is not eligible at 26851 ms (age 30.001 s). The 60 s removal boundary is the same one-millisecond step. Snapshot status becomes stale once uptime since receipt exceeds 120 s, including when UTC has only advanced one second. Host data tests passed locally with gcc and cJSON 1.7.19. The scheduler interval and the NVS quota blob are unchanged. The new fields are RAM only.

## Display wake after publication

`fb357a0eb5f8c36cf325c67f833201167876ae39` on `9c53f22`. The UI loop still waits at most 500 ms when nothing happens. A binary semaphore, given after the traffic lock is released, ends that wait when a snapshot is published or a fetch fails. `FLIGHT_FEED_WAIT` and a failed quota commit do not signal. One hundred gives collapse to one wake. The 16-deep command queue is separate: a send also signals, and a non-empty queue is received without sleeping, so commands can outnumber signals. If the semaphore cannot be created, the loop uses the original 500 ms queue wait.

The signal does not preempt weather or photo work already running on the UI task. It is not a measurement of panel latency. The host stand-in passed 500 arrival phases, coalescing, FIFO saturation, and the allocation fallback. The aircraft poll interval is unchanged.

## AWC startup and shared throttle

`bcd8ffcac8d9b27fbb3cc7dd5cc9218e0029cfbc` on `34e2c5b`. The area METAR is reused for the same station while `flight_weather_status` is current, and never in place of a TAF. A different station still requests its own report. A METAR older than 90 minutes is not reused. The ordinary station interval stays 300 s.

429 and 503 with a positive `Retry-After` set one deadline for the area, station, and TAF calls. The deadline is the completion second, rounded up, plus the delay, so integer-second scheduling does not shorten the header. A 429 shorter than 900 s is raised to 900 s. A 503 uses the header as given. The host stand-in printed one startup request and passed the station, stale-report, and shared-deadline checks. The aircraft poll is unchanged.

## One foreground exchange between draws

`591096b8de6dba5ecf9bb113ea0e52f50e2ed66a` on `f1b60d2`. After the draw, the UI task performs at most one of the area lookup, one map-layer download, or the weather refresh. A completed area lookup returns to the wait before the next exchange. A map download suppresses weather for that pass; the next pass can run weather before the other layer is attempted. Each layer has its own 300 s retry. The AWOS catalog request returns before the station report. Each exchange is still synchronous and can block the task for that request. This is not a measurement of panel latency.

The host dispatch stand-in passed all 32 combinations of location, link, image deferral, area due, and image due, for six draws each, with exactly one mocked call when the link is up and none when it is down. The map test now shows one download per call and separate retry deadlines. The aircraft poll is unchanged.

## No foreground transfer after a missed draw

`14591a8f77e41b0d35eb585e97cf712aec29ba13` on `feee19d`. `draw` returns false when `bsp_display_lock(100)` fails. The aircraft fix is still published. Area, map, and weather exchanges are skipped for that pass when the draw missed the lock or a command is already queued. The next pass can draw and then perform one exchange. A request already in progress still runs to completion. If the display lock or the command queue stays busy, weather and imagery wait. The host stand-in passed 128 states over six draws, including a lock miss and a queued command on the first draw. The aircraft poll is unchanged.

## Unverified

- No ESP-IDF build on this VM. The `p4` jobs in Flight integration CI are the firmware-build evidence, and only after they pass on this head.
- No ESP-EMU run, and no flash or serial log from the Waveshare board. The worker/UI split is source inspection.
- adsb.lol 429, 5xx, timeout, and the 500/day stop were not provoked on the live service.
- NVS quota persistence was not executed on a device.
- Bodies above the 72,896 byte Phoenix 100 NM sample were not measured. The client still stops at 256 KB and does not request gzip.
- Software-ECC handshake time on P4 rev3 was not measured.
- No alert tone, dedupe, mute, or UI for 7500/7600/7700. The data gate is in place; the alert is not.
- adsb.fi states no availability warranty and may suspend access.
