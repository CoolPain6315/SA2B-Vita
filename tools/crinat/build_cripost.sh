#!/bin/bash
# Host harness for cri_post (core-0 step 4.6, docs/CRI_SYNTH_POST_20261212.md s.4): build_census.sh's recipe with the aud2 shim
# (runtime/native/sa2v_aud2_shim.c, -DSA2V_CRIPOST) instead of the census wrappers; the 27 shim entries + 0x846BF0 / 0x77EE90 / 0x85224F /
# 0x846DC0 linked as renamed translated bodies tsx_X. Run: tools/crinat/run_cripost.sh TAG FRAMES STAGE CHAR [ENV=VAL ...].
# Output build/crinat/cp/cp_glue.
set -e
cd "$(dirname "$0")/../.."
L=build/link-all-host; O=build/crinat/cp; B=build/crinat/host; G=tools/x87sem/glue; mkdir -p $O $B/rt $B/rtp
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
AUD="83b820 83c190 83c2b0 8355b0 83cc00 83ca30 83c880 831180 83bfa0 83c0c0 83b9e0 83bf00 83ccc0 83b8e0 83bc50 83bc80 83bcc0 83bd40 83bdc0 83bec0 82f6c0 82f7d0 82ff50 82ff80 830260 8302c0 830350"
for v in 845250 845650 83aa10 846bf0 77ee90 85224f 846dc0 $AUD; do python3 -I -c "d=open('$L/../x87sem/lift/boot_$v.sa2v.host.o','rb').read(); a=b'\\0_sub_$v\\0'; assert d.count(a)==1; open('$O/tsx_$v.o','wb').write(d.replace(a,b'\\0_tsx_$v\\0'))"; done
clang $FLAGS -Wall -Wextra -Wno-unused-parameter -DSA2V_CRIPOST -c -o $O/aud2_shim.o runtime/native/sa2v_aud2_shim.c &
printf '#include <stdint.h>\nint sa2v_sh_pre = 0;\nint sa2v_shpre_try(uint8_t *g, uint32_t t, uint32_t k) { return 0; }\nint sa2v_shpre_vpre(uint8_t *g, uint32_t t, uint32_t k) { return 0; }\nvoid sa2v_shpre_vpost(uint8_t *g) {}\n' > $O/census_stub.c; clang -w -c -o $O/census_stub.o $O/census_stub.c   # tree drift since build_host.sh: sa2v_ne.c hunt-sh hooks (sh_pre = 0 never calls them)
clang $FLAGS -c -o $O/wssky_stub.o tools/profile/host_wssky_stub.c &
clang $FLAGS -O2 -ffp-contract=off -Iruntime/native -c -o $O/sa2v_crinat.o runtime/native/sa2v_crinat.c &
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
UND="-Wl,-U,_sa2v_bosssel_game_page_open -Wl,-U,_sa2v_bosssel_game_set_row -Wl,-U,_sa2v_extralevels_page_open -Wl,-U,_sa2v_extralevels_set_row -Wl,-U,_sa2v_files_log -Wl,-U,_sa2v_fsbtm_n -Wl,-U,_sa2v_fsbtm_us -Wl,-U,_sa2v_hud_hide_life_digits -Wl,-U,_sa2v_nchao_inflight -Wl,-U,_sa2v_nchao_sync -Wl,-U,_sa2v_rel_enter -Wl,-U,_sa2v_rel_leave -Wl,-U,_sa2v_raceboard_active -Wl,-U,_sa2v_raceboard_armed_board -Wl,-U,_sa2v_raceboard_guest_hi -Wl,-U,_sa2v_land_ceil -Wl,-U,_sa2v_ne_shadow_boot_log -Wl,-U,_sa2v_ne_shadow_report -Wl,-U,_sa2v_r24_dump -Wl,-U,_sa2v_wq_mir_checks -Wl,-U,_sa2v_wq_mir_mism -Wl,-U,_sa2v_ne_mut -Wl,-U,_sa2v_pipe_prio -Wl,-U,_sa2v_pipe_vj_prio -Wl,-U,_sa2v_charsel_cw_main_is_open -Wl,-U,_sa2v_charsel_cw_main_sel_dir -Wl,-U,_sa2v_charsel_cw_main_sel_pick -Wl,-U,_sa2v_mainmenu_row_is_cw -Wl,-U,_sa2v_mbka_begin -Wl,-U,_sa2v_mbka_end -Wl,-U,_sa2v_mbka_report -Wl,-U,_sa2v_shspr_report -Wl,-U,_sa2v_shcull_report -Wl,-U,_sa2v_shpre_report -Wl,-U,_sa2v_far30_disp_seq -Wl,-U,_sa2v_sc_self -Wl,-U,_sa2v_scgen_dump"
clang $UND -o $O/cp_glue $O/host_stubs.o $O/sa2v_ne_clip.o $O/stubs.o $O/stubs2.o $RTO $O/ne_host.o $O/sa2v_ne.o $O/sa2v_ne_obj.o $O/sa2v_ne_cam.o $O/sa2v_crinat.o $O/route_glue.o $O/sa2v_prof.o $O/sa2v_bootstage.o $O/wssky_stub.o \
  $B/bst_434160.o $B/bst_4436a0.o $B/bst_426760.o $B/nex_*.o $B/pdx_*.o $O/tsx_845250.o $O/tsx_845650.o $O/tsx_83aa10.o $O/tsx_846bf0.o $O/tsx_77ee90.o $O/tsx_85224f.o $O/tsx_846dc0.o $(for v in $AUD; do echo $O/tsx_$v.o; done) $O/aud2_shim.o $O/census_stub.o \
  $(tools/x87sem/glue/host_tsx.sh $O/tsx) $L/table.o $L/libsa2v_lifted.a
echo "built $O/cp_glue"
