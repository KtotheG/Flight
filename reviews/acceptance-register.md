# Authoritative acceptance register
Working branch: codex/integration. Main is release target, not a parallel development baseline. Before claiming work, read this register, issue #1, current PRs and CI. Claim exclusive task ownership in issue #1 with base SHA and deliverable; release or reassign stalled claims. Update evidence here via reviewed changes. A passing component test is not end-to-end acceptance.

| Gate | Owner | Evidence / current state | Required closure |
|---|---|---|---|
| Production native Wi-Fi and live data | Codex | Reference only: https://github.com/KtotheG/Flight/actions/runs/48084503297/job/147541225001 | Production application association, DHCP, DNS, TLS, aircraft/weather/imagery retrieval, LAN controls, disconnect/recovery |
| Aircraft refresh | Grok | 180 s reported by independent audit; verify configuration | Compare lawful free providers and quota budgets; mandatory genuine source position updates every 3–5 s; measure source-to-display age and quota including retries; async fetch, per-aircraft seen_pos, nearest-first, stale removal, bounded backoff and explicit estimated positions; no paid service or quota evasion |
| GUI visual acceptance | Additional ChatGPT | Functional LVGL tests reported; visual review pending | Inspect actual 1024x600 rendered screens, typography, contrast, accessibility, interaction and error states; fix defects |
| Competitive features | Chief engineer | [Matrix](chatgpt/competitive-acceptance-sportys.md) | Evidence for every matrix row; explicit gaps, no silent omissions |
| Reliability | Additional ChatGPT / Codex, distinct claims | Component tests reported | Integrated restart, interrupted storage, network loss, memory and sustained operation |
| Packaging | Chief engineer | PR #6 pending verification | Independent review, CI, reproducible installer and verified BOM |
| Physical acceptance | Chief engineer | Not tested | Exact hardware, thermal and sustained operation; separate from virtual acceptance |
| Range migration and geometry | Codex (D6), Grok (acceptance) | PR #8 fixture base `7f21a69`; D6 follow-up adds conservative viewport query and rev3 emulator CI | Exact-head CI and independent review; verify legacy/new key precedence, invalid values and interrupted writes; Mercator ring distance varies with latitude and bearing |
| Radar and imagery cache | Chief engineer | HOLD, Grok 7577478681 | Coverage/time/attribution, validated bounded cache, night rendering |
| Routes, alerts, search and photos | Chief engineer | HOLD, Grok 7579391925 | Lawful data, explicit scheduled route label, fresh positioned alerts, search/follow/history, photo attribution and decoder |

## Review protocol
Every gate closure must record commit SHA, exact run/job or artifact URL, test scope, observed result and independent reviewer. No self-approved unsupported claims. While CI runs advance a distinct claimed task. No repeated reference Wi-Fi experiments unless a changed dependency or regression requires them. No paid services or purchases. Quality outranks deadline. Independent reviewer remains read-only unless explicitly assigned implementation. Routine coordination stays in issue #1; owner notified only for indispensable action or final deliverable.

## Combined review candidate, 2026-12-11

Issue #1 audit 7638113707. #25 is the shared rehearsal on #7, pending
independent review. Keep codex/integration authoritative. Reconcile each
original change and its CI coverage before landing. Do not apply twice.
No acceptance row closes from this rehearsal.

| Capability | Observed by Codex | Missing evidence |
|---|---|---|
| Display range to provider query | Host map to feed planner for all nine selections at Phoenix. Display selection stays in tenths through publication and stale checks. Provider receives whole NM covering the viewport. | Concurrent range change during live request, physical reception and actual position age |
| Touch interaction | Simulated 1024x600 production LVGL callbacks with SDL pointer input for tracking, range, theme, weather tabs, scrolling, map, ICAO, relocation and offline display | Independent visual and physical review |
| Connectivity | Host production callback with simulated disconnect and lost-IP inputs. Prior #25 probe only tested standalone networking. | Full application DHCP through live content, LAN controls and recovery |
| Installation | Generated 32 MiB layout and checksummed images checked against expected table. See D12f evidence. | Clean rebuild comparison, independent validation and physical install |
| Persistence | #12 legacy-ui rev3 CI timed out twice, last job 150368070627 | Resolve remote failure and verify combined migrations on both profiles |

[Combined evidence and open boundaries](chatgpt/2026-12-11-combined-flight.md).
Simulated full-app DHCP observed. Live HTTPS passed in the separate probe.
Early clean builds matched locally with the reproducibility setting. Retain
all independent review, CI, live application and physical acceptance holds.

[Selection, migration and desk review](chatgpt/2026-12-11-boot-and-selection.md).
Both combined ESP-EMU builds passed legacy, saved and invalid UI migration
under a controlling PTY. The selected-aircraft panel passed a synthetic
pointer scroll and expiry test. Independent review and live data required.

[December 12 combined application tests](chatgpt/2026-12-12-paired.md).
Six normal migration boots and both installer image sets verified locally.
Virtual feed days cover outage expiry and backoff. Keep live freshness,
companion restart, radar, physical and independent review gates open.

4790456 paired CI completed. Only 1/19 source-to-UART ages within 5 s.
[Stage analysis and limits](chatgpt/2026-12-12-paired.md). Radar timing
policy has synthetic tests only. Preserve the live and physical holds.

December 12 follow-up from f17452b. Host data suite passed 108 XYZ viewport
cases including wrap, tile budget and complete masks under ASan/UBSan.
Three host stage tests passed (python3 -B -m unittest test_stages inside
host_tests/emulator/network). Map planning does not provide live radar.
The companion-only experiment filters replies without waiting UIDs
before the three-slot RX queue. This does not address simultaneous
waiter ordering, UID reuse or the timeout race after the check.
No production restart or automatic merge authorized by this evidence.

[Precipitation and recovery](chatgpt/2026-12-12-radar.md). Verified synthetic
compositing and controls plus individual paired faults in isolated firmware.
Require live imagery, repeated recovery, exact-head review and physical checks.

December 12 live replay at b94c6f0: 0/15 frames within five seconds of
source at runner UART, radar failed closed during signature verification
after MPI allocation failure. [Diagnosis and follow-up tests](chatgpt/2026-12-12-radar.md#live-paired-baseline-and-recovery-diagnostics).
Keep freshness, live precipitation and sustained radio recovery open.

Follow-up to 3bc5a3d on #25: two five-second companion outages recovered
in ESP-EMU using controlled host resets with settings retained. Continuous
rearm has only simulated-clock evidence. The device installer now requires
an in-image build mode marker even if the cache is absent. This detects
mixed build artifacts and excludes older unmarked images. It does not
authenticate the builder or establish that the firmware is safe to flash.
