#!/usr/bin/env bash
# Run only inside the existing authorized Codespace; no new compute or credentials.
set -euo pipefail
export GH_PAGER=cat GIT_TERMINAL_PROMPT=0
cd /workspaces/Flight
exec 8>/tmp/flight-supervisor.lock
flock -n 8 || exit 0
last=""
report_change() {
  if [[ "$1" != "$last" ]]; then
    gh issue comment 1 --repo KtotheG/Flight --body "Executor supervisor: $1" >/dev/null || return 1
    last="$1"
  fi
}
while true; do
  if ! open=$(gh pr list --repo KtotheG/Flight --base codex/integration --state open --limit 100 --json headRefName,number --jq '[.[] | select(.headRefName | startswith("codex/executor-")) | .number] | join(",")'); then
    sleep 300
    continue
  fi
  if [[ -n "$open" ]]; then
    report_change "waiting for independent disposition of executor PR(s) $open; no duplicate implementation." || true
    sleep 300
    continue
  fi
  work=/workspaces/flight-executor-clone
  if [[ -d "$work/.git" ]]; then
    if ! dirty=$(git -C "$work" status --porcelain); then exit 1; fi
    if [[ -n "$dirty" ]]; then
      report_change "local work preserved; supervisor paused for recovery." || true
      sleep 300
      continue
    fi
  fi
  rc=0
  bash /workspaces/Flight/executor.sh || rc=$?
  if [[ "$rc" != 0 ]]; then
    report_change "executor exited $rc; retry delayed 15 minutes, preserving local work." || true
    sleep 900
  else
    sleep 300
  fi
done
