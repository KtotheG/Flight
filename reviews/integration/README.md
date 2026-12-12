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
