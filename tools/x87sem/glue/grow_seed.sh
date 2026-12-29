#!/bin/bash
# Grow a reached-set seed: link the reached set (link_all.sh host OUTDIR with SA2V_TABLE_SEED), run it, and when the
# game reaches a function outside the set, add it to the seed and relink. Stops at anything else.
# Usage: tools/x87sem/glue/grow_seed.sh SEED.txt OUTDIR [ROUNDS] [SECONDS]   (SA2V_INPUT etc. pass through)
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"; cd "$ROOT"
SEED=$1; OUT=$2; MAX=${3:-50}; SECS=${4:-40}
for r in $(seq 1 "$MAX"); do
  SA2V_TABLE_SEED=$SEED tools/x87sem/glue/link_all.sh host "$OUT" > "$OUT.link.log" 2>&1 || { tail -3 "$OUT.link.log"; exit 1; }
  SA2V_MAX_SECONDS=$SECS SA2V_REC=${SA2V_REC:-/dev/null} "$OUT/test_glue" game-files/steam/sonic2app.exe.unpacked.exe pe > "$OUT.run.txt" 2>&1
  L=$(grep -E "^TRAP|LIMIT|HOST FAULT" "$OUT.run.txt" | head -1); echo "round $r: $L"
  V=$(sed -nE 's/^TRAP (call|jump|guest call) to (0x[0-9a-f]+): no translated function there$/\2/p' "$OUT.run.txt" | sed -E 's/^0x0*/0x/')
  [ -z "$V" ] && exit 0
  echo "$V" >> "$SEED"
  [ -f build/x87sem/lift/boot_${V#0x}.sa2v.host.o ] || tools/x87sem/glue/build_batch.sh host <(echo $V) 1 1
done
