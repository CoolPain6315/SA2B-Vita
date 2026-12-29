#!/bin/bash
# Whole-program translation: translate every known function of the game (host objects), in parallel, then follow
# the direct callees the translated modules declare until nothing new appears.
# Known functions = the function map (Ghidra, ~54 % of .text) + functions found by the boot loop + extra seeds.
# Each function goes through boot.sh --one (lift with Remill, fix_module, pipeline host; IR kept as .ll.gz).
# Usage: tools/x87sem/glue/translate_all.sh OUTDIR [JOBS]      (resumable: finished objects are skipped)
set -e
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"; cd "$ROOT"
OUT=$1; JOBS=${2:-4}
mkdir -p "$OUT"
MAP=research/OpenSA2/private/map-run-seedfinal/private/generated/function-map.json
LIFT=build/x87sem/lift
norm() { sed -E 's/^0x0*/0x/' | tr 'A-F' 'a-f'; }
python3 -I -c "import json; print('\n'.join(f['address'] for f in json.load(open('$MAP'))['functions']))" | norm > "$OUT/seed.txt"
cat build/glue-boot-02/functions.txt build/sa2v-vita/functions.txt "$OUT"/extra_*.txt 2>/dev/null | norm >> "$OUT/seed.txt" || true
sort -u "$OUT/seed.txt" > "$OUT/all.txt"
pass=0
while :; do
  pass=$((pass + 1))
  TODO=$(while read VA; do [ -f $LIFT/boot_${VA#0x}.sa2v.host.o ] || echo $VA; done < "$OUT/all.txt")
  n=$(echo "$TODO" | grep -c . || true)
  echo "pass $pass: $(wc -l < "$OUT/all.txt") known, $n to translate"
  [ "$n" -eq 0 ] && break
  echo "$TODO" | xargs -P"$JOBS" -n1 tools/x87sem/glue/boot.sh --one 2>/dev/null || true
  # functions that could not be translated (lift failed, outside .text, ...) are recorded and not retried
  for VA in $TODO; do [ -f $LIFT/boot_${VA#0x}.sa2v.host.o ] || echo $VA; done >> "$OUT/failed.txt"
  # new direct callees declared by the translated objects
  find $LIFT -name 'boot_*.sa2v.host.o' | xargs nm -u 2>/dev/null | sed -n 's/^ *_\{0,1\}sub_\([0-9a-f]*\)$/0x\1/p' | sort -u > "$OUT/callees.txt"
  sort -u "$OUT/all.txt" "$OUT/callees.txt" | grep -vxFf <(sort -u "$OUT/failed.txt") > "$OUT/all.new" || true
  if cmp -s <(sort -u "$OUT/all.txt") "$OUT/all.new"; then break; fi
  mv "$OUT/all.new" "$OUT/all.txt"
done
echo "done: $(find $LIFT -name 'boot_*.sa2v.host.o' | wc -l) objects, $(sort -u "$OUT/failed.txt" 2>/dev/null | wc -l) failed"
