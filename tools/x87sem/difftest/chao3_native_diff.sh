#!/bin/bash
# The native 0x780280 (chao_nat3 bit 1) of runtime/native/sa2v_native_chao.c vs the translated guest function on the host (see chao3_native_diff.c).
# Usage: chao3_native_diff.sh [CASES per control word, default 3000] [1|2 (2 = verify wrapper, MISMATCH lines fail)]   Env: NATIVE_SRC=file
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/chao3_native; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}
SRC=${NATIVE_SRC:-runtime/native/sa2v_native_chao.c}
echo 'void logic_cov(unsigned);' > $O/cov_proto.h
clang -O2 -w -Ibuild/x87sem -Iruntime/native -include $O/cov_proto.h -Dsub_780280=native_780280 -Dtsx_780280=real_780280 -Dsub_56f5c0=native_56f5c0 -Dsub_56ea30=native_56ea30 -Dtsx_56ea30=real_56ea30 -Dsub_56f180=native_56f180 -Dtsx_56f180=real_56f180 -c $SRC -o $O/native.o
clang -O2 -w -Ibuild/x87sem -c runtime/native/sa2v_native_ninja.c -o $O/ninja.o
clang -O1 -w -Ibuild/x87sem tools/x87sem/difftest/chao3_native_diff.c $O/native.o $O/ninja.o $L/boot_780280.sa2v.host.o -Wl,-undefined,dynamic_lookup -o $O/diff
set +e
$O/diff ${1:-3000} ${2:-1} 2> $O/stderr.txt; rc=$?
M=$(grep -c "MISMATCH" $O/stderr.txt)
grep -v MISMATCH $O/stderr.txt | head -5
echo "verify-mode MISMATCH lines: $M"
[ "${2:-1}" = 2 ] && [ "$M" != 0 ] && { echo FAIL; exit 1; }
exit $rc
