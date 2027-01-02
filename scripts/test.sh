#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

. "$ROOT/scripts/toolchain.sh"
if [ ! -x "$BLOOD" ]; then
  echo "test.sh: missing compiler ($BLOOD). Run ./scripts/bootstrap.sh first." >&2
  exit 1
fi
ensure_std_store
if [ "$(uname -s)" = "Darwin" ]; then
  export MACOSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-15.0}"
  bash "$ROOT/scripts/build-translate-mac.sh"
fi
DB="${BLOOD_DB:-$ROOT/.blood/store}"

START_MS="$(($(date +%s) * 1000))"
log_run() {
  local rc="$1"
  local end_ms elapsed kind
  end_ms="$(($(date +%s) * 1000))"
  elapsed=$((end_ms - START_MS))
  if [ "$rc" -ne 0 ]; then
    kind="refusal"
  elif [ "$elapsed" -ge 5000 ]; then
    kind="slow"
  else
    kind="run"
  fi
  "$ROOT/scripts/blood-feedback.sh" log "$kind" "$elapsed" "test.sh (exit=$rc)" >/dev/null 2>&1 || true
}
trap 'rc=$?; log_run "$rc"' EXIT
if [ "$#" -gt 0 ]; then
  run_blood --db "$DB" --format=tty test "$@"
else
  # Every test file the workspace owns: the app's and the shared ui toolkit's.
  TESTS=()
  while IFS= read -r f; do
    TESTS+=("$f")
  done < <(find src -name '*_tests.blood' -type f | sort)
  TESTS+=(libs/ui{,_*}/*_tests.blood libs/plugin{,-*}/*_tests.blood)
  # ORLOK_TEST_SHARD=2/4 runs the second of four equal shares, so CI can spread the suite over jobs.
  if [ -n "${ORLOK_TEST_SHARD:-}" ]; then
    if ! [[ "$ORLOK_TEST_SHARD" =~ ^([1-9][0-9]?)/([1-9][0-9]?)$ ]] || [ "${BASH_REMATCH[1]}" -gt "${BASH_REMATCH[2]}" ]; then
      echo "test.sh: ORLOK_TEST_SHARD must look like 2/4, not '$ORLOK_TEST_SHARD'" >&2
      exit 2
    fi
    SHARE=()
    for ((i = BASH_REMATCH[1] - 1; i < ${#TESTS[@]}; i += BASH_REMATCH[2])); do
      SHARE+=("${TESTS[$i]}")
    done
    TESTS=("${SHARE[@]}")
  fi
  run_blood --db "$DB" --format=tty test "${TESTS[@]}"
fi
