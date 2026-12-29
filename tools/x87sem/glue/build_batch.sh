#!/bin/bash
# Rebuild translated functions from their kept IR (build/x87sem/lift/boot_X.sa2v.ll.gz) with the batch pipeline
# (tools/x87sem/pipeline_batch.py: ~3x faster than pipeline.sh per function). Only functions whose object is
# missing are built (delete objects to force a rebuild).
# Content-hash cache (build/obj-cache, see pipeline_batch.py): a function whose input IR and passes are unchanged is
# restored from the cache instead of rebuilt. After editing a pass run with SA2V_REFRESH=1 to re-check every object of
# the list (changed ones are rebuilt, unchanged ones come from the cache and are not rewritten); without it only
# missing objects are built. SA2V_OBJ_CACHE=off disables the cache, SA2V_OBJ_DIR=DIR writes the vita objects elsewhere.
# Usage: tools/x87sem/glue/build_batch.sh host|vita LIST.txt [JOBS=8] [BATCH=20]
#   host -> build/x87sem/lift/boot_X.sa2v.host.o     vita -> build/sa2v-vita/obj/sub_X.o
set -e
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"; cd "$ROOT"
export VOBJ=${SA2V_OBJ_DIR:-build/sa2v-vita/obj}   # test builds can write elsewhere
T=$1; LIST=$2; JOBS=${3:-8}; BATCH=${4:-20}   # 8 jobs (4 cores x 2 hyperthreads): measured 17 % faster than 4
if [ "$1" = "--batch" ]; then   # internal: one batch of VAs
  T=$2; shift 2; W=$(mktemp -d); OUTW=$W/out; INS=""
  for VA in "$@"; do X=${VA#0x}; G=build/x87sem/lift/boot_$X.sa2v.ll.gz
    [ -f $G ] || G=build/x87sem/lift/boot_$(printf '%08x' $((16#$X))).sa2v.ll.gz
    [ -f $G ] && { gunzip -c $G > $W/boot_$X.sa2v.ll; INS="$INS $W/boot_$X.sa2v.ll"; }
  done
  [ -n "$INS" ] && python3 -I tools/x87sem/pipeline_batch.py $T $OUTW $INS
  for O in $OUTW/boot_*.o; do [ -f "$O" ] || continue; X=$(basename $O .o); X=${X#boot_}
    if [ $T = host ]; then D=build/x87sem/lift/boot_$X.sa2v.host.o; else D=$VOBJ/sub_$X.o; fi
    if [ -f $D ] && cmp -s $O $D; then rm -f $O; else mv $O $D; fi   # unchanged object: keep its mtime (link caches key on it)
  done
  rm -rf $W; exit 0
fi
mkdir -p "$VOBJ"
python3 -I - "$T" "$LIST" <<'PY' | xargs -P"$JOBS" -n"$BATCH" "$0" --batch "$T"
import os, sys
t, lst = sys.argv[1], sys.argv[2]
todo = []
for x in sorted({int(v, 16) for v in open(lst).read().split()}):
    o = f"build/x87sem/lift/boot_{x:x}.sa2v.host.o" if t == "host" else os.environ["VOBJ"] + f"/sub_{x:x}.o"
    if os.environ.get("SA2V_REFRESH") == "1" or not os.path.exists(o): todo.append(x)
for x in todo: print(hex(x))   # VA order (measured: biggest-first order was 25-40 % slower on a 319-function sample)
PY
