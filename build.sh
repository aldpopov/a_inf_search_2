#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
make -C "$ROOT/3/tokenize"
make -C "$ROOT/4/indexer"
make -C "$ROOT/5/search"
echo "OK: tokenize_pipeline, build_index, boolean_search"