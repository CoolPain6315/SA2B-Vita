#!/bin/bash
# CRI wait loops 0x7C4230 / 0x7CDD00 native (runtime/native/sa2v_cri_stopwait.c) vs translated on the host
# (see cri_waits_diff.c). Usage: cri_waits_diff.sh [CASES]
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/cri_waits; mkdir -p $O
clang -O2 -Wall -Wextra -Ibuild/x87sem -Iruntime/native -Iruntime/platform -include build/x87sem/offsets_host.h \
  -Dsub_7c4230=native_7c4230 -Dsub_7cdd00=native_7cdd00 -c runtime/native/sa2v_cri_stopwait.c -o $O/native.o
L=${SA2V_LIFT_DIR:-build/x87sem/lift}
clang -O1 -Wall -Ibuild/x87sem tools/x87sem/difftest/cri_waits_diff.c $O/native.o $L/boot_7c4230.sa2v.host.o $L/boot_7cdd00.sa2v.host.o -o $O/diff
$O/diff ${1:-20000}
