#!/bin/bash
# Natives of runtime/native/sa2v_native_logic5.c vs the translated guest code on the host (see logic5_native_diff.c).
# Usage: logic5_native_diff.sh [CASES per function and control word, default 2000]
# Env: SA2V_LIFT_DIR=DIR host objects (boot_<va>.sa2v.host.o; default build/x87sem/lift), SA2V_DT_OUT=DIR,
#      NATIVE_SRC=file tests another copy of the natives.
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/logic5_native; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}
SRC=${NATIVE_SRC:-runtime/native/sa2v_native_logic5.c}
NAT="47e6c0 47e960 48af70 839fc0 488c80"
D=""; OBJS=""
for v in $NAT; do D="$D -Dsub_$v=native_$v"; OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
grep -o 'COVX(0x[0-9A-Fa-f]*)' $SRC | sed 's/COVX(\(0x[0-9A-Fa-f]*\))/\1u,/' | sort -u > $O/logic5_cov.h
echo 'void logic_cov(unsigned);' > $O/cov_proto.h
clang -O2 -w -Ibuild/x87sem -Iruntime/native -include $O/cov_proto.h '-DCOVX(a)=logic_cov(a)' $D -c $SRC -o $O/native.o
clang -O1 -w -Ibuild/x87sem -I$O tools/x87sem/difftest/logic5_native_diff.c $O/native.o $OBJS -o $O/diff
$O/diff ${1:-2000} game-files/steam/sonic2app.exe.unpacked.exe
