#!/bin/bash
# Natives of runtime/native/sa2v_native_logic2.c vs the translated guest code on the host (see logic2_native_diff.c).
# Usage: logic2_native_diff.sh [CASES per function and control word, default 3000]
# Env NATIVE_SRC=file tests another copy of the natives (mutation checks).
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/logic2_native; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}   # SA2V_LIFT_DIR: test against host objects built elsewhere
SRC=${NATIVE_SRC:-runtime/native/sa2v_native_logic2.c}
NAT="426d50 48c5e0 4f0000 47ea90 4273b0 42ba60"
CALLEES="48af70 77f3a0 8287c0 42da00 42db70 8290a0 82c288 8290bd 82c215 82c22c"   # _CIsqrt real on both sides (REAL_CISQRT)
D=""; OBJS=""
for v in $NAT; do D="$D -Dsub_$v=native_$v"; OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
for v in $CALLEES; do OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
grep -o 'COVX(0x[0-9a-f]*)' $SRC | sed 's/COVX(\(0x[0-9a-f]*\))/\1u,/' > $O/logic2_cov.h
echo 'void logic_cov(unsigned); void f48_stat(int);' > $O/cov_proto.h
clang -O2 -w -Ibuild/x87sem -include $O/cov_proto.h '-DCOVX(a)=logic_cov(a)' '-DF48_STAT(k)=f48_stat(k)' $D -c $SRC -o $O/native.o
clang -O1 -w -DREAL_CISQRT -Ibuild/x87sem -I$O tools/x87sem/difftest/logic2_native_diff.c $O/native.o $OBJS -o $O/diff
$O/diff ${1:-3000} game-files/steam/sonic2app.exe.unpacked.exe
