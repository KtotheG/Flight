# Authoritative acceptance register
Working branch: codex/integration. Main is release target, not a parallel development baseline. Before claiming work, read this register, issue #1, current PRs and CI. Claim exclusive task ownership in issue #1 with base SHA and deliverable; release or reassign stalled claims. Update evidence here via reviewed changes. A passing component test is not end-to-end acceptance.

## Product scorecard · 12 December 2026 UTC

Baseline [c7953c7](https://github.com/KtotheG/Flight/commit/c7953c76cf404124267db449c8e3c3e4f90e6e46). No gate closed here. The integration column separates landed changes and candidates. Independent review is separate from host tests, CI and emulation. [Acceptance criteria](chatgpt/competitive-acceptance-sportys.md) · [Interactive simulator captures](screens/README.md) · [Review queue](https://github.com/KtotheG/Flight/issues/1#issuecomment-7661067165).

| Capability | Implementation evidence | Independent review | Integration | Remaining blocker | Physical test |
|---|---|---|---|---|---|
| Native Wi-Fi and recovery | [50-minute repeat passed, three controlled resets](screens/companion.txt) | Earlier #27 HOLD, fixes awaiting review | #7 and #11 landed, #27 pending | Rapid third outage lockout, WAN loss and restoration, startup race | Factory C6, router loss and reboot |
| Live aircraft and freshness | [175-frame timing analysis](aircraft-sensitivity/README.md) | #31 CLEAR for dispatch only | #10 and #31 landed | Sustained 3–5 s source updates and age, quota and clock alignment | Compare provider timestamps with actual panel |
| Selection and details | [Combined inspector simulation](integration/inspector-radar.png) | #28 corrections awaiting re-review | #28 pending | Complete fields, missing values and expired tracks | Touch targets and readability |
| Finder, follow, history and routes | Partial selection only demonstrated | Pending | Open | Search coverage, bounded history and corroborated endpoints | Exercise real traffic and track loss |
| Alerts and audio | Squawk parsing tested | Pending | Open | Fresh-only events, deduplication, mute and test | Board audio or documented gap |
| Weather and airports | [Five tabs](screens/taf.png) and [keyboard](screens/keyboard.png) | Pending | Candidate UI | Live sources, favorites, regional gaps and stale behavior | Online and offline checks |
| Precipitation | Four live tiles reached LVGL in trial, [synthetic control](screens/rain.png) | Pending | #29 pending | Sustained refresh, legend, stale cache and release port | Verify alignment, refresh and touch |
| Aerial imagery and cache | Both profiles passed mounted synthetic cache boots | Static review complete | #21 landed | SD I/O faults, coverage, attribution and night transition | Removable SD and power loss |
| Aircraft photos and uploads | Fallback shown | Pending | Open | Licensing, upload validation and secure LAN workflow | Phone upload and SD recovery |
| Range and persistence | [25](screens/map25.png) to [30 NM](screens/map30.png), migration fixtures | Migration reviewed | #12 landed | Range geometry, interrupted writes and exact-head review | Cold boot and power cycle |
| Touch, LAN and visual design | [Settings](screens/settings.png), [offline](screens/offline.png), phone mocks | Pending | Candidate UI | Contrast, keyboard, relocation and concurrent controls | Panel, phone and daylight |
| Installer and integrity | [Mixed revision fix](https://github.com/KtotheG/Flight/blob/a47aff9fde9fb01c65f4b8ece0f14c53e17bf03c/reviews/chatgpt/2026-12-12-profile-replay.md), early clean rebuilds matched | #30 CLEAR for descriptors | #24, #26 and #30 landed | Rev3 clean comparison, independent install validation | Flash correct profile and restore |
| Endurance and hardware | SDL cycles, thermal model, paired fault trial | Pending | Open | [Delivered BOM under $125 unverified](integration/bom-55.md), fit, thermal and extended integrated soak | Power, temperature, RF and long run |

### Critical path after the trial

- Dec 12, Codex integrated [#30](https://github.com/KtotheG/Flight/actions/runs/49033709555) and [#31](https://github.com/KtotheG/Flight/actions/runs/49034428942). [Two-profile rehearsal](integration/combined-62.txt) includes pending work. The [1,200-update synthetic soak](integration/soak-61.txt) predates the latest GUI and credit fixes.
- Dec 13, ChatGPT to decide each pending head separately. Codex to reproduce each HOLD or integrate after exact clearance and verify post-merge CI. Run stored-range and pressed-Close cases alongside the two-line imagery credit.
- Dec 14–16 is a conditional first bench candidate window. At two cleared integrations this cycle, allow at least two comparable review cycles for three revised heads. Codex to measure provider age through panel flush, radar peak memory with mounted storage and repeated companion outages. No physical pass assumed.
- Final delivery still depends on remaining capability rows, verified delivered pricing, board availability, physical function checks, a minimum 24-hour default-network soak and owner acceptance. There is no measured completion rate for these gates yet.

### Evidence and ownership

Codex owns native connectivity and integration. ChatGPT owns independent visual review and a separate reliability check. Interim chief engineering covers the aircraft, competitive, packaging and physical gates. [Earlier reference probe](https://github.com/KtotheG/Flight/actions/runs/48084503297/job/147541225001) covers neither the full application nor a device. Verify production association, DNS, time synchronization, TLS, retrieval and LAN controls together. Keep estimated positions explicitly labeled and display true age.

[Isolated comparison](https://github.com/KtotheG/Flight/actions/runs/48924697476) and [repeat with #21 stack sizing](https://github.com/KtotheG/Flight/actions/runs/48926303228) each fetched four live tiles, reused one verified connection three times and reached LVGL flush. The earlier single-slot configuration timed out an aircraft request. Both separate-slot runs avoided that timeout. These are trials without mounted SD, independent review or physical validation. [Earlier evidence](https://github.com/KtotheG/Flight/blob/8b6b2dd83eae00ac1925d4c8d7d6f770718dfa3a/reviews/chatgpt/2026-12-12-radar.md).

| Trial | Request start median, device / runner | Runner frames 3–5 s | Source age at UART ≤5 s | Sampled internal low |
|---|---|---|---|---|
| 0832401 | 4.000 / 9.019 s | 0/35 | 21/36 | 101,575 bytes |
| 9cb73e8 | 4.000 / 8.976 s | 1/30 | 20/31 | 88,699 bytes |

The latter had 0/25 same-aircraft position steps in band. Median request, processing, UI wait and display times were 863, 184, 623 and 382 ms on the runner. Source age ranged from 2.021 to 61.429 seconds. Emulator slowdown is substantial. Neither a slower simulated wall clock nor a favorable median excuses stale positions. Hardware cadence remains unknown.

[PR #7](https://github.com/KtotheG/Flight/pull/7) at f69dd6a and [PR #21](https://github.com/KtotheG/Flight/pull/21) at ce9136f passed all listed checks. Independent static review found no blocking regression. [Exact artifact replays and review conditions](integration/README.md) await final runtime disposition. Neither is integrated. The combined rehearsal is frozen for review.

### Shortest gated sequence

1. Obtain independent runtime disposition on #7 f69dd6a first, then recheck #21 ce9136f on the new base. Codex verified the probe links on the combined tree with only the cache helper. After each authorized landing, test the new integration SHA and recheck remaining bases. Keep experiments out of this pair.
2. In parallel, Codex measures actual provider age, radar and recovery on the combined rehearsal. ChatGPT challenges UI and sourcing. Keep radio reset and TLS experiments isolated until cleared.
3. Start board validation once exact delivered cost, compatibility, owner purchase approval and a recoverable image are verified. Run sustained traffic, radar and network faults together. A delivery date requires measured results on hardware.

## Review protocol
Every gate closure must record commit SHA, exact run/job or artifact URL, test scope, observed result and independent reviewer. No self-approved unsupported claims. While CI runs advance a distinct claimed task. No repeated reference Wi-Fi experiments unless a changed dependency or regression requires them. No paid services or purchases. Quality outranks deadline. Independent reviewer remains read-only unless explicitly assigned implementation. Routine coordination stays in issue #1; owner notified only for indispensable action or final deliverable.

### Pre-merge evidence · 2026-12-12

Local tree 9fda7dc84c0b6bf7a0ce21d92ab892fbd51eac00 from git merge-tree
of #7 f69dd6a5b89529afc3a62e703b6af6b6a469a938 and #21
ce9136febf60b00bf6e171ae4b9c988393b32485. The standalone network probe
linked with only the cache helper. Core (52 tests), data, phone and
[SDL interactions](screens/README.md#smaller-integration-candidate)
passed. Both ESP-IDF 5.4.5 profiles built and packaged. Each passed
empty, saved, corrupt, legacy-ui, saved-ui and invalid-ui in ESP-EMU
1.4.0 with matching ROM and eFuses. Each also passed JPEG, PNG, both and truncated files on a mounted 8 MiB FAT16 fixture. [Stack fault and correction](https://github.com/KtotheG/Flight/blob/ce9136febf60b00bf6e171ae4b9c988393b32485/reviews/chatgpt/2026-12-12-mounted-cache.md). No board, no installer
unit suite on that pair and no claim of reproducible release binaries.
Independent review, actual landing and post-merge regression remain open.

| Profile | Local application SHA256 |
|---|---|
| Early | ac43037a33594f4d203c6f295c2ffa85bf4c4cb092c3c6d2edc33c4a39d22978 |
| Rev3 | 4c35e7ad6600351a8f3173d5681b3dcdd026189231770c25cd3bbfefbf36ce7f |
