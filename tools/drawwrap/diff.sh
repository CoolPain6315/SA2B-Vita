#!/bin/bash
# drawwrap helper (2026-10-30; copy of tools/objdraw/diff.sh): exactness of runtime/native/sa2v_drawwrap.c on REAL calls (host
# harness tools/drawwrap/build_tree.sh): draw_wrap=2 (verify: every entry runs the native with the real callees, recorded, then
# the translated copy dwt_* on the restored state with the recorded calls checked and replayed; registers, status word, stack
# window, globals compared) on the standing boot_stage starts of the given stages with the Vita's chunkdraw=142215 and obj_draw=1
# (rc25); then mutants (one change each in a copy of the source; each must give mismatches).
# Usage: diff.sh [STAGES, default "18 25 13"] [FRAMES, default 2100]. Env NOMUT=1: no mutants; NOBUILD=1: reuse build/od.
# Output: build/od/logs/w<stage>.log, build/odm/logs/w<k>.log (this worktree; build/od and build/odm reused, nothing deleted).
set -e
cd "$(dirname "$0")/../.."
R="/Users/jamal/Sonic Adventure 2 PS Vita"; ST=${1:-"18 25 13"}; N=${2:-2100}
EW="tsx:491be0 tsx:491bf0 tsx:491160 tsx:4911e0 tsx:41c070 tsx:41b1f0 tsx:716520 tsx:42e6c0 tsx:42d340 tsx:421320"
SRC=runtime/native/sa2v_drawwrap.c
dfree() { df -m / | awk 'NR==2 {print $4}'; }
[ "$(dfree)" -ge 3900 ] || { echo "disk $(dfree) MB free < 3900: no link (helper brief)"; exit 3; }
[ -n "$NOBUILD" ] || DL_O=build/od ROOTS="4704b0" DEPTH=4 EXTRA_WRAPS="$EW" bash tools/drawwrap/build_tree.sh | grep -E "^built|tree probe:"
fail=0
for s in $ST; do
  SA2V_DRAW_WRAP=2 SA2V_OBJ_DRAW=1 SA2V_CHUNKDRAW=142215 DL_O=build/od PG=../prof_glue HM_START=400 HM_N=600 bash tools/objdraw/run_tree.sh build/od/logs/w$s.log $s $N 400 > /dev/null
  l=$(grep -E "^DRAWWRAP" build/od/logs/w$s.log | tail -1); echo "stage $s: $l"
  v=$(echo "$l" | sed -n 's/.* verify \([0-9]*\) .*/\1/p'); ins=$(echo "$l" | sed -n 's/.*(insert \([0-9]*\) .*/\1/p')
  echo "$l" | grep -q " mism 0 " && [ "${v:-0}" -gt 0 ] && echo "$l" | grep -q "desync 0" && [ $(( ${ins:-0} * 1000 )) -le "${v:-0}" ] || fail=1   # insert path <= 0.1 %
