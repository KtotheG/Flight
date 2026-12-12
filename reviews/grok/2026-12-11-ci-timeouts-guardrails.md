# CI timeout, concurrency and duplicate-trigger guardrails (Grok)

Base: `codex/integration` @ `2fd8fc38`. Branch: `grok/ci-timeouts-guardrails`.

## Why
Two PR #12 `Flight integration` runs (48643385400, 48642883049) hung and ran to
GitHub's 360-minute default job timeout, about 6 h each (about 720 minutes total).
The three portable workflows (`host-tests`, `location-store`, `mock-nvs`) also ran
twice on every feature-branch push that had an open PR. The account then hit the
Actions billing/spending-limit block. The owner made the repo public on
2026-12-11 to restore Actions and wants it private again after the minutes reset.

## Change
- Every job gets `timeout-minutes`: 15 for host jobs, 30 for firmware/emulator jobs.
- Every workflow gets `concurrency: { group: "${{ github.workflow }}-${{ github.ref }}", cancel-in-progress: true }`.
- `host-tests.yml`, `location-store.yml`, `mock-nvs.yml`: `push` limited to
  `[main, codex/integration]`; `pull_request` and `workflow_dispatch` kept.
  This is the same trigger change as Codex PR #13, so #13 can be closed as superseded once this lands.
- No job steps, commands, permissions or check names changed.

## Validation
- HOST: `actionlint` clean; `git diff --check` clean.
