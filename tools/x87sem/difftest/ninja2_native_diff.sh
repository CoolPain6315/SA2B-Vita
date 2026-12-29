#!/bin/bash
# Native Ninja functions (runtime/native/sa2v_native_ninja2.c) vs the translated guest code on the host
# (see ninja2_native_diff.c). Argument: cases per function and control word (default 3000).
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/ninja2_native; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}   # SA2V_LIFT_DIR: test against host objects built elsewhere
D="-Dcdx_42e1e0=native_42e1e0 -Dcdx_42e750=native_42e750"; for f in 42ed60 42ecd0 42c2c0 426e40 42e1e0 424ff0 42e750 41bcf0 42d190 42ddf0 41c790 42d500 42def0 420480 424480 42aab0 42da00 41fa60 5fa060 41c8a0 421240 42bdb0 41bad0 488340 42b400 4926d0 41f620 488630 48c290 47d160 48ce40 492970; do D="$D -Dsub_$f=native_$f"; done
clang -O2 -w -Ibuild/x87sem $D -DNINJA2_DIFFTEST_NO_CAD0 -c runtime/native/sa2v_native_ninja2.c -o $O/native.o
# REAL_CISQRT: _CIsqrt and its CRT helpers linked translated on both sides (the natives inline its direct path)
clang -O1 -w -DREAL_CISQRT -Ibuild/x87sem tools/x87sem/difftest/ninja2_native_diff.c $O/native.o \
  $L/boot_8290a0.sa2v.host.o $L/boot_82c288.sa2v.host.o $L/boot_8290bd.sa2v.host.o $L/boot_82c215.sa2v.host.o $L/boot_82c22c.sa2v.host.o \
  $L/boot_42ed60.sa2v.host.o $L/boot_42ecd0.sa2v.host.o $L/boot_42c2c0.sa2v.host.o $L/boot_426e40.sa2v.host.o \
  $L/boot_42e1e0.sa2v.host.o $L/boot_426cc0.sa2v.host.o $L/boot_41bcf0.sa2v.host.o $L/boot_424ff0.sa2v.host.o $L/boot_425350.sa2v.host.o \
  $L/boot_42e750.sa2v.host.o $L/boot_42d190.sa2v.host.o $L/boot_42ddf0.sa2v.host.o $L/boot_42e440.sa2v.host.o $L/boot_42f4f0.sa2v.host.o \
  $L/boot_41c790.sa2v.host.o $L/boot_421240.sa2v.host.o $L/boot_42d500.sa2v.host.o \
  $L/boot_42def0.sa2v.host.o $L/boot_420480.sa2v.host.o $L/boot_424480.sa2v.host.o $L/boot_42aab0.sa2v.host.o $L/boot_8287c0.sa2v.host.o $L/boot_424fb0.sa2v.host.o \
  $L/boot_42da00.sa2v.host.o $L/boot_41fa60.sa2v.host.o $L/boot_5fa060.sa2v.host.o \
  $L/boot_41c8a0.sa2v.host.o $L/boot_42bdb0.sa2v.host.o $L/boot_41bad0.sa2v.host.o $L/boot_488340.sa2v.host.o \
  $L/boot_42b400.sa2v.host.o $L/boot_4926d0.sa2v.host.o $L/boot_41f620.sa2v.host.o $L/boot_488630.sa2v.host.o \
  $L/boot_48c290.sa2v.host.o $L/boot_48af70.sa2v.host.o $L/boot_77f3a0.sa2v.host.o \
  $L/boot_47d160.sa2v.host.o $L/boot_4274e0.sa2v.host.o $L/boot_4275b0.sa2v.host.o $L/boot_427680.sa2v.host.o $L/boot_42ac30.sa2v.host.o \
  $L/boot_492970.sa2v.host.o $L/boot_42f770.sa2v.host.o $L/boot_429710.sa2v.host.o $L/boot_427470.sa2v.host.o $L/boot_48ce40.sa2v.host.o $L/boot_77fc30.sa2v.host.o $L/boot_426d50.sa2v.host.o $L/boot_427040.sa2v.host.o $L/boot_426ba0.sa2v.host.o $L/boot_426bf0.sa2v.host.o -o $O/diff
rc=0; $O/diff ${1:-3000} || rc=1
# 0x42CAD0 in its own binary: its strip-drawing callees (0x42E1E0, 0x42E750, 0x424480) become recording fakes there
clang -O2 -w -Ibuild/x87sem -DNINJA2_DIFFTEST_FAKE_DRAW -Dsub_42cad0=native_42cad0 -c runtime/native/sa2v_native_ninja2.c -o $O/native_cad0.o
clang -O1 -w -Ibuild/x87sem -DT42CAD0 tools/x87sem/difftest/ninja2_native_diff.c $O/native_cad0.o $L/boot_42cad0.sa2v.host.o \
  $L/boot_426cc0.sa2v.host.o $L/boot_42e440.sa2v.host.o $L/boot_42f4f0.sa2v.host.o $L/boot_8287c0.sa2v.host.o $L/boot_424fb0.sa2v.host.o \
  $L/boot_48af70.sa2v.host.o $L/boot_77f3a0.sa2v.host.o $L/boot_4274e0.sa2v.host.o $L/boot_4275b0.sa2v.host.o $L/boot_427680.sa2v.host.o $L/boot_42ac30.sa2v.host.o $L/boot_77fc30.sa2v.host.o $L/boot_426d50.sa2v.host.o $L/boot_427040.sa2v.host.o $L/boot_426ba0.sa2v.host.o $L/boot_426bf0.sa2v.host.o $L/boot_425350.sa2v.host.o $L/boot_427470.sa2v.host.o $L/boot_42f770.sa2v.host.o $L/boot_429710.sa2v.host.o -o $O/diff_cad0
$O/diff_cad0 ${1:-3000} || rc=1
exit $rc
