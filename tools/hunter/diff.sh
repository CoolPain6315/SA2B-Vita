#!/bin/bash
# hunt helper (2026-10-31): exactness of runtime/native/sa2v_hunt.c on REAL calls (host harness tools/hunter/bt.sh): hunt=2
# (verify: native with the real callees, logged stores and recorded calls, then the translated copy hut_* on the restored state
# with the calls replayed; see the file's header) on the standing boot_stage starts of the given stages with the rc29 keys
# (as tools/vita/play_candidate29.cfg); the first stage also with the page-dirty check of the whole guest window
# (SA2V_HUNT_PAGES=1: a store the translated code makes and the native does not). Then mutants (one change each, all copies
# of the line, in a copy of the source: HU_SRC); each must give mismatches (or stop the run).
# Usage: diff.sh [STAGES, default "8 7 18 25": Security Hall, Aquatic Mine, Dry Lagoon, Death Chamber] [FRAMES, default 1500].
# Env NOMUT=1: no mutants; NOBUILD=1: reuse build/hm. Output build/hm/logs/v<stage>.log, m<k>.log. Nothing is deleted.
set -e
cd "$(dirname "$0")/../.."
ST=${1:-"8 7 18 25"}; N=${2:-1500}
KEYS="SA2V_CHUNKDRAW=142215 SA2V_SHADOWS=2 SA2V_CAM_NAT=7 SA2V_SET_NAT=1 SA2V_LAND_SKIP=3 SA2V_DEFORM_NAT=1 SA2V_XLU_FLUSH=1 SA2V_SHADOW_NAT=7 SA2V_COLL_RESP=1 SA2V_COLL_GRID=1 SA2V_SKEL_NAT=1 SA2V_LEAF_INLINE=1 SA2V_TRIG_NAT=1 SA2V_LAND_NAT3=3 SA2V_LAND_FOLD=1 SA2V_RAND_NAT=1 SA2V_COLL_RESP2=1 SA2V_PARTICLE_NAT=1 SA2V_PARTICLE_MERGE=1 SA2V_PMERGE=1 SA2V_SORT_DISP=3 SA2V_OBJ_DRAW=1 SA2V_GOLEM_COLL=1 SA2V_DRAW_WRAP=1 SA2V_WJ_FLY=1 SA2V_COLL_NAT=3 SA2V_PART_BATCH=3 SA2V_CHUNK_GLUE=1 SA2V_CG_HOSTRT=1 SA2V_DL_OBJ=1 SA2V_D3D_FE_FAST=1 SA2V_D3D_DEFER_RELEASE=1 SA2V_D3D_LVL_CACHE=1"
dfree() { df -m / | awk 'NR==2 {print $4}'; }
[ "$(dfree)" -ge 3000 ] || { echo "disk $(dfree) MB free < 3000: no link"; exit 3; }
bt() { DEPTH=0 NATWRAP=0 /usr/bin/lockf -k /Users/jamal/.sa2v-build.lock bash tools/hunter/bt.sh > build/hm/bt.log 2>&1 || { tail -5 build/hm/bt.log; exit 4; }; }
[ -n "$NOBUILD" ] || bt
mkdir -p build/hm/logs
fail=0; first=${ST%% *}
chk() {   # chk LOG: 1 when the last HUNT line shows a pass (verified > 0, mism 0, desync 0, overflow 0) and the run did not fault
  local l; l=$(grep -E "^HUNT" $1 | tail -1)
  ! grep -q "HOST FAULT" $1 && echo "$l" | grep -qE " verify [1-9][0-9]* mism 0 fields 0x0 first -1\+0 desync 0 nested [0-9]+ overflow 0x0"
}
for s in $ST; do   # in parallel (each host run is one thread, ~0.5 GB; 4 stages within -j4)
  P=0; [ $s = $first ] && P=1
  env $KEYS SA2V_HUNT=2 SA2V_HUNT_PAGES=$P DL_O=build/hm PG=../prof_glue HM_START=300 HM_N=300 bash tools/hunter/run_tree.sh build/hm/logs/v$s.log $s $N 400 > /dev/null &
