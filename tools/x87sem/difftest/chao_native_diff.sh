#!/bin/bash
# The native of runtime/native/sa2v_native_chao.c vs the translated guest code on the host (see chao_native_diff.c).
# Usage: chao_native_diff.sh [CASES per control word, default 3000] [chao_nat 0/1/2, default 0]
# Env: SA2V_LIFT_DIR=DIR host objects (boot_<va>.sa2v.host.o; default build/x87sem/lift), SA2V_DT_OUT=DIR,
#      NATIVE_SRC=file tests another copy of the native.
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/chao_native; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}
SRC=${NATIVE_SRC:-runtime/native/sa2v_native_chao.c}
sed -n '/void body_56f5c0(/,/^void \*sub_56f5c0(/p' $SRC | grep -o 'COVX(0x[0-9A-Fa-f]*)' | sed 's/COVX(\(0x[0-9A-Fa-f]*\))/\1u,/' | sort -u > $O/chao_cov.h
echo 'void logic_cov(unsigned);' > $O/cov_proto.h
clang -O2 -w -Ibuild/x87sem -Iruntime/native -include $O/cov_proto.h '-DCOVX(a)=logic_cov(a)' -Dsub_56f5c0=native_56f5c0 -Dsub_56f180=native_56f180 -Dtsx_56f180=real_56f180 -Dsub_56ea30=native_56ea30 -Dtsx_56ea30=real_56ea30 -Dsub_780280=native_780280 -Dtsx_780280=real_780280 -DSA2V_HOST_CHAOPROF -c $SRC -o $O/native.o
clang -O1 -w -Ibuild/x87sem -I$O tools/x87sem/difftest/chao_native_diff.c $O/native.o $L/boot_56f5c0.sa2v.host.o $L/boot_56faf5.sa2v.host.o $L/boot_56fb07.sa2v.host.o -o $O/diff
$O/diff ${1:-3000} game-files/steam/sonic2app.exe.unpacked.exe ${2:-0}
