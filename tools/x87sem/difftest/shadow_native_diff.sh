#!/bin/bash
# Difftest of the shadow-pass natives (Phase 2 2e) vs the translated guest code on the host:
# runtime/native/sa2v_shadownat.c (0x42EF90, 0x42E370) and runtime/native/sa2v_shadownat2.c (0x42F640, x86c).
# Then each mutant (a one-token change of a native) is built and run: every mutant must FAIL (exit != 0), else the test
# is not sensitive to that change and this script fails.
# Usage: shadow_native_diff.sh [CASES per function and control word, default 3000] [nomut]
# Env: SA2V_LIFT_DIR=DIR host objects (boot_<va>.sa2v.host.o; default build/x87sem/lift), SA2V_DT_OUT=DIR (default build/hf/difftest)
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/hf/difftest}/shadownat; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}
N=${1:-3000}
grep -o 'COVX(0x[0-9A-Fa-f]*)' runtime/native/sa2v_shadownat2.c | sed 's/COVX(\(0x[0-9A-Fa-f]*\))/\1u,/' | sort -u |
  { echo 'static const unsigned cov_labels[] = {'; cat; echo '};'; } > $O/shn_cov.h
echo 'void shn_cov(unsigned);' > $O/cov_proto.h
TR="$L/boot_42ef90.sa2v.host.o $L/boot_42e370.sa2v.host.o $L/boot_42f640.sa2v.host.o $L/boot_426cc0.sa2v.host.o $L/boot_41bcf0.sa2v.host.o"
build() {   # build OUT SHADOWNAT_SRC SHADOWNAT2_SRC
  clang -O2 -w -Ibuild/x87sem -Iruntime/native -Dsub_42ef90=native_42ef90 -Dsub_42e370=native_42e370 \
    -Dtsx_42ef90=sub_42ef90 -Dtsx_42e370=sub_42e370 -c "$2" -o $1.n1.o
  clang -O2 -w $SN_CFLAGS -Ibuild/x87sem -Iruntime/native -include $O/cov_proto.h '-DCOVX(a)=shn_cov(a)' \
    -Dsub_42f640=native_42f640 -Dtsx_42f640=sub_42f640 -c "$3" -o $1.n2.o
  # tree drift: the natives reference runtime keys / helpers of other modules; data = zero stubs (all features off), functions resolve lazily (never called here)
  echo 'volatile unsigned sa2v_wpf_sink; int sa2v_wpf, sa2v_skin_job, sa2v_strip_inl, sa2v_mm_fast; volatile int sa2v_nskin_any; unsigned sa2v_wpf_cnt[6], sa2v_wpf_hi[2]; int sa2v_skj_min;' > $O/stubs.c
  clang -O1 -w -c $O/stubs.c -o $O/stubs.o
  clang -O1 -w -Ibuild/x87sem -I$O tools/x87sem/difftest/shadow_native_diff.c $1.n1.o $1.n2.o $TR $O/stubs.o -Wl,-undefined,dynamic_lookup -o $1
}
build $O/diff runtime/native/sa2v_shadownat.c runtime/native/sa2v_shadownat2.c
$O/diff $N
[ "$2" = nomut ] && exit 0
# mutants: FILE (1 = sa2v_shadownat.c, 2 = sa2v_shadownat2.c) | function index | old text | new text
fail=0; k=0
while IFS='|' read -r which fi old new; do
  [ -z "$which" ] && continue
  k=$((k+1)); src=runtime/native/sa2v_shadownat.c; [ "$which" = 2 ] && src=runtime/native/sa2v_shadownat2.c
  python3 -I - "$src" "$O/mut.c" "$old" "$new" <<'PY'
import sys
s = open(sys.argv[1]).read(); old, new = sys.argv[3], sys.argv[4]
assert s.count(old) >= 1, "mutant anchor not found: " + old
open(sys.argv[2], "w").write(s.replace(old, new, 1))
PY
  if [ "$which" = 1 ]; then build $O/mdiff $O/mut.c runtime/native/sa2v_shadownat2.c; else build $O/mdiff runtime/native/sa2v_shadownat.c $O/mut.c; fi
  rc=0; SHN_ONLY=$fi $O/mdiff 300 > $O/mut$k.log 2>&1 || rc=$?
  if [ $rc = 0 ]; then echo "MUTANT $k SURVIVED (test not sensitive): $old -> $new"; fail=1
  else echo "mutant $k detected (exit $rc): $(grep -E 'differ|never reached' $O/mut$k.log | grep -vE '^0x4.*: PC24 [0-9]+ cases, 0 differ; PC53 [0-9]+ cases, 0 differ' | head -1 | cut -c1-140)"; fi
done <<'MUT'
2|2|cmpcc(t8, t7)|cmpcc(t7, t8)
2|2|eax = 0u;|eax = 1u;
2|2|const double t11 = -x[0];|const double t11 = x[0];
2|2|(0x267056cu)|(0x2670568u)
2|2|stf((gp(g, esp) + 0x4), (float)t3);|stf((gp(g, esp) + 0x8), (float)t3);
1|0|src += 0x1C;|src += 0x18;
1|0|if (mode == 0) {|if (mode == 1) {
1|1|off += 0x0Cu;|off += 0x10u;
1|1|r.esi += 6;|r.esi += 4;
MUT
rm -f $O/mut.c $O/mdiff $O/mdiff.n1.o $O/mdiff.n2.o
exit $fail
