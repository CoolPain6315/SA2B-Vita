#!/bin/bash
# Difftest of runtime/native/sa2v_xlu_flush.c (native 0x493A90, Phase 2 2b) vs the translated guest code on the host
# (xlu_flush_native_diff.c). Then each mutant (a one-token change of the native) is built and run: every mutant must
# FAIL (exit != 0), else the test is not sensitive to that change and this script fails.
# Usage: xlu_flush_native_diff.sh [CASES per control word, default 3000] [nomut]
# Env: SA2V_LIFT_DIR=DIR host objects (default build/x87sem/lift), SA2V_DT_OUT=DIR (default build/hf/difftest)
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/hf/difftest}/xlu; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}
N=${1:-3000}
grep -o 'COVX(0x[0-9A-Fa-f]*)' runtime/native/sa2v_xlu_flush.c | sed 's/COVX(\(0x[0-9A-Fa-f]*\))/\1u,/' | sort -u |
  { echo 'static const unsigned cov_labels[] = {'; cat; echo '};'; } > $O/xlu_cov.h
echo 'void xlu_cov(unsigned);' > $O/cov_proto.h
build() {   # build OUT SRC
  clang -O2 -w -Ibuild/x87sem -Iruntime/native -include $O/cov_proto.h '-DCOVX(a)=xlu_cov(a)' \
    -Dsub_493a90=native_493a90 -Dtsx_493a90=sub_493a90 -c "$2" -o $1.n.o
  clang -O1 -w -Ibuild/x87sem -I$O tools/x87sem/difftest/xlu_flush_native_diff.c $1.n.o $L/boot_493a90.sa2v.host.o -o $1
}
build $O/diff runtime/native/sa2v_xlu_flush.c
$O/diff $N
[ "$2" = nomut ] && exit 0
fail=0; k=0
while IFS='|' read -r old new; do
  [ -z "$old" ] && continue
  k=$((k+1))
  python3 -I - runtime/native/sa2v_xlu_flush.c "$O/mut.c" "$old" "$new" <<'PY'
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
const unsigned t33 = cmpcc(t32, t31);|const unsigned t33 = cmpcc(t31, t32);
const unsigned t42 = cmpcc(t41, t40);|const unsigned t42 = cmpcc(t40, t41);
CALL(sub_420510, 0x420510u, 0x493bd1u, 0, 0);|(void)0;
wr32((gp(g, ecx) + 0x20), edx);|wr32((gp(g, ecx) + 0x24), edx);
if (t72 > t73) {|if (t72 >= t73) {
wr32(g + (uint32_t)(0x1a5a3ccu), esi);|wr32(g + (uint32_t)(0x1a5a3ccu), esi + 1);
MUT
rm -f $O/mut.c $O/mdiff $O/mdiff.n.o
exit $fail
