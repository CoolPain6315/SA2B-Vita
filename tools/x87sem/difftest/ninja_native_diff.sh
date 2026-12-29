#!/bin/bash
# Native Ninja vertex code vs the translated guest code on the host (see ninja_native_diff.c).
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/ninja_native; mkdir -p $O
clang -O2 -w -Ibuild/x87sem -Dsub_426cc0=native_426cc0 -Dsub_42e440=native_42e440 -c runtime/native/sa2v_native_ninja.c -o $O/native.o
clang -O1 -w -Ibuild/x87sem tools/x87sem/difftest/ninja_native_diff.c $O/native.o \
  ${SA2V_LIFT_DIR:-build/x87sem/lift}/boot_426cc0.sa2v.host.o ${SA2V_LIFT_DIR:-build/x87sem/lift}/boot_42e440.sa2v.host.o -o $O/diff
$O/diff ${1:-3000}
