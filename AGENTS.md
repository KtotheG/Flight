# Flight engineering instructions
Read GROK_PROJECT_BRIEF.md and issue #1 before changes; latest ownership and 1024x600 Waveshare 7B decision supersede older text. Work only in this private repository. No purchases or paid services. Preserve existing tests and source. Use separate branches for UI, data and integration; Grok owns core. Inspect all branches and reviews before duplicating work.

## Execution
Do not stop at planning. Implement, run tests, fix failures and commit evidence. Start with existing host CI, then implement shared data/UI contracts, actual LVGL 9 SDL simulator at 1024x600, mocked data adapters and fault tests, exact BSP target build and installer. Coordinate contracts in issue #1. Use real application callbacks in simulator. Verify free data sources, imagery licensing, cache/rate limits and weather provenance. Preserve location across restart and network/range changes. Research exact board and passive enclosure, BOM under $125. No mandatory sensors or fans. Record commands and outputs under reviews/. Independent adversarial review before merge. Never claim physical tests without hardware.

## Release gate
Passing host regression, actual LVGL interactive tests, target firmware build, documented emulator coverage and limitations, reproducible installer, verified BOM and passive enclosure drawings, explicit physical validation plan. No release-ready claim until feasible gates pass. Notify Keith only for final deliverable or indispensable action.

## Integration control (mandatory)
Use codex/integration as authoritative working baseline. Read and maintain reviews/acceptance-register.md and reviews/chatgpt/competitive-acceptance-sportys.md. Claim exclusive tasks in issue #1 before implementation, inspect existing evidence, and record independent gate review. Reassign stalled work; self-audit before, during and after execution and correct deficiencies in the same cycle. Do not repeat verified reference Wi-Fi tests absent regression. Main remains release target. No routine owner updates.
