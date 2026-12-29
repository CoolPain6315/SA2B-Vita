#!/bin/bash
# Host harness for the ne_41c9b0 native (runtime/native/sa2v_41c9b0.c, branch p2-41c9b0, 2026-12-10): tools/crinat/build_host.sh's recipe
# (CE route glue, runtime objects as in the game) plus sa2v_41c9b0.c, the renamed translated body tsx_41c9b0 and its verify copy vsx_41c9b0
# (callees renamed v41_X). Run: tools/n41c9b0/run.sh TAG [FRAMES] [STAGE] [ENV=VAL ...] (SA2V_NE_41C9B0=0|1|2).
# Input: the CE route (SA2V_ROUTE=3, tools/regress/route_host.c spliced into prof_glue like tools/regress/build_ce_route_host.sh). Output build/n41/host/n41_glue.
set -e
cd "$(dirname "$0")/../.."
L=build/link-all-host; O=build/n41/host; B=build/n41/host; G=tools/x87sem/glue; mkdir -p $O $B/rt $B/rtp
if [ -z "$(ls $B/rt | head -1)" ]; then cp -Rp build/native/rt/. $B/rt/; fi
cp -p build/native/bst_*.o build/native/nex_*.o build/native/pdx_*.o $B/   # the native harness's objects (read-only source, copied)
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
NEWH=$(ls -t $(find runtime $G tools/x87sem/runtime \( -name '*.h' -o -name '*.inc' \) -not -path '*/tests/*') build/x87sem/offsets_host.h | head -1)
for S in $RT_SRCS $STATIC; do Bo=$B/rt/$(echo $S | tr '/' '_').o; [ -f $Bo ] && [ $Bo -nt $S ] && [ $Bo -nt "$NEWH" ] || echo "$S $Bo"; done | \
  xargs -P4 -n2 sh -c 'clang '"$FLAGS"' -fno-omit-frame-pointer -c -o "$1" "$0"'
# wrapped objects: object pass, display passes (lifted boot objects), the callee closure, the car main inside the logic4 runtime object
RTO=""; for S in $RT_SRCS $STATIC; do RTO="$RTO $B/rt/$(echo $S | tr '/' '_').o"; done
python3 -I - build/x87sem/lift $O <<'PY'
import sys
L, O = sys.argv[1], sys.argv[2]
d = open("%s/boot_41c9b0.sa2v.host.o" % L, "rb").read()
def ren(e, a, b):
    a, b = a.encode(), b.encode(); assert len(a) == len(b) and e.count(b"\0" + a + b"\0") == 1, a
    return e.replace(b"\0" + a + b"\0", b"\0" + b + b"\0")
open("%s/tsx_41c9b0.o" % O, "wb").write(ren(d, "_sub_41c9b0", "_tsx_41c9b0"))
v = ren(d, "_sub_41c9b0", "_vsx_41c9b0")
for c in "41c8a0 421030 41bc60 41be30 422590 4225d0 41c070 421240 7a7e65 7a4b64 7ab860 7a613f 7a5974 4210a0 70a520 423920".split():
    v = ren(v, "_sub_" + c, "_v41_" + c)