done
wait
for s in $ST; do
  echo "stage $s: $(grep -m1 -o 'level [0-9]* character [0-9]*' build/hm/logs/v$s.log) | $(grep -E '^HUNT' build/hm/logs/v$s.log | tail -1)"
  chk build/hm/logs/v$s.log || fail=1
done
[ -n "$NOMUT" ] && { [ $fail = 0 ] && echo "PASS (no mutants)" || echo FAIL; exit $fail; }
mut() {   # mut K 'a' 'b' NAME: every line containing a gets a replaced by b, in a copy (build/hm/mut.c)
  [ "$(dfree)" -ge 3000 ] || { echo "disk $(dfree) MB free < 3000: mutants stopped"; fail=1; return; }
  python3 -I - runtime/native/sa2v_hunt.c build/hm/mut.c "$2" "$3" <<'PY'
import sys
s = open(sys.argv[1]).read(); a, b = sys.argv[3], sys.argv[4]
assert a in s, a
open(sys.argv[2], "w").write(s.replace(a, b))
PY
  HU_SRC=build/hm/mut.c bt
  env $KEYS SA2V_HUNT=2 SA2V_HUNT_PAGES=${MUTP:-1} DL_O=build/hm PG=../prof_glue HM_START=300 HM_N=100 bash tools/hunter/run_tree.sh build/hm/logs/m$1.log ${MUTST:-8} ${MUTN:-500} 300 > /dev/null
  l=$(grep -E "^HUNT" build/hm/logs/m$1.log | tail -1)
  if grep -q "HOST FAULT" build/hm/logs/m$1.log; then echo "mutant $1 $4: caught (the run faulted) $l"
  elif [ -z "$l" ]; then echo "mutant $1 $4: no HUNT line (run stopped?)"; fail=1
  elif chk build/hm/logs/m$1.log; then echo "mutant $1 $4: NOT CAUGHT ($l)"; fail=1
  else echo "mutant $1 $4: caught ($(echo "$l" | grep -oE 'verify [0-9]+ mism [0-9]+ fields 0x[0-9a-f]+ first [-0-9+]+ desync [0-9]+'))"; fi
}
mut 1 "const uint32_t t57 = (uint32_t)(int32_t)(int16_t)(rd16z((gp(g, esp) + 0x5c)) + (edx & 0xFFFFu));" "const uint32_t t57 = (uint32_t)(rd16z((gp(g, esp) + 0x5c)) + (edx & 0xFFFFu));" "0x48E8C0 16-bit loop counter flags (the x86c bug fixed by X86C_SIZED_FLAGS)"
mut 2 "const double t4 = R(t3 + ldd(g + (uint32_t)(0x904dc0u)));" "const double t4 = R(t3 + ldd(g + (uint32_t)(0x904dc8u)));" "0x494DF0 FADD constant address"
mut 3 "        wr32(g + (uint32_t)(0x1a557fcu), ebx);" "        (void)0;" "0x4951C0 matrix-top store dropped (omission: page check)"
mut 4 "stf((gp(g, ebx) + 0x28), (float)1.0);" "stf((gp(g, ebx) + 0x28), (float)0.5);" "0x4951C0 identity matrix element"
mut 5 "const uint32_t t6 = (uint32_t)(int32_t)(int16_t)(rd16z((gp(g, eax) + 0x4)) & 0xfffffffeu);" "const uint32_t t6 = (uint32_t)(int32_t)(int16_t)(rd16z((gp(g, eax) + 0x4)) & 0xffffffffu);" "0x461F10 entry flag not cleared (and word [eax+4], -2 dropped)"
mut 6 "const uint32_t t66 = (uint32_t)(eax + 0xfffffffeu);" "const uint32_t t66 = (uint32_t)(eax + 0xfffffffdu);" "0x48E8C0 vertex count - 2 -> - 3"
bt   # the clean harness back
[ $fail = 0 ] && echo PASS || echo FAIL
exit $fail
