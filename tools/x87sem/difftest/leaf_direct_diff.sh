#!/bin/bash
# P4-C direct matrix leaves (runtime/native/sa2v_leafdirect.h, run.cfg leaf_inline=1) vs the translated leaves on the host
# (see leaf_direct_diff.c). Mutants (LFD_MUTANT=1..3 in the header) must FAIL.
# Usage: leaf_direct_diff.sh [CASES per leaf and CW, default 20000] [MUTANT, default 0]
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/leaf_direct${2:+_m$2}; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}
OBJS=""; for v in 426cc0 426e40 426d50 4273b0 427470 4274e0 4275b0 427680 42aab0 42ac30; do OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
# the reference for 0x426CC0 / 0x426E40: the hand natives (renamed; their other definitions are never called here)
clang -O2 -w -Ibuild/x87sem -Dsub_426cc0=nat_426cc0 -c runtime/native/sa2v_native_ninja.c -o $O/ninja.o
clang -O2 -w -Ibuild/x87sem -Dsub_426e40=nat_426e40 -Dsub_42aab0=nat2_42aab0 -Dsub_42ac30=nat2_42ac30 -c runtime/native/sa2v_native_ninja2.c -o $O/ninja2.o
clang -O2 -Wall -Wextra -Wno-unused-function -ffp-contract=off -Ibuild/x87sem -Iruntime/native -DLFD_MUTANT=${2:-0} \
  tools/x87sem/difftest/leaf_direct_diff.c $O/ninja.o $O/ninja2.o $OBJS -Wl,-undefined,dynamic_lookup -o $O/diff
$O/diff ${1:-20000} game-files/steam/sonic2app.exe.unpacked.exe
