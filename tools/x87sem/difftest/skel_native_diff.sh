#!/bin/bash
# The native tree walk of runtime/native/sa2v_skelnat.c (P4-A, run.cfg skel_nat=1) vs the translated 0x782420 and its
# translated callees on the host (see skel_native_diff.c). Mutants (SKN_MUTANT=1..4 in sa2v_skelnat.c) must FAIL.
# Usage: skel_native_diff.sh [CASES, default 3000] [MUTANT, default 0]
# Env: SA2V_LIFT_DIR=DIR host objects (default build/x87sem/lift), SA2V_DT_OUT=DIR (default build/x87sem/difftest)
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/skel_native${2:+_m$2}; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}
OBJS=""
for v in 782420 781a20 781b10 784b50 427750 426e40 427470 4275b0 4274e0 427680 7827f0 782840 782890 7828e0 405220 \
         42ddf0 42e020 42de70 42df60 42def0 42dd90 42c2c0 42aab0 42ac30 8287c0 426ba0 427970 42f810 \
         8290a0 82c288 8290bd 82c215 82c22c; do OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
clang -O2 -Wall -Wextra -ffp-contract=off -Ibuild/x87sem -DSKN_NO_SUB -Dtsx_782420=sub_782420 -DSKN_MUTANT=${2:-0} \
  -c runtime/native/sa2v_skelnat.c -o $O/native.o
clang -O1 -w -Ibuild/x87sem tools/x87sem/difftest/skel_native_diff.c $O/native.o $OBJS -o $O/diff
$O/diff ${1:-3000} game-files/steam/sonic2app.exe.unpacked.exe
