#!/bin/bash
# sub_420f10 of runtime/native/sa2v_native_chao.c vs the translated guest function on the host (see rgb565_native_diff.c).
# Usage: rgb565_native_diff.sh [CASES, default 200000] [rgb_nat 1|2, default 1]   Env: NATIVE_SRC=file tests a copy (mutation checks)
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/rgb565; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}
SRC=${NATIVE_SRC:-runtime/native/sa2v_rgb565.c}
clang -O2 -w -Ibuild/x87sem -Iruntime/native -Dsub_420f10=native_420f10 -Dtsx_420f10=real_420f10 -c $SRC -o $O/native.o
clang -O1 -w -Ibuild/x87sem tools/x87sem/difftest/rgb565_native_diff.c $O/native.o $L/boot_420f10.sa2v.host.o -Wl,-undefined,dynamic_lookup -o $O/diff
$O/diff ${1:-200000} ${2:-1}
