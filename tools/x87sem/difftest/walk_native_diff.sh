#!/bin/bash
# Difftest of runtime/native/sa2v_walknat.c (native 0x470010 + child walkers, Phase 2 2f part 1) vs the translated guest
# code on the host (walk_native_diff.c). Then each mutant (a one-token change of the native) is built and run: every
# mutant must FAIL (exit != 0), else the test is not sensitive to that change and this script fails.
# Usage: walk_native_diff.sh [CASES per control word, default 3000] [nomut]
# Env: SA2V_LIFT_DIR=DIR host objects (default build/x87sem/lift), SA2V_DT_OUT=DIR (default build/walk/difftest)
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/walk/difftest}; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}
N=${1:-3000}
grep -o 'COVX(0x[0-9A-Fa-f]*)' runtime/native/sa2v_walknat.c | sed 's/COVX(\(0x[0-9A-Fa-f]*\))/\1u,/' | sort -u |
  { echo 'static const unsigned cov_labels[] = {'; cat; echo '};'; } > $O/walk_cov.h
echo 'void walk_cov(unsigned);' > $O/cov_proto.h
LIFTED="$L/boot_470010.sa2v.host.o $L/boot_46f920.sa2v.host.o $L/boot_46f970.sa2v.host.o $L/boot_46f9c0.sa2v.host.o $L/boot_46fa10.sa2v.host.o $L/boot_46fa60.sa2v.host.o $L/boot_46fab0.sa2v.host.o"
build() {   # build OUT SRC
  clang -O2 -w -Ibuild/x87sem -Iruntime/native -include $O/cov_proto.h '-DCOVX(a)=walk_cov(a)' -DWALK_DIFFTEST \
    -Dsub_470010=native_470010 -Dtsx_470010=sub_470010 -c "$2" -o $1.n.o
  clang -O1 -w -Ibuild/x87sem -I$O tools/x87sem/difftest/walk_native_diff.c $1.n.o $LIFTED -o $1
}
build $O/diff runtime/native/sa2v_walknat.c
$O/diff $N
[ "$2" = nomut ] && exit 0
fail=0; k=0
while IFS='|' read -r old new; do
  [ -z "$old" ] && continue
  k=$((k+1))
  python3 -I - runtime/native/sa2v_walknat.c "$O/mut.c" "$old" "$new" <<'PY'
import sys
s = open(sys.argv[1]).read(); old, new = sys.argv[3], sys.argv[4]
assert s.count(old) >= 1, "mutant anchor not found: " + old
open(sys.argv[2], "w").write(s.replace(old, new, 1))
PY
  build $O/mdiff $O/mut.c
  rc=0; $O/mdiff 300 > $O/mut$k.log 2>&1 || rc=$?
  if [ $rc = 0 ]; then echo "MUTANT $k SURVIVED (test not sensitive): $old -> $new"; fail=1
  else echo "mutant $k detected (exit $rc): $(grep -E 'differs|never reached' $O/mut$k.log | head -1 | cut -c1-140)"; fi
done <<'MUT'
wr32(g + (uint32_t)(0x25efee0u), 0x2u);|wr32(g + (uint32_t)(0x25efee0u), 0x3u);
wr32(g + (uint32_t)(0x1a5a274u), 0x0u);|(void)0;
CALL(nat_46f9c0, 0x46f9c0u, 0x470205u, 0, 0);|CALL(nat_46fa10, 0x46fa10u, 0x470205u, 0, 0);
CALL(sub_4785a0, 0x4785a0u, 0x4702c0u, 0, 0);|(void)0;
stf(gp(g, esp), (float)t120);|wr32(gp(g, esp), 0);
CALLI(t43, 0x470102u, 0, 0);|CALLI(t43, 0x470101u, 0, 0);
/* 47020e mov al, byte ptr [0x174affd] */|goto L_470213;
const uint32_t t20 = rd32(g + (uint32_t)(0x1a5a3d0u));|const uint32_t t20 = rd32(g + (uint32_t)(0x1a5a3ccu));
MUT
rm -f $O/mut.c $O/mdiff $O/mdiff.n.o
exit $fail
