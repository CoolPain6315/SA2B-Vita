#!/bin/bash
# Native reverb network vs the translated guest code on the host (see cri_native_diff.c). Usage: cri_native_diff.sh [CALLS]
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/cri_native; mkdir -p $O
for MODE in exact float; do
  X=""; [ $MODE = exact ] && X=-DSA2V_CRI_EXACT
  clang -O2 -w -Ibuild/x87sem $X -Dsub_843460=native_843460 -Dsub_832d40=native_832d40 -c runtime/native/sa2v_native_cri.c -o $O/native.o
  clang -O1 -w -Ibuild/x87sem tools/x87sem/difftest/cri_native_diff.c $O/native.o \
    ${SA2V_LIFT_DIR:-build/x87sem/lift}/boot_843460.sa2v.host.o ${SA2V_LIFT_DIR:-build/x87sem/lift}/boot_843400.sa2v.host.o ${SA2V_LIFT_DIR:-build/x87sem/lift}/boot_842500.sa2v.host.o ${SA2V_LIFT_DIR:-build/x87sem/lift}/boot_832d40.sa2v.host.o -o $O/diff
  echo "== $MODE (exact: must be bit-identical at CW 27f; float: relative error under 1e-4)"
  $O/diff ${1:-20000} 27f
  if [ $MODE = exact ]; then $O/diff ${1:-20000} 7f; fi
done
