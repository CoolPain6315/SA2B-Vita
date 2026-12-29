#!/bin/bash
# Host harness for coll_job (branch colljob, 2026-11-15; tools/dljob/build_host.sh's recipe): the boot_stage binary (runtime objects
# shared with build/bootstage/rt) plus runtime/native/sa2v_collnat.c / sa2v_collresp.c / sa2v_colljob.c (the translated bodies of
# 0x486190 / 0x485620 renamed tsx_*, same-length Mach-O patch) and tools/colljob/census.c, which wraps the object pass 0x46F8C0 and
# the display passes 0x4704B0 / 0x470840 (the lifted objects renamed cjx_*) with the coll_job joins and the per-tick memory hash.
# Output build/colljob/cj_glue. Run: tools/colljob/run.sh.
set -e
cd "$(dirname "$0")/../.."
L=build/link-all-host; O=build/colljob; B=build/bootstage; G=tools/x87sem/glue; mkdir -p $O $B/rt build/jobtwin/c
python3 -I - <<'PY'
for va, pre, out in (("434160", "bst", "bootstage"), ("4436a0", "bst", "bootstage"), ("426760", "bst", "bootstage"),
                     ("46f8c0", "cjx", "colljob"), ("4704b0", "cjx", "colljob"), ("470840", "cjx", "colljob"),
                     ("48be80", "cjx", "colljob"), ("44dc80", "cjx", "colljob"),
                     ("486190", "tsx", "colljob"), ("485620", "tsx", "colljob"),
                     ("480c50", "tsx", "colljob"), ("47ffc0", "tsx", "colljob"), ("47f920", "tsx", "colljob"), ("483450", "tsx", "colljob"), ("484460", "tsx", "colljob"),
                     ("4974f0", "scx", "colljob"), ("497560", "scx", "colljob"), ("48b610", "scx", "colljob"), ("48bdf0", "scx", "colljob")):   # sensor_cache writer hooks (sa2v_sensorc.c)
    d = open("build/x87sem/lift/boot_%s.sa2v.host.o" % va, "rb").read()
    a, b = b"\0_sub_%s\0" % va.encode(), b"\0_%s_%s\0" % (pre.encode(), va.encode())
    assert d.count(a) == 1, (va, d.count(a))
    open("build/%s/%s_%s.o" % (out, pre, va), "wb").write(d.replace(a, b))
PY
INC=$(find runtime -type d -not -path '*/build*' -not -path '*/tests*' | sed 's/^/-I/' | tr '\n' ' ')
FLAGS="-O1 -w -include build/x87sem/offsets_host.h -Ibuild/x87sem -I$G $INC"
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
STATIC="$G/sa2v_glue.c research/OpenSA2/tools/s8/f80_shims_double.c tools/x87sem/runtime/sa2v_x87_rt.c tools/x87sem/difftest/rt_mem.c tools/x87sem/runtime/sa2v_f80_soft.c"
NEWH=$(ls -t $(find runtime $G tools/x87sem/runtime -name '*.h' -not -path '*/tests/*') build/x87sem/offsets_host.h | head -1)
for S in $RT_SRCS $STATIC; do Bo=$B/rt/$(echo $S | tr '/' '_').o; [ -f $Bo ] && [ $Bo -nt $S ] && [ $Bo -nt "$NEWH" ] || echo "$S $Bo"; done | \
  xargs -P4 -n2 sh -c 'clang '"$FLAGS"' -fno-omit-frame-pointer -c -o "$1" "$0"'
RTO=""; for S in $RT_SRCS $STATIC; do RTO="$RTO $B/rt/$(echo $S | tr '/' '_').o"; done
echo $RTO > $O/rto.txt   # tools/colljob/reach.sh links the same runtime objects
for f in collnat collresp collresp2 colljob jobtwin sensorc; do clang $FLAGS -fno-omit-frame-pointer -c -o $O/sa2v_$f.o runtime/native/sa2v_$f.c & done
clang $FLAGS -fno-omit-frame-pointer -c -o $O/census.o tools/colljob/census.c &
clang $FLAGS -c -o $O/wssky_stub.o tools/profile/host_wssky_stub.c &
clang $FLAGS -c -o $O/sa2v_bootstage.o runtime/native/sa2v_bootstage.c &
clang $FLAGS -DPROF_BOOTSTAGE_PAD -c -o $O/prof_glue.o tools/profile/prof_glue.c &
clang -O1 -w -c -o $O/sa2v_prof.o tools/profile/sa2v_prof.c &
for j in $(jobs -p); do wait $j || { echo 'compile failed' >&2; exit 1; }; done
clang $FLAGS -c -o $O/stubs.o tools/partjob/stubs.c; clang $FLAGS -c -o $O/stubs_pipe.o tools/colljob/stubs_pipe.c; U="$O/stubs.o $O/stubs_pipe.o"
# weak references to code the harness does not link (pt5-native menus / movie subtitles / relax / wq mirror / r24 diagnostics): stay NULL
for w in sa2v_charsel_cw_main_is_open sa2v_charsel_cw_main_sel_dir sa2v_charsel_cw_main_sel_pick sa2v_mainmenu_row_is_cw sa2v_moviesub_frame sa2v_r24_dump sa2v_relax_shadow_res sa2v_relax_shadow_res_n sa2v_skinmenu_drawing sa2v_skinmenu_msg sa2v_wq_mir_checks sa2v_wq_mir_mism; do U="$U -Wl,-U,_$w"; done
# the job-safe twins of the item responses (tools/jobtwin/gen.sh, incremental; ~20 s the first time)
bash tools/jobtwin/gen.sh host build/jobtwin/host tools/colljob/twinset.txt
mkdir -p $O/twin; rm -f $O/twin/*.o; for f in $(cat tools/colljob/twinset.txt); do ln -sf "$PWD/build/jobtwin/host/t_$f.sa2v.host.o" $O/twin/t_$f.o; done
clang -O1 -w -c -o $O/twin/cjta_stubs.o build/jobtwin/host/cjta_stubs.c
# the C job copy of the collresp2 handler natives (tools/jobtwin/ctwin.py; one copy, host env SA2V_CJ_FAST=0 aborts every job to inline)
mkdir -p build/jobtwin/c
python3 -I tools/jobtwin/ctwin.py runtime/native/sa2v_collresp2.c build/jobtwin/c/sa2v_collresp2_cjf.c "480c50 47ffc0 47f920 483450 484460" "426cc0 4273b0 427470 4274e0 4275b0 427680" > /dev/null
clang $FLAGS -c -o $O/twin/sa2v_collresp2_cjf.o build/jobtwin/c/sa2v_collresp2_cjf.c
clang -o $O/cj_glue $U $RTO $O/sa2v_collnat.o $O/sa2v_collresp.o $O/sa2v_collresp2.o $O/sa2v_colljob.o $O/sa2v_jobtwin.o $O/sa2v_sensorc.o $O/twin/*.o $O/census.o $O/prof_glue.o $O/sa2v_prof.o $O/sa2v_bootstage.o $O/wssky_stub.o \
  $B/bst_434160.o $B/bst_4436a0.o $B/bst_426760.o $O/cjx_*.o $O/tsx_*.o $O/scx_*.o \
  $(tools/x87sem/glue/host_tsx.sh $O/tsx) $L/table.o $L/libsa2v_lifted.a
echo "built $O/cj_glue"
