# Portable CI trigger consolidation

Base: `2fd8fc389e696386488aa8dad4d128c498f4b506` on `codex/integration`.

Flight PR #7 produced both pull-request and push runs for the three portable
workflows on the same feature head. Keep every pull-request check and manual
run, and keep push checks on `codex/integration` and `main`. Jobs, check names,
permissions, commands, and the firmware/emulator workflows are unchanged.
Use manual dispatch when a feature branch needs checks before a PR opens.

HOST validation: `git diff --check` passed. An isolated PyYAML BaseLoader
comparison of all three workflows against the base asserted that every
non-trigger key and value matched and that the only restricted event was
`push`, with both landing branches explicitly listed.

GitHub rejected a new PR #7 job before runner startup with an account-payment
or spending-limit annotation. The exact account cause requires billing access.
Preserve existing merge gates while this is resolved.
[Workflow run](https://github.com/KtotheG/Flight/actions/runs/48735353800/job/149814340622)
