#!/bin/bash
# Host difftest of quad_fast (runtime/native/sa2v_quadfast.inc): see tools/partnat/quad_diff.c. Links the whole sa2v_partnat.c with the
# lifted 0x4911E0 (renamed tsx_4911e0), the lifted leaves 0x427470 / 0x427680 / njSin / njCos / 0x7ACDE0 and the hand native 0x426CC0.
# Usage: tools/partnat/quad_diff.sh [CASES] [MUTANTS]   (default 200000 and "30 31 32 33 34 37 38 2"; MUTANTS="" skips them)
# Needs build/x87sem/lift (the lifted objects) and game-files/steam/sonic2app.exe.unpacked.exe (read only). Outputs build/partnat/quad_diff/.
# Heavy compiles go through the shared build lock (-j1). Nothing is deleted (RULES R1).
set -e
cd "$(dirname "$0")/../.."
N=${1:-200000}; MUTS=${2-30 31 32 33 34 37 38 2}
O=build/partnat/quad_diff; mkdir -p $O
L=build/x87sem/lift
INC="-Ibuild/x87sem -Iruntime/native -Iruntime -Iruntime/imports -Iruntime/d3d9 -Iruntime/gxm -Iruntime/com -Iruntime/platform -Iruntime/crt -Iruntime/sched -Iruntime/window -Iruntime/input"
for v in 4911e0 7acde0; do [ -f $L/boot_$v.sa2v.host.o ] || { echo "missing $L/boot_$v.sa2v.host.o" >&2; exit 2; }; done
python3 -I - $O <<'PY'
import sys
out = sys.argv[1]
d = open("build/x87sem/lift/boot_4911e0.sa2v.host.o", "rb").read()
a, b = b"\0_sub_4911e0\0", b"\0_tsx_4911e0\0"
assert d.count(a) == 1
open(out + "/tsx_4911e0.o", "wb").write(d.replace(a, b))
PY
LK="/usr/bin/lockf -k /Users/jamal/.sa2v-build.lock"
$LK clang -O2 -w $INC -c runtime/native/sa2v_partnat.c -o $O/partnat_full.o
$LK clang -O2 -w $INC -c runtime/native/sa2v_native_ninja.c -o $O/ninja.o
# the shipping natives the translated builder calls in the runtime (0x427470 / 0x427680 are x86c natives of sa2v_native_logic.c), the lifted memset
$LK clang -O2 -w $INC -c runtime/native/sa2v_native_logic.c -o $O/logic.o
OBJS="$O/partnat_full.o $O/ninja.o $O/logic.o $O/tsx_4911e0.o $L/boot_7acde0.sa2v.host.o"
# every guest function these reference but this test does not run: an aborting stub (address-taken ones need a definition at load time)
nm -g $OBJS | awk '$2 ~ /^[TDBS]$/ {print $3}' | sort -u > $O/defined.txt
nm -g $OBJS | awk '$1=="U" && ($2 ~ /^_(sub|tsx|cdx|lg)_/) {print $2}' | sort -u | while read sym; do
  grep -qx "$sym" $O/defined.txt || { n=${sym#_}; echo "void *$n(void *s, unsigned pc, void *m) { (void)s; (void)m; __builtin_printf(\"unexpected call $n %x\\n\", pc); __builtin_trap(); }"; }
done > $O/stubs.c
$LK clang -O1 -w -Ibuild/x87sem tools/partnat/quad_diff.c $O/stubs.c $OBJS -Wl,-undefined,dynamic_lookup -o $O/diff
rc=0
echo "== game-shaped inputs (GAMEONLY): in-range values, no overlaps, no specials, PC24 ($N cases): everything must be identical to the translated code"
GAMEONLY=1 $O/diff $N || rc=1
echo "== random inputs incl. overlaps / NaN / denormals / other control words ($N cases): quad_fast identical to the generated body on every case"
$O/diff $N || rc=1
for m in $MUTS; do
  echo "== mutant $m"
  GAMEONLY=1 SA2V_PART_MUT=$m $O/diff $((N / 4)) || rc=1   # on the game-shaped set (the baseline has no difference there): exit 0 = the mutant was caught
done
exit $rc
