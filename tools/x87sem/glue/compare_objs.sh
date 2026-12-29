#!/bin/bash
# SLOW on 27k objects (999 s, 2026-10-27): ~6 process spawns per object. Next time batch: one nm over 2,000 objects at once,
# split its "file:" headers; cmp only size-equal pairs (perf/OVER_5_MIN.md).
# Compare a rebuilt Vita object set against the deployed one (build/sa2v-vita/obj), keep base copies of ONLY the
# objects that change, and check that every changed object defines and references the same symbols (link-safe).
#   tools/x87sem/glue/compare_objs.sh NEWDIR OUTDIR
# Writes OUTDIR/{changed,identical,missing}.txt (VAs), OUTDIR/base_objs/ (deployed copies of the changed objects),
# OUTDIR/ab_objs/ (the new ones) and OUTDIR/symcheck.txt (one line per changed object: OK or the differing symbols).
# Byte-identical new objects are deleted from NEWDIR (disk), the changed ones are moved into ab_objs.
set -e
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"; cd "$ROOT"
NEW=${1:?newdir}; OUT=${2:?outdir}; OBJ=build/sa2v-vita/obj
NM=/usr/local/vitasdk/bin/arm-vita-eabi-nm
mkdir -p "$OUT/base_objs" "$OUT/ab_objs"
: > "$OUT/changed.txt"; : > "$OUT/identical.txt"; : > "$OUT/missing.txt"
for N in "$NEW"/sub_*.o; do
  B=$OBJ/$(basename "$N"); VA=$(basename "$N" .o); VA=${VA#sub_}
  if [ ! -f "$B" ]; then echo "$VA" >> "$OUT/missing.txt"
  elif cmp -s "$N" "$B"; then echo "$VA" >> "$OUT/identical.txt"; rm -f "$N"
  else echo "$VA" >> "$OUT/changed.txt"; cp -p "$B" "$OUT/base_objs/"; mv "$N" "$OUT/ab_objs/"; fi
done
# symbol sets: defined (T/t/D/B...) and undefined (U) must match per object
: > "$OUT/symcheck.txt"
while read -r VA; do
  A=$($NM "$OUT/base_objs/sub_$VA.o" | awk '{print $NF, $(NF-1)}' | sort | md5 -q)
  C=$($NM "$OUT/ab_objs/sub_$VA.o" | awk '{print $NF, $(NF-1)}' | sort | md5 -q)
  if [ "$A" = "$C" ]; then echo "$VA OK" >> "$OUT/symcheck.txt"
  else echo "$VA DIFF: $(diff <($NM "$OUT/base_objs/sub_$VA.o" | awk '{print $NF, $(NF-1)}' | sort) <($NM "$OUT/ab_objs/sub_$VA.o" | awk '{print $NF, $(NF-1)}' | sort) | grep '^[<>]' | tr '\n' ' ')" >> "$OUT/symcheck.txt"; fi
done < "$OUT/changed.txt"
echo "changed $(wc -l < "$OUT/changed.txt") identical $(wc -l < "$OUT/identical.txt") missing $(wc -l < "$OUT/missing.txt"); symbol diffs: $(grep -c DIFF "$OUT/symcheck.txt" || true)"
