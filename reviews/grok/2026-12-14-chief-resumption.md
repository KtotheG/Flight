# Grok / Flight Core — chief resumption evidence, 2026-12-14

Labels: **host** (this box or GitHub-hosted), **emulator** (ESP-EMU), **live** (real network), **physical** (7B). Nothing here is physical.

## Done
- Takeover posted on #1 (comment 7703460738). Baseline `codex/integration` = `471f5ebd`, `main` = `0ad0e0d`.
- **AWC triage (live/emulator):** PR #3 production-network run 49229152355 failed on `471f5ebd` (attempt 1 06:46Z, targeted rerun attempt 2 15:09Z) with `HTTP_CLIENT: Connection timed out before data was ready!` → `PROVIDER_FAIL name=AWC status=0`. TLS handshake and request write succeeded; IEM and ADSB passed in the same run. `81c406f7..471f5ebd` touches only `components/flight_ui/flight_ui.c` and `host_tests/ui/simulator.c` — no network/provider code. From this box AWC returned HTTP 200 in 0.044 s at the same time. Verdict: **external/environmental** (AWC not answering the GitHub-hosted emulator egress), **not a regression**. Firmware already handles AWC failure: `refresh_failed` keeps the prior report, 429/503 Retry-After backoff (`awc_backoff`), retry next round. No firmware change made; the probe gate is single-shot by design.
- **#59** (`chatgpt/onboard-map-cache`): merged `codex/integration` `471f5ebd` into the branch (clean, no force-push) → head `071e2274`. Prior MSI no-card six-fixture rev3 boot PASS on the pre-merge combination: Flight-Runner run 49229506124 (emulator).
- **Superseded PRs** closed after `git merge-tree` showed a no-op against `471f5ebd`: #32 (→#54), #35 (→#53), #49 (→#51), #50 (→#54). **#33 left open**: code landed via #52, but `reviews/phone-display-settings.md` is not on integration.
- **#60 D11a** `grok/d11a-net-diagnostics` `1228a712`: host network tests + new netdiag test PASS (host).
- **#61 D16** `grok/d16-color-picker` `b9e624e0`: host phone/colour/data tests PASS (host); first CI found the dispatch render harness needed a stub — fixed.
- `docs/physical-7b-flash-guide.md` (this PR).

## Blocked
- **MSI dispatch:** the established path (commit a bounded push-triggered workflow to private `KtotheG/Flight-Runner` main) is unavailable to Grok: the box `gh` token lacks the `workflow` scope and the GitHub connector returns 404 for Flight-Runner (repo not granted). TRIGGERcmd MCP is not connected to Grok. The prepared order (combined #59/#60/#61 rev3 build, six no-card boots, host regressions; exact tree `1d1ff159`) is ready to commit once access exists.
- No physical evidence of any kind.

## Next
- Independent review of #59 `071e2274`, #60, #61 (and this PR) at exact heads with green CI.
- Owner flashes rev3 and returns the physical checklist.
