#!/bin/bash
# Host differential test of the 0x48C5E0 call memo (coll_memo; see collmemo_diff.c). Usage: collmemo_diff.sh [CASES, default 3000]
# Env NATIVE_SRC=file tests another copy of the natives (mutation checks); SA2V_DT_OUT = the output dir (default build/dt-tick).
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/dt-tick}/collmemo; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}
SRC=${NATIVE_SRC:-runtime/native/sa2v_native_logic2.c}
NAT="426d50 48c5e0 4f0000 47ea90 4273b0 42ba60"
CALLEES="48af70 77f3a0 8287c0 42da00 42db70 8290a0 82c288 8290bd 82c215 82c22c"
D=""; OBJS=""
for v in $NAT; do D="$D -Dsub_$v=native_$v"; OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
for v in $CALLEES; do OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
grep -o 'COVX(0x[0-9a-f]*)' $SRC | sed 's/COVX(\(0x[0-9a-f]*\))/\1u,/' > $O/logic2_cov.h
echo 'void logic_cov(unsigned); void f48_stat(int);' > $O/cov_proto.h
clang -O2 -w -Ibuild/x87sem -include $O/cov_proto.h '-DCOVX(a)=logic_cov(a)' '-DF48_STAT(k)=f48_stat(k)' $D -c $SRC -o $O/native.o
clang -O1 -w -DREAL_CISQRT -Ibuild/x87sem -I$O -Itools/x87sem/difftest tools/x87sem/difftest/collmemo_diff.c $O/native.o $OBJS -o $O/memodiff
$O/memodiff ${1:-3000}
