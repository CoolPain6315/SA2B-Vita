#!/bin/bash
# Vita-driven translation loop (like tools/x87sem/glue/boot.sh, but each round runs on the Vita):
# translate -> link -> upload -> run -> read the trap; "no translated function there" adds that address (and the
# callee stubs of the table) to build/sa2v-vita/functions.txt. Usage: discover.sh GFX SECONDS MAXROUNDS OUTDIR
cd "$(dirname "$0")/../.."
GFX=${1:-null}; SEC=${2:-30}; MAX=${3:-10}; OUT=${4:-evidence/sa2v-vita-01/discover}; mkdir -p "$OUT"
for r in $(seq 1 $MAX); do
  tools/x87sem/glue/vita_build.sh -j 2 build/sa2v-vita/functions.txt | tail -1
  poc/sa2v-vita/deploy.sh >/dev/null 2>&1
  poc/sa2v-vita/run.sh $GFX $SEC $OUT/round$r 0 >/dev/null 2>&1
  L=$OUT/round$r/log.txt
  T=$(grep -a "TRAP" $L | head -1); echo "round $r: $(grep -a 'STOP' $L | head -1 | cut -c1-110) | $T"
  NEXT=$(echo "$T" | sed -nE 's/.*(call|jump) to (0x[0-9a-f]+): no translated function there.*/\2/p')
  [ -z "$NEXT" ] && break
  echo "$NEXT" >> build/sa2v-vita/functions.txt
  sed -n 's/.*sa2v_glue_fatal("call to \(0x[0-9a-f]*\): no translated.*/\1/p' build/sa2v-vita/table.c >> build/sa2v-vita/functions.txt
done
