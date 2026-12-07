#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"

copy_if_missing() {
  local src="$1" dst="$2"
  if [[ ! -f "$dst" && -f "$src" ]]; then cp "$src" "$dst"; fi
}

# токенизатор
for f in tokenizer.hpp tokenizer.cpp porter.hpp porter.cpp; do
  copy_if_missing "$ROOT/../3/tokenizer/$f" "$ROOT/search/$f"
done
# общие hpp из ЛР4
for f in dynarray.hpp sort.hpp binformat.hpp; do
  copy_if_missing "$ROOT/../4/indexer/$f" "$ROOT/search/$f"
  copy_if_missing "$ROOT/../4/search/$f" "$ROOT/search/$f"
done

make -C "$ROOT/search"
echo "Built: $ROOT/search/boolean_search"