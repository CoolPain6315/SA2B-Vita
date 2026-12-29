#!/bin/bash
# Rebuild a long list of translated Vita functions into a separate object directory, in chunks that each stay
# under the five-minute rule, with the deployed lean translator options plus whatever extra SA2V_* variables the
# caller exports (e.g. SA2V_FLAGS_DF=benign SA2V_PC24_CHECK=fast). Resumable: build_batch.sh only builds objects
# missing from OUTDIR, so re-running the same command continues where it stopped.
#   tools/x87sem/glue/rebuild_chunked.sh LIST.txt OUTDIR [CHUNK=1000] [JOBS=4] [LABEL=wholeprog]
# Stops (exit 3) when free disk drops below 1 GB before a chunk. Every chunk is wrapped in tools/timed (incr-build).
# Afterwards compare OUTDIR against build/sa2v-vita/obj with tools/x87sem/glue/compare_objs.sh.
set -e
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"; cd "$ROOT"
LIST=${1:?list}; OUT=${2:?outdir}; CHUNK=${3:-1000}; JOBS=${4:-4}; LABEL=${5:-wholeprog}
export SA2V_OBJ_CACHE=${SA2V_OBJ_CACHE:-off} SA2V_LEAN_RET=${SA2V_LEAN_RET:-1} SA2V_SEG0=${SA2V_SEG0:-1}
export SA2V_CUR_FN=${SA2V_CUR_FN:-entry} SA2V_COLD_LIST=${SA2V_COLD_LIST:-build/mem/cold_all.txt}
export SA2V_COLD_MODE=${SA2V_COLD_MODE:-drop} SA2V_PC24_CHECK=${SA2V_PC24_CHECK:-rng}
export SA2V_OBJ_DIR=$OUT
mkdir -p "$OUT/chunks"
# only the functions whose object is still missing (resume)
python3 -I - "$LIST" "$OUT" "$CHUNK" <<'PY'
import os, sys
lst, out, chunk = sys.argv[1], sys.argv[2], int(sys.argv[3])
vas = sorted({int(v, 16) for v in open(lst).read().split()})
todo = [v for v in vas if not os.path.exists(f"{out}/sub_{v:x}.o")]
for f in os.listdir(f"{out}/chunks"): os.remove(f"{out}/chunks/{f}")
for i in range(0, len(todo), chunk):
    open(f"{out}/chunks/c{i // chunk:03d}.txt", "w").write("".join(f"0x{v:x}\n" for v in todo[i:i + chunk]))
print(f"{len(vas)} listed, {len(todo)} to build, {(len(todo) + chunk - 1) // chunk} chunks of {chunk}")
PY
for C in "$OUT"/chunks/c*.txt; do
  FREE_KB=$(df -k . | awk 'NR==2{print $4}')
  if [ "$FREE_KB" -lt 1048576 ]; then echo "STOP: free disk ${FREE_KB} KB < 1 GB before $C" >&2; exit 3; fi
  N=$(wc -l < "$C" | tr -d ' ')
  tools/timed incr-build "$LABEL: chunk $(basename "$C" .txt) ($N functions, $JOBS jobs; FLAGS_DF=${SA2V_FLAGS_DF:-off} PC24=$SA2V_PC24_CHECK)" -- \
    tools/x87sem/glue/build_batch.sh vita "$C" "$JOBS" 20
done
echo "done: $(ls "$OUT" | grep -c '^sub_') objects in $OUT"
