#!/bin/bash
# Natives of runtime/native/sa2v_native_logic3.c vs the translated guest code on the host (see logic3_native_diff.c).
# Usage: logic3_native_diff.sh [CASES per function and control word, default 3000]
# Env: SA2V_LIFT_DIR=DIR the current-pass host objects (boot_<va>.sa2v.host.o; default build/x87sem/lift, which may be
#      stale: build fresh ones with tools/x87sem/pipeline_batch.py host, see BUILD_AND_TEST.md), SA2V_DT_OUT=DIR,
#      NATIVE_SRC=file tests another copy of the natives (mutation checks).
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/logic3_native; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}
SRC=${NATIVE_SRC:-runtime/native/sa2v_native_logic3.c}
NAT="485850 5e3d90 48baf0"
CALLEES="774340 77fbd0 77fc30 8290a0 82c288 8290bd 82c215 82c22c"   # real translated callees shared by both sides
D=""; OBJS=""
for v in $NAT; do D="$D -Dsub_$v=native_$v"; OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
for v in $CALLEES; do OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
grep -o 'COVX(0x[0-9A-Fa-f]*)' $SRC | sed 's/COVX(\(0x[0-9A-Fa-f]*\))/\1u,/' | sort -u > $O/logic3_cov.h
echo 'void logic_cov(unsigned);' > $O/cov_proto.h
clang -O2 -w -Ibuild/x87sem -Iruntime/native -include $O/cov_proto.h '-DCOVX(a)=logic_cov(a)' $D -c $SRC -o $O/native.o
clang -O1 -w -Ibuild/x87sem -I$O tools/x87sem/difftest/logic3_native_diff.c $O/native.o $OBJS -o $O/diff
$O/diff ${1:-3000} game-files/steam/sonic2app.exe.unpacked.exe
