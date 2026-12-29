#!/bin/bash
# Run the real-x87 differential fuzz over a list of leaf functions ("leaf_VA SIZE" per line) and keep a summary.
# Usage: tools/x87sem/difftest/run_leaf_batch.sh LIST OUTDIR [N]
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"; cd "$ROOT"
LIST="$1"; OUT="$2"; N="${3:-300}"
mkdir -p "$OUT"; : > "$OUT/summary.txt"
while read -r F SIZE; do
  LIFT_BYTES=$(printf '0x%x' $((SIZE + 16))) tools/x87sem/difftest/run.sh build/x87sem/sa2v "$F" "$N" 1 > "$OUT/$F.log" 2>&1
  echo "$F rc=$? $(grep -E "cases|differ" "$OUT/$F.log" | grep -v nanbits | grep -v 'e\.g\.' | tr '\n' ' ')" >> "$OUT/summary.txt"
done < "$LIST"
