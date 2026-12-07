#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
mkdir -p "$ROOT/results"
"$ROOT/indexer/build_index" \
  "$ROOT/../3/corpus" \
  "$ROOT/results/index.bidx" \
  "$ROOT/results/index_stats.json"
cat "$ROOT/results/index_stats.json"