open("%s/vsx_41c9b0.o" % O, "wb").write(v)
PY
clang $FLAGS -c -o $O/wssky_stub.o tools/profile/host_wssky_stub.c &
clang $FLAGS -O2 -ffp-contract=off -Iruntime/native -c -o $O/sa2v_41c9b0.o runtime/native/sa2v_41c9b0.c &
clang $FLAGS -c -o $O/sa2v_bootstage.o runtime/native/sa2v_bootstage.c &
clang $FLAGS -c -o $O/host_stubs.o tools/gunsparks/host_stubs.c &
clang $FLAGS -c -o $O/ne_host.o tools/native/ne_host.c &
clang $FLAGS -Wall -Wextra -Wno-unused-parameter -ffp-contract=off -c -o $O/sa2v_ne.o runtime/native/sa2v_ne.c &
clang $FLAGS -Wall -Wextra -Wno-unused-parameter -ffp-contract=off -c -o $O/sa2v_ne_obj.o runtime/native/sa2v_ne_obj.c &
clang $FLAGS -Wall -Wextra -Wno-unused-parameter -ffp-contract=off -O1 -Iruntime/native -c -o $O/sa2v_ne_cam.o runtime/native/sa2v_ne_cam.c &
clang $FLAGS -Wall -Wextra -Wno-unused-parameter -ffp-contract=off -DSA2V_NE_CLIP_STUB -c -o $O/sa2v_ne_clip.o runtime/native/sa2v_ne_clip.c &
clang -O1 -w -c -o $O/sa2v_prof.o tools/profile/sa2v_prof.c &
# route glue (tools/regress/build_ce_route_host.sh)
R=build/regress; mkdir -p $R
sed -n '/ROUTE-LOGIC-BEGIN/,/ROUTE-LOGIC-END/p' poc/sa2v-vita/src/main.c > $R/route_logic.inc
cp tools/regress/route_host.c $R/route_host.c
awk '/^int main\(int argc/ { print "#include \"route_host.c\"" } { print } /if \(getenv\("SA2V_GP_INPUT"\)\)/ { print "    route_host_install(&in);" }' tools/profile/prof_glue.c > $R/route_glue.c
clang $FLAGS -I$R -DPROF_BOOTSTAGE_PAD -c -o $O/route_glue.o $R/route_glue.c &
for j in $(jobs -p); do wait $j || { echo 'compile failed' >&2; exit 1; }; done
clang $FLAGS -c -o $O/stubs.o tools/partjob/stubs.c; clang $FLAGS -c -o $O/stubs2.o tools/carjob/stubs.c
UND="-Wl,-U,_sa2v_bosssel_game_page_open -Wl,-U,_sa2v_bosssel_game_set_row -Wl,-U,_sa2v_extralevels_page_open -Wl,-U,_sa2v_extralevels_set_row -Wl,-U,_sa2v_files_log -Wl,-U,_sa2v_fsbtm_n -Wl,-U,_sa2v_fsbtm_us -Wl,-U,_sa2v_hud_hide_life_digits -Wl,-U,_sa2v_nchao_inflight -Wl,-U,_sa2v_nchao_sync -Wl,-U,_sa2v_rel_enter -Wl,-U,_sa2v_rel_leave -Wl,-U,_sa2v_raceboard_active -Wl,-U,_sa2v_raceboard_armed_board -Wl,-U,_sa2v_raceboard_guest_hi -Wl,-U,_sa2v_land_ceil -Wl,-U,_sa2v_ne_shadow_boot_log -Wl,-U,_sa2v_ne_shadow_report -Wl,-U,_sa2v_r24_dump -Wl,-U,_sa2v_wq_mir_checks -Wl,-U,_sa2v_wq_mir_mism -Wl,-U,_sa2v_ne_mut -Wl,-U,_sa2v_pipe_prio -Wl,-U,_sa2v_pipe_vj_prio -Wl,-U,_sa2v_charsel_cw_main_is_open -Wl,-U,_sa2v_charsel_cw_main_sel_dir -Wl,-U,_sa2v_charsel_cw_main_sel_pick -Wl,-U,_sa2v_mainmenu_row_is_cw -Wl,-U,_sa2v_mbka_begin -Wl,-U,_sa2v_mbka_end -Wl,-U,_sa2v_mbka_report"
clang $UND -o $O/n41_glue $O/host_stubs.o $O/sa2v_ne_clip.o $O/stubs.o $O/stubs2.o $RTO $O/ne_host.o $O/sa2v_ne.o $O/sa2v_ne_obj.o $O/sa2v_ne_cam.o $O/sa2v_41c9b0.o $O/route_glue.o $O/sa2v_prof.o $O/sa2v_bootstage.o $O/wssky_stub.o \
  $B/bst_434160.o $B/bst_4436a0.o $B/bst_426760.o $B/nex_*.o $B/pdx_*.o $O/tsx_41c9b0.o $O/vsx_41c9b0.o \
  $(tools/x87sem/glue/host_tsx.sh $O/tsx) $L/table.o $L/libsa2v_lifted.a
echo "built $O/n41_glue"
