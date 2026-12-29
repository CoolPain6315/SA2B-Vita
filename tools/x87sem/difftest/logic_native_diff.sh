#!/bin/bash
# Natives of runtime/native/sa2v_native_logic.c vs the translated guest code on the host (see logic_native_diff.c).
# Usage: logic_native_diff.sh [CASES per function and control word, default 3000]
# Missing translated objects: tools/x87sem/glue/build_batch.sh host LIST
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/logic_native; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}   # SA2V_LIFT_DIR: test against host objects built elsewhere
NAT="427470 4274e0 4275b0 426bf0 427680 427040 868280 868310 868400 8683b0 866de0 867540 867fb0 42d6d0 424350 424fb0 426ba0
  42b5a0 4241e0 495ff0 4f02f0 42bed0 41be30 4479e0"
CALLEES="42aab0 42ac30 8287c0 424ff0 425350 85e770 427090 41fde0 42b400 426e40 426cc0 42bff0 77fbd0"
D=""; OBJS=""
for v in $NAT; do D="$D -Dsub_$v=native_$v"; OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
for v in $CALLEES; do OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
grep -o 'COVX(0x[0-9a-f]*)' runtime/native/sa2v_native_logic.c | sed 's/COVX(\(0x[0-9a-f]*\))/\1u,/' > $O/logic_cov.h
echo 'void logic_cov(unsigned);' > $O/cov_proto.h
clang -O2 -w -Ibuild/x87sem -include $O/cov_proto.h '-DCOVX(a)=logic_cov(a)' -Dcdx_42bed0=native_42bed0 $D -c runtime/native/sa2v_native_logic.c -o $O/native.o
clang -O1 -w -Ibuild/x87sem -I$O tools/x87sem/difftest/logic_native_diff.c $O/native.o $OBJS -o $O/diff
$O/diff ${1:-3000} game-files/steam/sonic2app.exe.unpacked.exe
