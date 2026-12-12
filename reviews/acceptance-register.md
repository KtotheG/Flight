# Authoritative acceptance register
Working branch: codex/integration. Main is release target, not a parallel development baseline. Before claiming work, read this register, issue #1, current PRs and CI. Claim exclusive task ownership in issue #1 with base SHA and deliverable; release or reassign stalled claims. Update evidence here via reviewed changes. A passing component test is not end-to-end acceptance.

## Product scorecard · 12 December 2026 UTC

Baseline [2fd8fc3](https://github.com/KtotheG/Flight/commit/2fd8fc389e696386488aa8dad4d128c498f4b506). No gate closed here. PR numbers identify unmerged candidates. Independent review is separate from host tests, CI and emulation. [Acceptance criteria](chatgpt/competitive-acceptance-sportys.md) · [Interactive simulator captures](screens/README.md) · [Review queue](https://github.com/KtotheG/Flight/issues/1#issuecomment-7643245495).

| Capability | Implementation evidence | Independent review | Integration | Remaining blocker | Physical test |
|---|---|---|---|---|---|
| Native Wi-Fi and recovery | [Four associations, harness failed](screens/companion.txt) | Partial #11 callback review | #7, #11, trial #25 | Repeated faults, WAN loss and restoration, startup race | Factory C6, router loss and reboot |
| Live aircraft and freshness | Provider to LVGL measured | Pending | #10 and #25 | Sustained 3–5 s source updates and age, quota and clock alignment | Compare provider timestamps with actual panel |
| Selection and details | [SIM100 selected](screens/selection.png) | Pending | #25 | Complete fields, missing values and expired tracks | Touch targets and readability |
| Finder, follow, history and routes | Partial selection only demonstrated | Pending | Open | Search coverage, bounded history and corroborated endpoints | Exercise real traffic and track loss |
| Alerts and audio | Squawk parsing tested | Pending | Open | Fresh-only events, deduplication, mute and test | Board audio or documented gap |
| Weather and airports | [Five tabs](screens/taf.png) and [keyboard](screens/keyboard.png) | Pending | Candidate UI | Live sources, favorites, regional gaps and stale behavior | Online and offline checks |
| Precipitation | Four live tiles reached LVGL in trial, [synthetic control](screens/rain.png) | Pending | #25 trial | TLS scheduling, refresh, legend, stale cache and release port | Verify alignment, refresh and touch |
| Aerial imagery and cache | Both profiles passed mounted synthetic cache boots | Requested | #21 | SD I/O faults, coverage, attribution and night transition | Removable SD and power loss |
| Aircraft photos and uploads | Fallback shown | Pending | Open | Licensing, upload validation and secure LAN workflow | Phone upload and SD recovery |
| Range and persistence | [25](screens/map25.png) to [30 NM](screens/map30.png), migration fixtures | Older review only | #12 and #25 | Range geometry, interrupted writes and exact-head review | Cold boot and power cycle |
| Touch, LAN and visual design | [Settings](screens/settings.png), [offline](screens/offline.png), phone mocks | Pending | Candidate UI | Contrast, keyboard, relocation and concurrent controls | Panel, phone and daylight |
| Installer and integrity | Early clean rebuilds matched in one environment | #6 findings, fixes pending review | #6, #24 and #25 | Rev3 clean comparison, independent install validation | Flash correct profile and restore |
| Endurance and hardware | SDL cycles, thermal model, paired fault trial | Pending | Open | Delivered BOM under $125, fit, thermal and extended integrated soak | Power, temperature, RF and long run |

### Evidence and ownership

Codex owns native connectivity and integration. ChatGPT owns independent visual review and a separate reliability check. Interim chief engineering covers the aircraft, competitive, packaging and physical gates. [Earlier reference probe](https://github.com/KtotheG/Flight/actions/runs/48084503297/job/147541225001) covers neither the full application nor a device. Verify production association, DNS, time synchronization, TLS, retrieval and LAN controls together. Keep estimated positions explicitly labeled and display true age.

[90c71f6 paired run](https://github.com/KtotheG/Flight/actions/runs/48918853492/job/150452652992) measured a 4.000 s median device request interval versus 9.423 s observed on the runner. Only 1/29 frame intervals and 14/30 source ages met target. Simulation substantially affects elapsed time. Hardware timing remains unknown. [Rehearsal evidence](https://github.com/KtotheG/Flight/blob/8b6b2dd83eae00ac1925d4c8d7d6f770718dfa3a/reviews/chatgpt/2026-12-12-radar.md) includes installer and cache limitations.

[8b6b2dd combined run](https://github.com/KtotheG/Flight/actions/runs/48920699589/job/150458892869), artifact 16593953997. The paired trial selected a live RainViewer observation and fetched four tiles (14,448, 334, 582 and 5,430 bytes). RAIN_RESULT success=1 and RAIN_FLUSH followed. No physical display or live screenshot was captured. The smallest internal low watermark sampled after these requests was 96,671 bytes. Aircraft request 8 timed out after 7,003 ms waiting for the shared slot. Do not promote that serialization scheme. Median start interval was 4.000 s device vs 9.409 s runner. Only 2/31 runner frame intervals and 13/32 source ages met target. Median processing was 271 ms, UI wait 920 ms and display 435 ms on runner time.

[PR #7](https://github.com/KtotheG/Flight/pull/7) at f69dd6a and [PR #21](https://github.com/KtotheG/Flight/pull/21) at ce9136f passed all listed checks. Both await independent disposition. Neither is integrated. The combined rehearsal is frozen for review.

### Shortest gated sequence

1. ChatGPT reviews #21 at ce9136f and #7 at f69dd6a separately. Codex verified the probe links on the combined tree with only the cache helper. After each authorized landing, test the new integration SHA and recheck remaining bases. Keep experiments out of this pair.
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
