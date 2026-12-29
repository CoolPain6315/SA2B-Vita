#!/bin/bash
# CRI ADX stop-and-wait native (runtime/native/sa2v_cri_stopwait.c) vs the translated 0x7CDBB0 on the host
# (see cri_stopwait_diff.c). Usage: cri_stopwait_diff.sh [CASES]
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/cri_stopwait; mkdir -p $O
clang -O2 -Wall -Wextra -Ibuild/x87sem -Iruntime/native -Iruntime/platform -include build/x87sem/offsets_host.h \
  -Dsub_7cdbb0=native_7cdbb0 -c runtime/native/sa2v_cri_stopwait.c -o $O/native.o
clang -O1 -Wall -Ibuild/x87sem tools/x87sem/difftest/cri_stopwait_diff.c $O/native.o \
  ${SA2V_LIFT_DIR:-build/x87sem/lift}/boot_7cdbb0.sa2v.host.o -o $O/diff
$O/diff ${1:-20000}
