#!/bin/bash
# Whole-program boot with on-demand fill-in: link every translated function (link_all.sh), run the game on the Mac,
# and when it traps on code that has no translation yet (a jump into the middle of a function, a pointer the scans
# missed), translate that address, relink and run again.
# Usage: tools/x87sem/glue/discover_all.sh OUTDIR [MAX_ROUNDS] [SECONDS]
set -e
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"; cd "$ROOT"
OUT=$1; MAX=${2:-100}; SECS=${3:-90}
EXE=game-files/steam/sonic2app.exe.unpacked.exe
for round in $(seq 1 "$MAX"); do
  tools/x87sem/glue/link_all.sh host "$OUT" > "$OUT/link.log" 2>&1 || { tail -5 "$OUT/link.log"; exit 1; }
  set +e; SA2V_MAX_SECONDS=$SECS SA2V_REC="${SA2V_REC:-$OUT/boot.sa2s}" "$OUT/test_glue" $EXE pe > "$OUT/run.txt" 2>&1; rc=$?; set -e
  cp "$OUT/run.txt" "$OUT/run$round.txt"
  echo "round $round: $(tail -1 "$OUT/run.txt")"
  NEXT=$(sed -nE 's/^TRAP (call|jump|guest call) to (0x[0-9a-f]+): no translated function there$/\2/p' "$OUT/run.txt" | sed -E 's/^0x0*/0x/')
  if [ $rc -ne 3 ] || [ -z "$NEXT" ]; then echo "stopped: rc=$rc"; exit 0; fi
  echo "$NEXT" >> build/translate-all/extra_boot.txt
  tools/x87sem/glue/boot.sh --one "$NEXT"
  [ -f build/x87sem/lift/boot_${NEXT#0x}.sa2v.host.o ] || { echo "could not translate $NEXT"; exit 1; }
done