done
[ -n "$NOMUT" ] && { [ $fail = 0 ] && echo "PASS (no mutants)" || echo FAIL; exit $fail; }
mkdir -p build/odm/rt22 build/odm/logs; cp -p build/od/rt22/*.o build/odm/rt22/
INC=$(find runtime -type d -not -path '*/build*' -not -path '*/tests*' | sed 's/^/-I/' | tr '\n' ' ')
mut() {   # mut K 'a' 'b' NAME: the first line containing a, a replaced by b
  [ "$(dfree)" -ge 3900 ] || { echo "disk $(dfree) MB free < 3900: mutants stopped"; fail=1; return; }
  python3 -I - $SRC build/odm/mut.c "$2" "$3" <<'PY'
import sys
L = open(sys.argv[1]).read().split("\n"); a, b = sys.argv[3], sys.argv[4]
k = next(i for i, l in enumerate(L) if a in l); L[k] = L[k].replace(a, b, 1); open(sys.argv[2], "w").write("\n".join(L))
PY
  clang -O1 -w -include build/x87sem_main/offsets_host.h -Ibuild/x87sem_main -Itools/x87sem/glue $INC -fno-omit-frame-pointer \
    -c -o build/odm/rt22/runtime_native_sa2v_drawwrap.c.o build/odm/mut.c
  touch build/odm/rt22/runtime_native_sa2v_drawwrap.c.o
  DL_O=build/odm ROOTS="4704b0" DEPTH=4 EXTRA_WRAPS="$EW" bash tools/drawwrap/build_tree.sh > /dev/null
  SA2V_DRAW_WRAP=2 SA2V_OBJ_DRAW=1 SA2V_CHUNKDRAW=142215 DL_O=build/odm PG=../prof_glue HM_START=400 HM_N=600 bash tools/objdraw/run_tree.sh build/odm/logs/w$1.log 18 ${MUTN:-600} 400 > /dev/null
  l=$(grep -E "^DRAWWRAP" build/odm/logs/w$1.log | tail -1)
  # caught: mismatches; or the native took the map-insert path far more often (> 1 % of the verified entries: those are not
  # replayed, the stage runs give < 0.01 %); or the native's real callees failed on its wrong values (TRAP / fault: a run
  # that ends before 1,000 verified entries)
  v=$(echo "$l" | sed -n 's/.* verify \([0-9]*\) .*/\1/p'); ins=$(echo "$l" | sed -n 's/.*(insert \([0-9]*\) .*/\1/p')
  if ! echo "$l" | grep -q " mism 0 "; then echo "mutant $1 $4: caught ($(echo "$l" | grep -o 'verify.*'))"
  elif [ "${v:-0}" -gt 0 ] && [ $(( ${ins:-0} * 100 )) -gt "${v:-0}" ]; then echo "mutant $1 $4: caught by the insert-path rate ($(echo "$l" | grep -o 'verify.*'))"
  elif [ "${v:-0}" -lt 1000 ] && grep -qE "^TRAP|HOST FAULT" build/odm/logs/w$1.log; then echo "mutant $1 $4: caught (the run stopped: $(grep -m1 -oE '^TRAP.{0,60}|HOST FAULT.{0,40}' build/odm/logs/w$1.log))"
  else echo "mutant $1 $4: NOT CAUGHT ($l)"; fail=1; fi
}
mut 1 "const double t5 = R(t3 * t4);" "const double t5 = R(t3 + t4);" "0x716520 scale multiply as add"
mut 2 "wr32(g + (uint32_t)(0x1a55844u), 0x1u);" "wr32(g + (uint32_t)(0x1a55844u), 0x2u);" "0x42E6C0 in-draw flag 1 -> 2"
mut 3 "| 0x100000u);" "| 0x200000u);" "0x42D340 flag bit wrong"
mut 4 "edi = 0x1af14e0u;" "edi = 0x1af14e4u;" "0x42D340 second matrix copy 4 bytes off"
mut 5 "(uint32_t)((uint32_t)t12 < (uint32_t)t13)" "(uint32_t)((uint32_t)t12 <= (uint32_t)t13)" "0x421320 setb as setbe"
mut 6 "const uint32_t t14 = (uint32_t)(ebp + ebx);" "const uint32_t t14 = (uint32_t)(ebp - ebx);" "0x41C070 start vertex add as sub"
mut 7 "edi = rd32((gp(g, eax) + 0x1c));" "edi = rd32((gp(g, eax) + 0x18));" "0x867D60 index-buffer field off"
mut 8 "wr32(g + (uint32_t)(0x1933f10u), eax);" "wr32(g + (uint32_t)(0x1933f10u), eax + 1u);" "0x41C070 pending-state reset wrong"
mut 9 "g[(uint32_t)(edi + 0x8u)] = (u8)(0x0u);" "g[(uint32_t)(edi + 0x8u)] = (u8)(0x2u);" "0x421320 found-path result flag"
[ $fail = 0 ] && echo PASS || echo FAIL
exit $fail
