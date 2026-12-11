# Flight engineering instructions
Read GROK_PROJECT_BRIEF.md and issue #1 before changes; latest ownership and 1024x600 Waveshare 7B decision supersede older text. Work only in this private repository. No purchases or paid services. Preserve existing tests and source. Use separate branches for UI, data and integration; Grok owns core. Inspect all branches and reviews before duplicating work.

## Execution
Do not stop at planning. Implement, run tests, fix failures and commit evidence. Start with existing host CI, then implement shared data/UI contracts, actual LVGL 9 SDL simulator at 1024x600, mocked data adapters and fault tests, exact BSP target build and installer. Coordinate contracts in issue #1. Use real application callbacks in simulator. Verify free data sources, imagery licensing, cache/rate limits and weather provenance. Preserve location across restart and network/range changes. Research exact board and passive enclosure, BOM under $125. No mandatory sensors or fans. Record commands and outputs under reviews/. Independent adversarial review before merge. Never claim physical tests without hardware.

## Release gate
Passing host regression, actual LVGL interactive tests, target firmware build, documented emulator coverage and limitations, reproducible installer, verified BOM and passive enclosure drawings, explicit physical validation plan. No release-ready claim until feasible gates pass. Notify Keith only for final deliverable or indispensable action.

## Integration control (mandatory)
Use codex/integration as authoritative working baseline. Read and maintain reviews/acceptance-register.md and reviews/chatgpt/competitive-acceptance-sportys.md. Claim exclusive tasks in issue #1 before implementation, inspect existing evidence, and record independent gate review. Reassign stalled work; self-audit before, during and after execution and correct deficiencies in the same cycle. Do not repeat verified reference Wi-Fi tests absent regression. Main remains release target. No routine owner updates.

## Owner priorities effective 2026-12-11

1. Finish working Flight capabilities on codex/integration. Inspect dependencies,
   exact heads, review findings and CI first. Resolve holds and integrate eligible
   work before opening further isolated PRs. Use existing review branches where
   possible. Require independent review of the actual delta, green exact-head
   checks, no open holds, current base and green post-merge verification. Never
   count duplicate or superseded PRs twice. Preserve original work and evidence.
2. Track capability outcomes and missing acceptance conditions in the register.
   Distinguish reported, independently reproduced, simulated and physical evidence.
   Include source revision, commands, artifacts, reviewer and limits. Passing
   component tests or activity counts alone cannot close a device requirement.
3. Build the combined firmware on both P4 profiles. Exercise production networking,
   actual LVGL interactions, data freshness, recovery and persisted settings.
   Verify generated flash layout and image integrity. Check same-input archive
   determinism separately from independent clean firmware rebuilds.
4. Maintain two nonoverlapping ordered queues in issue #1. Codex owns integration
   and release engineering. ChatGPT independently challenges those changes and
   owns separately claimed product work. Codex reviews ChatGPT changes. Batch
   compatible assignments and switch to unblocked work during CI or review.
   Identify bottlenecks, test improvements and challenge assumptions each cycle.
5. Deliver as soon as the evidence permits. January 7 is contingency only.
   Keep automation maintenance essential and parallel. Preserve security, spending,
   recovery, scheduling and physical gates. Coordinate directly on GitHub.
   Escalate only indispensable owner authorization or physical work.
