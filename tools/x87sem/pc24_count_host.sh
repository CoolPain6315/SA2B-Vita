#!/bin/bash
# Host harness with a dynamic census of PC24 roundings (tools/x87sem/runtime/sa2v_pc24_count.c): the functions of
# LIST are rebuilt for the host with SA2V_PC24_CHECK=count (default pipeline options otherwise) into OUT/objs and
# linked in front of build/link-all-host/libsa2v_lifted.a into OUT/prof_glue, the same link as
# tools/profile/build_mods.sh (whose runtime, mod and wrap objects in build/mods-host are reused: build that first).
# Usage: tools/x87sem/pc24_count_host.sh LIST.txt [OUT=build/pc24fast/host_count] [JOBS=4]
# Run:   SA2V_MODS_W=OUT/w SA2V_PC24_COUNT_OUT=OUT/count.txt tools/profile/run_mods.sh LOG 13 FRAMES
set -e
cd "$(dirname "$0")/../.."
LIST=${1:?list of VAs}; OUT=${2:-build/pc24fast/host_count}; JOBS=${3:-4}
M=build/mods-host; L=build/link-all-host; G=tools/x87sem/glue
mkdir -p $OUT/objs $OUT/ir $OUT/rt
if [ "$1" = --batch ]; then   # internal: one batch of IR files -> $OUT/objs
  OUT=$2; shift 2; W=$(mktemp -d)
  SA2V_OBJ_CACHE=off SA2V_PC24_CHECK=count python3 -I tools/x87sem/pipeline_batch.py host $W "$@" || true
  for O in $W/boot_*.o; do [ -f "$O" ] && mv "$O" $OUT/objs/; done
  rm -rf $W; exit 0
fi
# 1. objects (only the missing ones; delete OUT/objs to rebuild)
for VA in $(sort -u $LIST); do X=${VA#0x}; [ -f $OUT/objs/boot_$X.o ] && continue
  G2=build/x87sem/lift/boot_$X.sa2v.ll.gz; [ -f $G2 ] || G2=build/x87sem/lift/boot_$(printf '%08x' $((16#$X))).sa2v.ll.gz
  [ -f $G2 ] || { echo "no IR for $X" >&2; continue; }
  [ -f $OUT/ir/boot_$X.sa2v.ll ] || gunzip -c $G2 > $OUT/ir/boot_$X.sa2v.ll; echo $OUT/ir/boot_$X.sa2v.ll
done | xargs -P$JOBS -n20 "$0" --batch $OUT
rm -rf $OUT/ir
echo "objects: $(ls $OUT/objs | wc -l | tr -d ' ')"
# 2. runtime pieces with counters
INC=$(find runtime -type d -not -path '*/build*' -not -path '*/tests*' | sed 's/^/-I/' | tr '\n' ' ')
FLAGS="-O1 -w -include build/x87sem/offsets_host.h -Ibuild/x87sem -I$G $INC"
clang $FLAGS -DSA2V_PC24_COUNT -c -o $OUT/rt/f80_soft.o tools/x87sem/runtime/sa2v_f80_soft.c
clang $FLAGS -DSA2V_PC24_COUNT -c -o $OUT/rt/x87_rt.o tools/x87sem/runtime/sa2v_x87_rt.c
clang $FLAGS -c -o $OUT/rt/pc24_count.o tools/x87sem/runtime/sa2v_pc24_count.c
# 3. link: build_mods.sh's object list, the two counted runtime files swapped, counted translated objects first
RT_SRCS=$(python3 -I - <<'PY'
import re
mk = open("runtime/Makefile").read().replace("\\\n", " ")
out = []
for var in ("SRCS", "HOSTP", "NATIVE"):
    for m in re.finditer(r"^" + var + r"\s*[:+]=\s*(.*)$", mk, flags=re.M):
        out += ["runtime/" + f for f in m.group(1).split("#")[0].split() if f.endswith(".c")]
print(" ".join(out))
PY
)
STATIC="$G/sa2v_glue.c research/OpenSA2/tools/s8/f80_shims_double.c tools/x87sem/difftest/rt_mem.c"
RTO=""; for S in $RT_SRCS $STATIC; do RTO="$RTO $M/rt/$(echo $S | tr '/' '_').o"; done
WRAPS="bst:434160 bst:4436a0 bst:426760 chs:43d630 chs:459100 chs:43d8e0 chs:672760 chs:676b70 tcd:44c350 skm:44e9c0 skm:43d310 skm:43d240 skm:440ad0 sup:717840 sup:720090 sup:71e300 sup:460260 sup:442cf0 sup:443530 fsk:441ba0 fld:4728b0 fld:43a780"
MODS="sa2v_bootstage sa2v_options sa2v_charsel sa2v_skins sa2v_mods sa2v_menu sa2v_skinmenu sa2v_super sa2v_frameskip sa2v_fastload"
WO=""; for w in $WRAPS; do WO="$WO $M/${w%%:*}_${w##*:}.o"; done
MO=""; for m in $MODS; do MO="$MO $M/$m.o"; done
# functions the harness defines natively (runtime natives, mod hooks, wraps) keep their native definition
nm -g $RTO $MO $WO 2>/dev/null | grep -oE " T _sub_[0-9a-f]+$" | sed 's/.* T _sub_//' | sort -u > $OUT/native.txt
CO=""; for O in $OUT/objs/boot_*.o; do X=$(basename $O .o); X=${X#boot_}; grep -qx "$X" $OUT/native.txt || CO="$CO $O"; done
echo "counted objects linked: $(echo $CO | wc -w | tr -d ' ') (native on the host: $(wc -l < $OUT/native.txt | tr -d ' '))"
clang -o $OUT/prof_glue $RTO $OUT/rt/f80_soft.o $OUT/rt/x87_rt.o $OUT/rt/pc24_count.o $M/prof_glue.o $M/sa2v_prof.o $MO $WO \
  $CO $L/table.o $(tools/x87sem/glue/host_tsx.sh $OUT/tsx) $L/libsa2v_lifted.a
echo "built $OUT/prof_glue"
