#!/usr/bin/env bash
# Continuous performance & binary-size check for Switchblade (`--bench-json`).
#
# Usage:
#   ./scripts/bench-check.sh                       # 3-run median vs bench/baseline.json
#   ./scripts/bench-check.sh --update              # refresh bench/baseline.json + append bench/history.tsv
#   ./scripts/bench-check.sh --vs <baseline_bin>   # interleaved A/B/A/B/A/B comparison against another binary
#   ./scripts/bench-check.sh --bin <candidate_bin> # override candidate binary (default: ./.build/switchblade)
#
# Tunables:
#   SWITCHBLADE_BENCH_MAX_PCT=20      max allowed latency regression percentage (default: 20)
#   SWITCHBLADE_BENCH_MAX_SIZE_KB=300 max allowed binary size increase in KiB (default: 300)
#   SWITCHBLADE_BENCH_RUNS=3          number of runs per binary (default: 3)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
. "$ROOT/scripts/brand.sh"
. "$ROOT/scripts/toolchain.sh"

BIN="$ROOT/.build/$BRAND_CLI"
VS_BIN=""
UPDATE=0
BASELINE_FILE="$ROOT/bench/baseline.json"
HISTORY_FILE="$ROOT/bench/history.tsv"

while [ $# -gt 0 ]; do
  case "$1" in
    --update)
      UPDATE=1
      shift
      ;;
    --vs)
      [ $# -ge 2 ] || { echo "bench-check.sh: --vs requires a baseline binary path" >&2; exit 2; }
      VS_BIN="$2"
      shift 2
      ;;
    --bin)
      [ $# -ge 2 ] || { echo "bench-check.sh: --bin requires a candidate binary path" >&2; exit 2; }
      BIN="$2"
      shift 2
      ;;
    --baseline)
      [ $# -ge 2 ] || { echo "bench-check.sh: --baseline requires a JSON file path" >&2; exit 2; }
      BASELINE_FILE="$2"
      shift 2
      ;;
    -h|--help)
      sed -n '2,13s/^# \{0,1\}//p' "$0"
      exit 0
      ;;
    *)
      echo "usage: scripts/bench-check.sh [--update] [--vs OTHER_BIN] [--bin BIN] [--baseline FILE]" >&2
      exit 2
      ;;
  esac
done

if [ ! -x "$BIN" ]; then
  echo "bench-check.sh: missing executable $BIN (run ./scripts/build.sh --release --unsigned first)" >&2
  exit 1
fi
if [ -n "$VS_BIN" ] && [ ! -x "$VS_BIN" ]; then
  echo "bench-check.sh: missing comparison executable $VS_BIN" >&2
  exit 1
fi
if [ "$UPDATE" != "1" ] && [ -z "$VS_BIN" ] && [ ! -f "$BASELINE_FILE" ]; then
  echo "bench-check.sh: missing $BASELINE_FILE (run ./scripts/bench-check.sh --update to seed)" >&2
  exit 1
fi
if [ ! -x "$BLOOD" ]; then
  echo "bench-check.sh: missing compiler ($BLOOD). Run ./scripts/bootstrap.sh first." >&2
  exit 1
fi
ensure_std_store

MAX_PCT="${ORLOK_BENCH_MAX_PCT:-${SWITCHBLADE_BENCH_MAX_PCT:-20}}"
MAX_SIZE_KB="${ORLOK_BENCH_MAX_SIZE_KB:-${SWITCHBLADE_BENCH_MAX_SIZE_KB:-300}}"
RUNS="${ORLOK_BENCH_RUNS:-${SWITCHBLADE_BENCH_RUNS:-3}}"
GIT_SHA="$(git rev-parse --short=9 HEAD 2>/dev/null || echo unknown)"

case "$(uname -s)/$(uname -m)" in
  Darwin/arm64) HOST_PLATFORM="macos-arm64" ;;
  Linux/x86_64) HOST_PLATFORM="linux-x86_64" ;;
  *)            HOST_PLATFORM="$(uname -s | tr '[:upper:]' '[:lower:]')-$(uname -m)" ;;
esac

"$BLOOD" run "$ROOT/tools/bench_check.blood" -- \
  "$BIN" "$VS_BIN" "$UPDATE" "$BASELINE_FILE" "$HISTORY_FILE" \
  "$MAX_PCT" "$MAX_SIZE_KB" "$RUNS" "$BLOOD_TAG" "$BLOOD_COMMIT" "$GIT_SHA" "$HOST_PLATFORM"
