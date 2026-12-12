# Candidate verification · 12 December 2026 UTC

The independent reviewer recommended #7 first, then #21, subject to
runtime evidence. The integration head during these checks was
2fd8fc389e696386488aa8dad4d128c498f4b506. No integration or approval
is implied. [Review checkpoint](https://github.com/KtotheG/Flight/issues/1#issuecomment-7644077058).

## #7 · f69dd6a5b89529afc3a62e703b6af6b6a469a938

All seven checks passed. [Probe run](https://github.com/KtotheG/Flight/actions/runs/48921951394)
artifact 16593849196 records ESP-EMU 1.5.0 and rev3 hardware ECC disabled.
The P4 log showed DHCP, reconnect, DNS and SNTP in order, then HTTP 200
with AWC 454 bytes, IEM 650 bytes and ADSB 3567 bytes. A 204 would count
for transport only. Response length does not validate payload semantics.
This is an artifact replay, not a new provider poll.

With CMake available, run from this directory on trusted source only.
The probe file must be from the revision under review.

```sh
probe=$(mktemp)
git show f69dd6a5b89529afc3a62e703b6af6b6a469a938:host_tests/emulator/network/main/CMakeLists.txt > "$probe"
python3 -B check_probe.py "$probe" "$ARTIFACT_ZIP"
python3 -B -m unittest -v
```

All four combinations of present or absent flight_cache.c and
flight_http_headers.c registered the expected sources and include path.
This exercises CMake registration with a stub. The prior combined IDF
probe link covered the cache-only case. The GitHub installer follows
upstream main, so compare recorded emulator versions across runs.

## #21 · ce9136febf60b00bf6e171ae4b9c988393b32485

Nine successful check records cover six distinct jobs. The three extra
records are push runs for [portable](https://github.com/KtotheG/Flight/actions/runs/48924237211),
[storage](https://github.com/KtotheG/Flight/actions/runs/48924237176)
and [mock](https://github.com/KtotheG/Flight/actions/runs/48924237177).
Do not count them as three new capabilities.

## Exact CI package replay

| Run | Early artifact | Rev3 artifact | Offline replay |
|---|---|---|---|
| [#7](https://github.com/KtotheG/Flight/actions/runs/48921951397) | 16593776924 | 16594516439 | Saved UI on both |
| [#21](https://github.com/KtotheG/Flight/actions/runs/48924241844) | 16594936026 | 16594931098 | Saved UI and four mounted fixtures on each |
| [#12](https://github.com/KtotheG/Flight/actions/runs/48899503669) | 16583146023 | 16582386589 | Legacy 50.0, saved 2.5 and invalid fallback 25.0 NM on both |

Verified each ZIP manifest, image digest, flash boundaries, partition
table and P4 revision pair. Used ESP-EMU 1.4.0, matching ROM and eFuses,
stock binary offsets and saved JFK settings from the respective boot
scripts. CI archives omit the ELF so the local harness omitted that
symbol file. Only packaged images and simulated storage were used.
Four saved-UI and eight mounted boots passed on the first pair. Six further #12 migrations passed on 75f3ed9c793bcf1a0965d8ca75ad0deacae4a07e. No C6 was attached to
these offline boots. No physical, pixel-level or network acceptance.
A second Codex worker separately reran the combined early build on
four newly generated mounted cards. This does not constitute ChatGPT
runtime review.

## After each authorized landing

The network path filter excludes portable helper changes and integration
pushes. The chief must explicitly dispatch after #7 and again after #21,
even if ordinary integration CI is green. First verify the approved
commit is present on codex/integration, no run is already active on that
ref, and the remote HEAD equals the intended landing. From the repository
use `gh workflow run production-network-emulator.yml --ref codex/integration`.
Verify the resulting workflow_dispatch run has the intended head_sha,
then inspect its raw evidence with the checker above. Require passing
host, both P4 builds and relevant boot regressions on the same head.
If the head moves, do not attribute a later run to an earlier landing.
No workflow was changed or post-landing run dispatched here.

## Integration checkpoint · 05:31 UTC

| PR | Actual integration commit | Green post-merge runs |
|---|---|---|
| #14 | de09ce32174a83a49f35e8565d7f49aa57787f4d | [dispatch](https://github.com/KtotheG/Flight/actions/runs/48934397985) |
| #15 | ac9d7bf0d0e248180eacd114069a8aeb45609116 | [push](https://github.com/KtotheG/Flight/actions/runs/48934826823) |
| #7 | 765f5b17b76344d034adb954a8a65bfc8721b698 | [push](https://github.com/KtotheG/Flight/actions/runs/48935238905), [network](https://github.com/KtotheG/Flight/actions/runs/48935237409) |
| #21 | 128f534486c4444f27a8689bcd21537b574981a7 | [push](https://github.com/KtotheG/Flight/actions/runs/48935891599), [network](https://github.com/KtotheG/Flight/actions/runs/48935891027) |

GitHub verified job conclusions. Post-merge #7 raw log and artifact retrieval returned Forbidden. Provider results above refer only to the original probe.

### Pending review and integration

- #24 a47aff9fde9fb01c65f4b8ece0f14c53e17bf03c and #12 08f6cfffdf45110bd056c05ef08d4a91821a8d1b each passed six checks. Require independent ChatGPT disposition in that order. The [range boot record](range-boots.txt) uses the exact #12 tree with the v4 saved-ui fixture. The #24 validators separately checked its payloads. Together these branches produced tree e9a6400dcca0221f79d38307f475c446f87c2b58. All 14 installer and 52 core tests plus parser, cache, ICAO and phone groups passed locally.
- #10 9be1a56ef21abb6ef94e0e0d0022f9109dc8fad7 passed seven checks. During conflict resolution preserve tenths as selection identity and derive whole-NM query bounds separately. Keep the quota commit clock correction, 503 floor, 16 KiB UI stack, cache validation, installer and aircraft CI jobs. Rerun CI and review the resulting head.
- [Local rev3 preview](combined-rev3.txt) includes resolved #10 sources and #11 0360b7fb349b064aecd9ca4da71cf571abfd4ad4. The source preview excludes the separate #10 CI job. Host lost-IP, aircraft, SDL and ten emulated boots passed. Matching ZIPs reused build inputs. No clean firmware reproducibility, live cadence, physical SD, radio restart or hardware acceptance inferred.

## 06:01 UTC · Cross-directory firmware comparison

The unchanged 8059c6aa preview passed 20 ESP-EMU boots but a fresh rev3 build
differed from train.zip in 37 bootloader and 68 application bytes including
timestamps and digests. Partition bytes matched. The integration baseline
128f534 lacks CONFIG_APP_REPRODUCIBLE_BUILD=y.

For the second trial use the same preview plus the diff from 9be1a56 to
1284f7130349e6dbb0e85f6007cff4ae5bf5bcd2 and sdkconfig.defaults from
8b6b2dd83eae00ac1925d4c8d7d6f770718dfa3a. The latter adds only the ESP-IDF
reproducible build setting. Do not take the whole #25 branch.

Build in two fresh source directories with the same ESP-IDF 5.4.5 and cached
managed dependencies. Append sdkconfig.rev3 for rev3 only. Run
`idf.py -B out -DSDKCONFIG="$PWD/sdkconfig.$rev.test" reconfigure build`,
`python3 -B installer/package.py out ../combined-$rev.zip`, the six boot.sh
cases and cache_sd.sh, then clean between profiles. The second rev3 build
completed but packaging initially hit ENOSPC. Compressed generated metadata
and resumed packaging from those binaries. Both ZIP pairs matched byte for
byte with clean CRCs. [SHA256 values and boot cases](dual-profile.txt).
All 40 corrected preview emulated boots passed. No cross-toolchain or physical
acceptance. Retest after actual integration.

The #10 fix conservatively rounds persisted expiry, leaving live monotonic
timing unchanged. Reproduced a 58,000 ms deadline with 58,999 ms required
after a simulated reset. Corrected result 59,000 ms. Tested the delta on
#10 with host_tests/data/run_tests.sh. Combined source with that delta passed
52 core and 14 installer tests, data, aircraft, phone, lost-IP and LVGL SDL
pointer checks. This does not establish live freshness or C6 reset recovery.

## 06:46 UTC · Repeated aircraft snapshots

On #10 f701e0ed65a26f6793abf74424f6f5cd1fbcb702 the no-guard negative
control failed the first-receipt assertion at the second poll. Fix
3fb52c4d4ed5cea5acf8f8503d20ffe93bb38f3b preserves the anchor on duplicates
and rejects regressing timestamps. Run host_tests/data/run_tests.sh with
CJSON_DIR pointing to cJSON v1.7.19. An additional ASan/UBSan host exercise
extracted the main.c publication block and injected time. It passed 21,600
receptions of one fixed timestamp at four-second steps, a backward timestamp,
recovery, a superseded response and a new range. This is simulated elapsed
time. A sustained rollback can suppress updates until the clock catches up.
Unknown timestamps and different providers cannot be compared this way.

Applied the f701e0e..3fb52c4 source delta to the corrected preview described
above, retaining the #25 reproducible setting. Repeated the same two profile
build and boot procedures once per profile. All 12 ordinary and eight mounted
boots passed. [Build hashes and boot cases](aircraft-replay.txt). Combined
core, aircraft, data, phone, 14 installer tests, simulated lost-IP callback
and LVGL SDL pointer workflow passed. No new double-build comparison, live
provider cadence, real display latency, C6 restart or physical acceptance.

## 07:47 UTC · Installer and aircraft integration

[Installer #24 de41614](https://github.com/KtotheG/Flight/actions/runs/48948171621)
passed all six GitHub checks. Before the correction, four valid-digest SPI header
variants and four contradictory manifest/config variants were accepted. Afterward
all 17 installer tests passed. Two retained IDF builds packaged twice each gave
identical same-input ZIPs. Extracted instructions identify the profile.

[Combined preview boots](installer-boots.txt) use the preceding aircraft preview
plus the 3fb52c4..4e4d6bb header and test delta and de41614 installer scripts.
Both P4 builds, six ordinary and four mounted ESP-EMU starts per profile, core,
aircraft, cache, phone, lost-IP callback, SDL and installer tests passed. This is
one build per profile, no clean repeatability result for this delta, live network
or physical acceptance. No changes to workflows or integration.

### Updated conflict resolution after #10 incorporated 128f534

[Source resolution candidate](aircraft-resolution.diff), SHA256
e806fcce2f1a132ff1dd14585677cb4cdd3389b1eefea4ddb8555824efa1d822,
supersedes the earlier four-file candidate at 042b3f5. Use only for #12
08f6cfffdf45110bd056c05ef08d4a91821a8d1b and #10
6873d019769693bc29af9614b5b7530818d220a8. Recheck actual landing files.
Start with the automatic combination and the following four conflicted files
initially taken from #12.

- components/flight_data/flight_map.c and components/flight_data/include/flight_map.h
- host_tests/data/test_data.c and main/main.c

The header stays at #12. The patch reconciles the other three. It applied
to an isolated export and the data, aircraft, ICAO and cache tests passed.
The resolved main.c, components and host data sources match the 14:35
preview. Require fresh CI and review on the actual integration candidate.

### 08:40 UTC · Radar view and aircraft refresh

#10 b6aa8c9 includes 9616c2e20f45868732905f7e2305b026558a0591
plus a peer evidence note. With CJSON_DIR set to cJSON v1.7.19, run
bash host_tests/data/run_tests.sh. Its extracted production refresh_map
test uses mock storage and transport. Over 600 one-second radar iterations
with missing imagery and failed downloads, the old code attempted 1,200
file checks and four transfers. Both counts fell to zero. Photo mode still
revalidates offline and respects the existing retry deadline.

[Combined boot record](radar-view-boots.txt) uses the resolution above,
#24 de41614 installer, #11 0360b7f lost-IP delta and the #25 reproducible
defaults. Both firmware profiles built. All 12 ordinary and eight mounted
ESP-EMU cases passed. The first rev3 mounted run exhausted scratch space.
After compressing generated build metadata, all four mounted cases reran
on that same binary. No duplicate boots counted. Core, data, phone, lost-IP
callback, 17 installer tests and SDL pointer workflow passed locally. No
repeat clean build, physical results or live 3–5 second cadence inferred.

### 09:49 UTC · Aircraft tap identity

Fix 5a99df057671435883fff7ca2d591b78dcedbd1f was independently reviewed
and incorporated in #10 at 721deafff5383f67e0b6f37d3485d4b01f2ce2cd.
[Build](https://github.com/KtotheG/Flight/actions/runs/48959019833) and
[network](https://github.com/KtotheG/Flight/actions/runs/48959019894)
passed, eight checks total. The four-file resolution at a331417 applies to
this head with #12 08f6cfff. Replayed it and the #11 lost-IP delta. The
main, components, UI and data test directories matched the preview exactly.

With SDL_VIDEODRIVER=dummy run the LVGL simulator with --test. Before the fix
a press on abcdef emitted 123456 after a slot refresh. The committed test
checks replacement, disappearance and a stable redraw. The peer repeated
the center case. An additional local stress exercise placed each of 64
slots at center in turn, alternating in-place ID mutation and disappearance
before restoring the original. All 64 interrupted taps were canceled and
the 64 following taps selected the expected IDs.

[Preview boots](marker-boots.txt) used the same installer and configuration
as the radar-view run. Both P4 builds and 20 ESP-EMU cases passed, as did
host core, aircraft, cache, phone, lost-IP callback, SDL and 17 installer
tests. No physical touchscreen, live cadence or release claim.

### 10:51 UTC · Stalled-clock expiry

#10 9c53f22ae6a355b3496250321faca166bdc2bdfb includes the independently
reviewed 2e13353a231efc63be3d3cfc85428feeef54d74a. Eight checks passed
including [firmware](https://github.com/KtotheG/Flight/actions/runs/48964687236)
and [network](https://github.com/KtotheG/Flight/actions/runs/48964687229).

Run host_tests/data/run_tests.sh with CJSON_DIR pointing at cJSON 1.7.19.
The frozen UTC control failed at 30.001 s. The corrected implementation takes
the greater elapsed time from UTC and uptime, retaining the initial receipt
on exact replay. Tested alert eligibility at 30 s and 30.001 s, map removal
at 60 s and 60.001 s during UTC rollback, and staleness beyond 120 s.
A separate ASan/UBSan publication harness held UTC constant during 21,600
identical four-second samples. Expired positions stayed off the map.

[Boot evidence](clock-boots.txt) covers both combined profiles, 12 ordinary
and eight mounted ESP-EMU boots. Used #12 08f6cfff, the updated resolution,
#11 lost-IP source, #24 installer and #25 reproducible defaults. The peer
head differs from the tested #10 fix only in its evidence note. Local core,
aircraft, phone, cache, 17 installer tests, lost-IP callback and SDL passed.
No live cadence, physical, clean repeat-build or merged-product claim.

### 11:44 UTC · Idle redraw delay

#10 34e2c5bf6e42e9970b56de9c4c126f8b54b8b4d9 includes independently
reviewed fb357a0eb5f8c36cf325c67f833201167876ae39. All eight checks passed
including [firmware](https://github.com/KtotheG/Flight/actions/runs/48969534820)
and [network](https://github.com/KtotheG/Flight/actions/runs/48969534802).

With CJSON_DIR set to cJSON 1.7.19, host_tests/data/run_tests.sh compiled
the production wait and send functions with deterministic queue and semaphore
stand-ins. Both command and publication wakes passed 500 arrival phases.
A burst of 100 signals produced one wake. The full 16-entry FIFO drained in
order. Allocation failure retained the old queue wait.

A separate one-shot Linux pthread comparison used POSIX semaphore stand-ins
and CLOCK_MONOTONIC from simulated publication until the wait returned.
At requested offsets of 50, 150, 250, 350 and 450 ms, queue-only delays were
414769, 309906, 245444, 184644 and 46281 microseconds. Signaled delays were
105, 595, 105, 569 and 36297 microseconds. These five samples per path only
measure idle wakeup on the host. The signal cannot interrupt foreground
weather or imagery work. No panel latency or live cadence claim.

[Combined boots](wake-boots.txt) used the refreshed resolution with #12,
#11 lost-IP source, #24 installer and #25 reproducible defaults. Local core,
data, phone, lost-IP callback, 17 installer tests, LVGL SDL, two P4 builds
and all 20 emulated boots passed. No physical or new clean repeat-build claim.

### 12:47 UTC · Foreground weather requests

#10 f1b60d27242a64342841659a5b3bf834602f9573 includes independently
reviewed bcd8ffcac8d9b27fbb3cc7dd5cc9218e0029cfbc. All eight checks passed
including [firmware](https://github.com/KtotheG/Flight/actions/runs/48975170654)
and [network](https://github.com/KtotheG/Flight/actions/runs/48975170668).

Run host_tests/data/run_tests.sh with CJSON_DIR pointing at cJSON 1.7.19.
The production scheduler and parsers with mock HTTPS made two startup
requests before the fix and one afterward when the area response already
supplied a current METAR for the selected station. The 300 s refresh,
station change, stale report, 429 minimum and 503 delta deadline tests
passed. AWC area, station and forecast requests share a cooldown measured
from completion. No measured live latency improvement is inferred.

[Combined preview](awc-boots.txt) used the refreshed four-file resolution
with #12, #11 lost-IP source, #24 installer and #25 reproducible defaults.
Local core, aircraft, cache, phone, simulated lost-IP callback, 17 installer
tests, SDL pointer workflow and 20 emulated boots passed across the two P4
builds. Physical and clean repeat-build results remain separate.

### 2026-12-12 13:38 UTC foreground scheduling preview

[Reviewed change](https://github.com/KtotheG/Flight/pull/10#issuecomment-7652604308)
591096b8de6dba5ecf9bb113ea0e52f50e2ed66a has identical product and test
files to feee19d. The preview used the resolution at 1a9745b, #24
de41614 installer, #11 0360b7f network delta from 2fd8fc3 and #25
8b6b2dd defaults. Reapplying the patch to a separate export matched
main/main.c, components and host data tests byte for byte.

Cold photo refresh previously attempted two downloads in one pass.
The new dispatcher allows a draw between foreground requests. All 32
mock states passed across six iterations each. Individual blocking
requests remain possible. Provider-to-screen freshness is still open.

Local passes included 52 core tests, data and phone suites, 17 installer
tests, mocked IP loss/reacquisition and the SDL pointer workflow.
[Build hashes and boot results](foreground-boots.txt) cover two IDF 5.4.5
profiles, each with six plain and four mounted SD boots under ESP-EMU.
One build per profile provides no clean rebuild comparison. These runs
do not establish hardware behavior or companion restart recovery.
[PR firmware CI](https://github.com/KtotheG/Flight/actions/runs/48981092204)
and [network CI](https://github.com/KtotheG/Flight/actions/runs/48981092131)
exercise #10 separately from this preview.

### 2026-12-12 14:35 UTC display contention preview

[Reviewed fix](https://github.com/KtotheG/Flight/pull/10#issuecomment-7653420405)
14591a8f77e41b0d35eb585e97cf712aec29ba13 differs from 6873d01 only in
review notes. The same #12, #24, #11 and defaults inputs as 13:38
were used with the updated resolution. The original dispatch failed the
mocked no-request assertion. The revised loop publishes the aircraft fix
but skips foreground transfers after a missed display lock or when
commands are queued. Sustained contention can delay weather and images.
An in-flight request can still block. No physical latency was measured.

128 mocked states × six passes, 52 core tests, data and phone suites,
17 installer tests, mocked IP recovery and SDL pointer workflow passed.
[Two builds and 20 simulated boots](contention-boots.txt) include four
mounted SD cases per profile. All eight #10 checks passed including
[firmware](https://github.com/KtotheG/Flight/actions/runs/48986515570)
and [network](https://github.com/KtotheG/Flight/actions/runs/48986515466).
The combined landing still requires its own review and CI.
