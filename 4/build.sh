#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
# скопировать токенизатор из ЛР3 если ещё нет
for d in indexer search; do
  for f in tokenizer.hpp tokenizer.cpp porter.hpp porter.cpp; do
    if [[ ! -f "$ROOT/$d/$f" && -f "$ROOT/../3/tokenizer/$f" ]]; then
      cp "$ROOT/../3/tokenizer/$f" "$ROOT/$d/$f"
    fi
  done
done
# общие hpp в search
for f in dynarray.hpp sort.hpp binformat.hpp; do
  cp -f "$ROOT/indexer/$f" "$ROOT/search/$f"
done
make -C "$ROOT/indexer"
make -C "$ROOT/search"
echo "OK: indexer/build_index , search/boolean_search"