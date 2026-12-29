#!/bin/bash
# chunkglue helper (2026-10-30; copy of tools/drawwrap/diff.sh): exactness of runtime/native/sa2v_chunkglue.c on REAL calls
# (host harness tools/chunkglue/build_tree.sh): chunk_glue=2 (verify: (a) every entry of 0x41C620 / 0x42C4D0 / 0x42CA20 runs
# the native with the real callees, recorded, then the translated copy cgt_* on the restored state with the recorded calls
# checked and replayed; (b) every 0x41F620 / 0x4241E0 call runs chunkdraw's direct route, then the reference native on the
# restored state + front-end constants; see the file's header) on the standing boot_stage starts of the given stages with
# the rc28 keys (chunkdraw=142215 ... as tools/vita/play_candidate28.cfg; SA2V_CG_HOSTRT=1: the constant skip live as on the
# Vita; SA2V_CG_FE=1: d3d_fe_fast / d3d_defer_release / d3d_lvl_cache = 1); then mutants (one change each in a copy of a source;
# each must give mismatches).
# Usage: diff.sh [STAGES, default "21 9 13": Sand Ocean (Eggman), Prison Lane (Tails; 20 = TvE1 is refused by the host
# boot_stage: 2P stage), City Escape] [FRAMES, default 1500]. Env NOMUT=1: no mutants; NOBUILD=1: reuse build/cg.
# Output: build/cg/logs/v<stage>.log, build/cg/logs/m<k>.log. Mutants are built in build/cg itself (the object is rebuilt
# clean at the end; nothing deleted).
set -e
cd "$(dirname "$0")/../.."
R="/Users/jamal/Sonic Adventure 2 PS Vita"; ST=${1:-"21 9 13"}; N=${2:-1500}
EW="tsx:491be0 tsx:491bf0 tsx:491160 tsx:4911e0 tsx:41c070 tsx:41b1f0 tsx:716520 tsx:42e6c0 tsx:42d340 tsx:421320 tsx:41c620 tsx:42c4d0 tsx:42ca20"
KEYS="SA2V_CG_HOSTRT=1 SA2V_CG_FE=1 SA2V_CHUNKDRAW=142215 SA2V_LAND_NAT3=3 SA2V_LAND_FOLD=1 SA2V_RAND_NAT=1 SA2V_PARTICLE_NAT=1 SA2V_PMERGE=1 SA2V_OBJ_DRAW=1 SA2V_DRAW_WRAP=1 SA2V_PART_BATCH=1 SA2V_SHADOWS=2 SA2V_LAND_SKIP=3 SA2V_SKEL_NAT=1 SA2V_CAM_NAT=7"
dfree() { df -m / | awk 'NR==2 {print $4}'; }
[ "$(dfree)" -ge 3900 ] || { echo "disk $(dfree) MB free < 3900: no link (helper brief)"; exit 3; }
bt() { DL_O=build/cg ROOTS="7444f0 747dd0" DEPTH=3 EXTRA_WRAPS="$EW" bash tools/chunkglue/build_tree.sh > /dev/null; }
[ -n "$NOBUILD" ] || bt
mkdir -p build/cg/logs
fail=0
chk() {   # chk LOG: 1 when the CHUNKGLUE line shows a pass (verified > 0, mism 0, desync 0; route verified > 0, mism 0)
  local l; l=$(grep -E "^CHUNKGLUE" $1 | tail -1)
  echo "$l" | grep -q " mism 0 fields" && echo "$l" | grep -q "desync 0 |" && ! echo "$l" | grep -q " verify 0 mism" &&
    echo "$l" | grep -qE "route 41f620 [0-9]+ taken [0-9]+ verify [1-9][0-9]* mism 0, 4241e0 [0-9]+ taken [0-9]+ verify [1-9][0-9]* mism 0, fields"
}
for s in $ST; do   # in parallel (each host run is one thread, ~0.5 GB; 3 stages within -j4)
  env SA2V_CHUNK_GLUE=2 $KEYS DL_O=build/cg PG=../prof_glue HM_START=400 HM_N=200 bash tools/objdraw/run_tree.sh build/cg/logs/v$s.log $s $N 200 > /dev/null &
done
wait
for s in $ST; do
  l=$(grep -E "^CHUNKGLUE" build/cg/logs/v$s.log | tail -1); echo "stage $s: $(grep -m1 -o 'level [0-9]* character [0-9]*' build/cg/logs/v$s.log) | $l"
  chk build/cg/logs/v$s.log || fail=1
