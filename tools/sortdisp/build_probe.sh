#!/bin/bash
# sortdisp copy of tools/collresp2/build_probe.sh (+ EXTRA_OBJ= prebuilt objects: tools/sortdisp/diff.sh's tsx_470d20.o / vsx_470d20.o).
# sources, e.g. runtime/native/sa2v_collresp2.c; OUT= required). Phase 5 census: link a private copy of the collision harness with tools/census5/census_probe.c (host only).
# Reads the already-built objects of the main repo's build/coll-host (work/fps-helpers-20261028/collision/build_coll.sh)
# without changing them; output: $OUT/prof_glue (default: the census scratch dir). Same link as that folder's build_stats.sh.
set -e
REPO="/Users/jamal/Sonic Adventure 2 PS Vita"; HERE="$(cd "$(dirname "$0")" && pwd)"
OUT=${OUT:?set OUT}; mkdir -p "$OUT"
cd "$REPO"
O=build/coll-host; L=build/link-all-host; G=tools/x87sem/glue
INC=$(find runtime -type d -not -path '*/build*' -not -path '*/tests*' | sed 's/^/-I/' | tr '\n' ' ')
FLAGS="-O1 -w -include build/x87sem/offsets_host.h -Ibuild/x87sem -I$G $INC"
MK_REV=${MK_REV:-5dac106}   # runtime/Makefile as of the 06:41 harness build (later Makefiles list newer files)
RT_SRCS=$(git show $MK_REV:runtime/Makefile | python3 -I -c '
import re, sys
mk = sys.stdin.read().replace("\\\n", " ")
out = []
for var in ("SRCS", "HOSTP", "NATIVE"):
    for m in re.finditer(r"^" + var + r"\s*[:+]=\s*(.*)$", mk, flags=re.M):
        out += ["runtime/" + f for f in m.group(1).split("#")[0].split() if f.endswith(".c")]
print(" ".join(out))
')
STATIC="$G/sa2v_glue.c research/OpenSA2/tools/s8/f80_shims_double.c tools/x87sem/runtime/sa2v_x87_rt.c tools/x87sem/difftest/rt_mem.c tools/x87sem/runtime/sa2v_f80_soft.c"
RTO=""; for S in $RT_SRCS $STATIC; do B=$O/rt/$(echo $S | tr '/' '_').o; [ -f "$B" ] || { echo "missing $B"; exit 1; }; RTO="$RTO $B"; done
WRAPS="bst:434160 bst:4436a0 bst:426760 chs:43d630 chs:459100 chs:43d8e0 chs:672760 chs:676b70 tcd:44c350 skm:44e9c0 skm:43d310 skm:43d240 skm:440ad0 sup:717840 sup:720090 sup:71e300 sup:460260 sup:442cf0 sup:443530 fsk:441ba0 fld:4728b0 fld:43a780 tsx:780310 tsx:4eef90 tsx:47cd60 tsx:4f04b0 tsx:4f0bc0 tsx:487f60 tsx:486190 tsx:485620 tsx:48be80 tsx:48b9f0 tsx:497560 tsx:483170 tsx:47f020"
WO=""; for w in $WRAPS; do WO="$WO $O/${w%%:*}_${w##*:}.o"; done
MODS="sa2v_bootstage sa2v_options sa2v_charsel sa2v_skins sa2v_mods sa2v_menu sa2v_skinmenu sa2v_super sa2v_frameskip sa2v_fastload sa2v_objnat sa2v_camnat sa2v_setnat sa2v_collnat"
MO=""; for m in $MODS; do MO="$MO $O/$m.o"; done
RN="47ec50 ${EXTRA_TSX:-}"; TX=""
for v in $RN; do python3 -I -c 'import sys; v=sys.argv[3].encode(); d=open(sys.argv[1],"rb").read(); a,b=b"\0_sub_"+v+b"\0",b"\0_tsx_"+v+b"\0"; assert d.count(a)==1, v; open(sys.argv[2],"wb").write(d.replace(a,b))' build/x87sem/lift/boot_$v.sa2v.host.o "$OUT/tsx_$v.o" $v; TX="$TX $OUT/tsx_$v.o"; done
clang $FLAGS -Wall -c -o "$OUT/census_probe.o" "$HERE/${PROBE:-fwd_probe.c}"
EX=""; for e in ${EXTRA_SRC:-}; do clang -I"$HERE/../../runtime/native" $FLAGS -O2 -Wall -Wno-unused-function -c -o "$OUT/$(basename $e .c).o" "$e"; EX="$EX $OUT/$(basename $e .c).o"; done
clang -o "$OUT/prof_glue" "$OUT/census_probe.o" $EX ${EXTRA_OBJ:-} $TX $RTO $O/prof_glue.o $O/sa2v_prof.o $MO $WO $L/table.o $(tools/x87sem/glue/host_tsx.sh $O/tsx) $L/libsa2v_lifted.a
echo "built $OUT/prof_glue"
