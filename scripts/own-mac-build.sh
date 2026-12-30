#!/usr/bin/env bash
# Have Haseeb's own Mac build the Mac app (.github/workflows/own-mac.yml).
#
#   scripts/own-mac-build.sh <commit> <version> <channel> <build number>
#
# Needs GH_TOKEN with actions: write, and GITHUB_REPOSITORY. Prints the id of the
# run that holds the finished files. Prints nothing when that Mac is away, busy
# or fails, so that the caller builds on GitHub's Mac instead.
set -euo pipefail
[ $# -eq 4 ] || { echo "usage: scripts/own-mac-build.sh <commit> <version> <channel> <build number>" >&2; exit 2; }
api="repos/$GITHUB_REPOSITORY/actions"
say() { echo "$(date -u +%T) $*" >&2; }

# GitHub answers with the new run's id.
run=$(gh api -X POST "$api/workflows/own-mac.yml/dispatches" -f ref="${OWN_MAC_REF:-dev}" -F return_run_details=true \
  -f "inputs[commit]=$1" -f "inputs[version]=$2" -f "inputs[channel]=$3" -f "inputs[build]=$4" --jq .workflow_run_id) || run=""
[[ "$run" =~ ^[0-9]+$ ]] || { say "Could not start a build on Haseeb's Mac."; exit 0; }
say "Asked Haseeb's Mac: run $run"

give_up() {
  say "$1; GitHub's Mac takes over."
  gh api -X POST "$api/runs/$run/cancel" >/dev/null || true
  exit 0
}

# A job for a Mac that is asleep would wait for a day. Each of the run's jobs
# gets 5 minutes to find its machine, not counting the time that Mac spends on
# an earlier build, and the whole run gets an hour.
waited=0
checks=0
while [ "$checks" -lt 360 ]; do
  checks=$((checks + 1))
  state=$(gh api "$api/runs/$run" --jq '.status + " " + (.conclusion // "")') || state=unknown
  case "$state" in
    "completed success") say "Built on Haseeb's Mac."; echo "$run"; exit 0 ;;
    completed*) say "The build on Haseeb's Mac ended: ${state#completed }; GitHub's Mac takes over."; exit 0 ;;
  esac
  working=$(gh api "$api/runs/$run/jobs" --jq '[.jobs[] | select(.status == "in_progress")] | length') || working=1
  if [ "$working" = 0 ]; then
    working=$(gh api "$api/workflows/own-mac.yml/runs?status=in_progress" --jq "[.workflow_runs[] | select(.id != $run)] | length") || working=0
  fi
  if [ "$working" = 0 ]; then waited=$((waited + 1)); else waited=0; fi
  [ "$waited" -lt 30 ] || give_up "Haseeb's Mac did not answer for 5 minutes"
  sleep "${OWN_MAC_PAUSE:-10}"
done
give_up "Haseeb's Mac was not done after an hour"