done
[ -n "$NOMUT" ] && { [ $fail = 0 ] && echo "PASS (no mutants)" || echo FAIL; exit $fail; }
INC=$(find runtime -type d -not -path '*/build*' -not -path '*/tests*' | sed 's/^/-I/' | tr '\n' ' ')
cc1() { clang -O1 -w -include build/x87sem_main/offsets_host.h -Ibuild/x87sem_main -Itools/x87sem/glue $INC -fno-omit-frame-pointer -c -o "build/cg/rt22/runtime_native_$(basename $1).o" "$2"; touch "build/cg/rt22/runtime_native_$(basename $1).o"; }
mut() {   # mut K FILE 'a' 'b' NAME: in a copy of FILE, the first line containing a gets a replaced by b
  [ "$(dfree)" -ge 3900 ] || { echo "disk $(dfree) MB free < 3900: mutants stopped"; fail=1; return; }
  python3 -I - $2 build/cg/mut.c "$3" "$4" <<'PY'
import sys
L = open(sys.argv[1]).read().split("\n"); a, b = sys.argv[3], sys.argv[4]
k = next(i for i, l in enumerate(L) if a in l); L[k] = L[k].replace(a, b, 1); open(sys.argv[2], "w").write("\n".join(L))
PY
  cp build/cg/mut.c build/cg/mut_src_$(basename $2); cc1 $2 build/cg/mut_src_$(basename $2)
  bt
  env SA2V_CHUNK_GLUE=2 $KEYS DL_O=build/cg PG=../prof_glue HM_START=400 HM_N=100 bash tools/objdraw/run_tree.sh build/cg/logs/m$1.log ${MUTST:-21} ${MUTN:-500} 300 > /dev/null
  l=$(grep -E "^CHUNKGLUE" build/cg/logs/m$1.log | tail -1)
  if [ -z "$l" ] && grep -qE "^TRAP|HOST FAULT" build/cg/logs/m$1.log; then echo "mutant $1 $5: caught (the run stopped: $(grep -m1 -oE '^TRAP.{0,60}|HOST FAULT.{0,40}' build/cg/logs/m$1.log))"
  elif chk build/cg/logs/m$1.log; then echo "mutant $1 $5: NOT CAUGHT ($l)"; fail=1
  else echo "mutant $1 $5: caught ($(echo "$l" | grep -oE 'verify [0-9]+ mism [0-9]+ fields 0x[0-9a-f]+' | tr '\n' ' '))"; fi
  cc1 $2 $2   # the clean object back
}
G=runtime/native/sa2v_chunkglue.c; C=runtime/native/sa2v_chunkdraw.c
mut 1 $G "wr32(g + (uint32_t)(0x1934774u), eax);" "wr32(g + (uint32_t)(0x1934774u), eax + 1u);" "0x42C4D0 texture-stage record field wrong"
mut 2 $G "const uint32_t t6 = (uint32_t)(eax + 0x4u);" "const uint32_t t6 = (uint32_t)(eax + 0x8u);" "0x42C4D0 material pointer +4 -> +8"
mut 3 $G "const uint32_t t18 = 0x3u;" "const uint32_t t18 = 0x0u;" "0x42CA20 cmp ebp, 3 -> 0 (tail selection)"
mut 4 $G "const uint32_t t28 = 0x800u;" "const uint32_t t28 = 0x900u;" "0x42CA20 dest-blend compare constant"
mut 5 $G "(uint32_t)(esp + 0x3cu)" "(uint32_t)(esp + 0x38u)" "0x41C620 tail path frame size"
mut 6 $C "const uint32_t a1 = rd32(g + E2 + 4u), a2 = rd32(g + E2 + 8u), a3 = rd32(g + E2 + 0x0Cu)" "const uint32_t a1 = rd32(g + E2 + 4u), a2 = rd32(g + E2 + 8u), a3 = rd32(g + E2 + 0x08u)" "route 0x4241E0 third argument"
mut 7 $C "    wr32(s + N_ESP, E2 + 0x1Cu);" "    wr32(s + N_ESP, E2 + 0x18u);" "route 0x4241E0 ret 18h -> 14h"
mut 8 $C "    wr32(s + N_ESP, E + 4u);" "    wr32(s + N_ESP, E + 8u);" "route 0x41F620 plain ret popped 8 (first match: sa2v_cdw_route_41f620)"
mut 9 $C "{ if (cdw_route_in) r->eax = 0; return; }" "{ return; }" "route: skipped upload leaves EAX (the Vita job 21056 mismatch)"
bt   # the clean harness back
[ $fail = 0 ] && echo PASS || echo FAIL
exit $fail
