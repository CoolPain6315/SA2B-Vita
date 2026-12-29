#!/bin/bash
# One Vita iteration on the reached set: link (link_all vita build/link-vita-min with the seed), build the app,
# upload (app quit first), run. On "no translated function" the address is added to the seed and translated, so the
# next iteration has it. Usage: poc/sa2v-vita/iterate.sh GFX SECONDS OUTDIR   (SA2V_AUDIO passes through)
cd "$(dirname "$0")/../.."
export VITASDK=/usr/local/vitasdk PATH=/usr/local/vitasdk/bin:$PATH
SEED=build/translate-all/seed_vita.txt; GFX=${1:-null}; SEC=${2:-40}; OUT=${3:-evidence/sa2v-vita-02/iter}
sort -u $SEED -o $SEED
SA2V_TABLE_SEED=$SEED tools/x87sem/glue/link_all.sh vita build/link-vita-min > build/sa2v-vita/link_min.log 2>&1 || { tail -3 build/sa2v-vita/link_min.log; exit 1; }
cmake -S poc/sa2v-vita -B build/sa2v-vita/cmake -DSA2V_PAD=1 -DSA2V_LINK_DIR=build/link-vita-min >/dev/null
make -C build/sa2v-vita/cmake -j3 > build/sa2v-vita/make.log 2>&1 || { grep -E "error|undefined" build/sa2v-vita/make.log | head -5; exit 1; }
python3 tools/vita.py quit SAVP00011 >/dev/null 2>&1; sleep 2
for t in 1 2 3 4; do python3 tools/vita.py put build/sa2v-vita/cmake/eboot.bin ux0:/app/SAVP00011/eboot.bin | grep -q ": ok" && break; sleep $((t * 15)); done
poc/sa2v-vita/run.sh $GFX $SEC $OUT 0 > /dev/null 2>&1
grep -E "TRAP|EXIT|STOP|WATCHDOG|FATAL" $OUT/log.txt | head -4
V=$(sed -nE 's/.*TRAP  glue: (call|jump|guest call) to (0x[0-9a-f]+): no translated function there.*/\2/p' $OUT/log.txt | head -1 | sed -E 's/^0x0*/0x/')
if [ "$V" = 0x ] || [ "$V" = 0x0 ]; then echo "call to address 0: a real bug, not a missing function"; V=""; fi
if [ -n "$V" ]; then
  echo "$V" >> $SEED
  [ -f build/x87sem/lift/boot_${V#0x}.sa2v.ll.gz ] || tools/x87sem/glue/boot.sh --one $V
  tools/x87sem/glue/build_batch.sh vita <(echo $V) 1 1
  echo "added $V to the seed"
fi
