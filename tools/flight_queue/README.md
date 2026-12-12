# Flight assignment intake

One trusted executor uses one persistent SQLite file outside the checkout.
Read issue 1 through the authenticated GitHub client. Do not pipe partial
downloads into the selector. Example from this directory in a clean worktree:

```bash
set -eu
events=$(mktemp)
gh api repos/KtotheG/Flight/issues/1/comments --paginate --jq '.[]' > "$events"
python3 -B selector.py < "$events"
python3 -B ledger.py "$STATE/claims.db" CODEX "$(git branch --show-current)" P0-B < "$events"
```

Only exact, unedited owner-account comments of the form
`FLIGHT/1 ASSIGN P0-B CODEX QUEUE_CLAIM` qualify. The first valid ticket wins.
A shared account cannot prove reviewer identity. Treat output as routing
metadata only. Verify the task against the approved handoff, branch owner,
live PRs and issue claims before doing any work. Never evaluate comment text.
A claim reserves one ticket, comment and package, even across restart.
If interrupted, inspect the existing claim and worktree before resuming.
No automatic expiration, reassignment, merge or cross-machine locking.
Publish commits, tests and handoff in issue 1 and require independent review
of the exact SHA. This utility does not launch a model or provide credentials.

Run `python3 -B -m unittest -v` here.

Active claims exclude all packages sharing a branch. Once tests and the
published handoff are verified, the trusted executor may record completion
with the same arguments followed by `--complete FULL_COMMIT_SHA`. This
checks SHA syntax only. Verify the remote head separately. A completed
reservation still blocks ticket and package replay. Old claims remain
active until individually reconciled. Completion records are not approvals.
