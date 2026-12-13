# Authoritative acceptance register
Working branch: codex/integration. Main is release target, not a parallel development baseline. Before claiming work, read this register, issue #1, current PRs and CI. Claim exclusive task ownership in issue #1 with base SHA and deliverable; release or reassign stalled claims. Update evidence here via reviewed changes. A passing component test is not end-to-end acceptance.

| Gate | Owner | Evidence / current state | Required closure |
|---|---|---|---|
| Production native Wi-Fi and live data | Codex | Reference only: https://github.com/KtotheG/Flight/actions/runs/48084503297/job/147541225001 | Production application association, DHCP, DNS, TLS, aircraft/weather/imagery retrieval, LAN controls, disconnect/recovery |
| Aircraft refresh | Grok | 180 s reported by independent audit; verify configuration | Compare lawful free providers and quota budgets; mandatory genuine source position updates every 3–5 s; measure source-to-display age and quota including retries; async fetch, per-aircraft seen_pos, nearest-first, stale removal, bounded backoff and explicit estimated positions; no paid service or quota evasion |
| GUI visual acceptance | Additional ChatGPT | Functional LVGL tests reported; visual review pending | Inspect actual 1024x600 rendered screens, typography, contrast, accessibility, interaction and error states; fix defects |
| Competitive features | Chief engineer | [Matrix](chatgpt/competitive-acceptance-sportys.md) | Evidence for every matrix row; explicit gaps, no silent omissions |
| Reliability | Additional ChatGPT / Codex, distinct claims | Component tests reported | Integrated restart, interrupted storage, network loss, memory and sustained operation |
| Packaging | Chief engineer | #24 merged. [Dual-profile boot and upgrade evidence](https://github.com/KtotheG/Flight/blob/40653abda4bd537272faa36805cf6c7b758f7fb0/reviews/integration/aircraft-network-landing.txt) at 1f39d97 | Compare clean builds per profile, verify release filenames, independent review, verified BOM and physical flash |
| Physical acceptance | Chief engineer | Not tested | Exact hardware, thermal and sustained operation; separate from virtual acceptance |
| Range migration and geometry | Codex (D6), Grok (acceptance) | PR #8 fixture base `7f21a69`; D6 follow-up adds conservative viewport query and rev3 emulator CI | Exact-head CI and independent review; verify legacy/new key precedence, invalid values and interrupted writes; Mercator ring distance varies with latitude and bearing |
| Radar and imagery cache | Chief engineer | HOLD, Grok 7577478681 | Coverage/time/attribution, validated bounded cache, night rendering |
| Routes, alerts, search and photos | Chief engineer | HOLD, Grok 7579391925 | Lawful data, explicit scheduled route label, fresh positioned alerts, search/follow/history, photo attribution and decoder |

## Review protocol
Every gate closure must record commit SHA, exact run/job or artifact URL, test scope, observed result and independent reviewer. No self-approved unsupported claims. While CI runs advance a distinct claimed task. No repeated reference Wi-Fi experiments unless a changed dependency or regression requires them. No paid services or purchases. Quality outranks deadline. Independent reviewer remains read-only unless explicitly assigned implementation. Routine coordination stays in issue #1; owner notified only for indispensable action or final deliverable.

## Ordered countertop completion queue

1. Land independently reviewed aircraft markers and precipitation in small
   increments. Verify the combined production LVGL UI, explicit Weather Radar
   control, aircraft selection, and all nine map ranges. Refresh the actual
   iPhone-accessible demonstration from that combined tree.
2. Prove source-to-display freshness and recovery with provider and HTTPS
   timing, receipt and publication time, the first rendered frame, and
   representative load. Keep independent weather, connection, and data
   packages moving while telemetry or an external source is blocked.
3. Verify settings, paired phone controls, installer and reproducibility on
   exact integrated early and rev3 firmware. Produce hashed packages and an
   operator checklist from the approved candidate.
4. Confirm the delivered hardware quote, component compatibility, enclosure
   fit, passive cooling, and the physical bench and soak checklist. Hardware
   modeling and emulation can proceed in parallel with software checks.
5. Complete each remaining acceptance row with exact evidence and independent
   review. Leave the final release decision and any physical or purchasing
   authorization with Keith.

Keep the separate 24-hour execution trial and Plan B validation active while
the product queue advances. Expand or reorder this queue when measurements
change the critical path, and record the reason in issue #1.

### Verified landing evidence, December 13

- **Weather report ordering** — [#44](https://github.com/KtotheG/Flight/pull/44)
  landed at `7dc767033974ec752a0551e9fed6371496ff08ec`. Independent HOST
  regression caught the pre-fix delayed METAR path and passed on the reviewed
  and identical landing trees. The verified scope covers same-station
  METAR/TAF ordering, equal-time corrections, station switches, empty
  responses and corrected clock recovery. Both P4 target packages and
  [network emulation](https://github.com/KtotheG/Flight/actions/runs/49061553261)
  passed on the landing SHA. Live station reliability remains open.
- **Selectable precipitation radar** — [#29](https://github.com/KtotheG/Flight/pull/29)
  landed at `f454eb32ccbcf97c5157f55efe3d3ee8d54efebc`. Seven exact-head
  checks passed and independent production SDL showed the switch and opacity
  states. A fresh HOST capture of RainViewer data passed through the
  production parser, decoder and compositor, publishing both a transparent
  and a precipitation-covered viewport. Landing CI is active and the native
  device provider path remains open.

### Worker recovery evidence, December 13

- **Isolated HOST recovery** — Temporal CLI 1.10.2 and Python SDK 1.36.0
  ran the production host suites at [#46 exact head](https://github.com/KtotheG/Flight/commit/714d0a105f0af773855b27affc14fc13a719eb0c).
  The original worker passed `bash host_tests/radar/run.sh` (38 canvases,
  radar framing, cache, and bounds), then synced the receipt before its
  activity completed. After an intentional stop, a replacement rebuilt the
  exact source in a fresh directory, verified the test and log SHA-256
  digests, and resumed the same radar activity on attempt two. It then passed
  `bash host_tests/data/run_tests.sh`, including 512 dispatch states. Each
  suite executed once. The checks used LVGL 9.3.0, cJSON 1.7.19, and radar
  ASan/UBSan with local leak detection disabled.
- **Recovery scope** — The test used separate workers on one host and a
  shared evidence directory. It did not stop the scheduled worker. R3
  separately showed a substantive connector geometry check after shell
  failure and a later shell-backed reproduction and fix. An independent
  replacement of the scheduled worker and host/storage-loss recovery
  remain open.
  [Connector fallback](https://github.com/KtotheG/Flight/issues/1#issuecomment-7665241243) ·
  [Shell recovery](https://github.com/KtotheG/Flight/issues/1#issuecomment-7665963976)
