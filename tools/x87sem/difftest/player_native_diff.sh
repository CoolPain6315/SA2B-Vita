#!/bin/bash
# The natives of runtime/native/sa2v_native_player.c vs the translated guest code on the host (see player_native_diff.c).
# Usage: player_native_diff.sh [CASES per function and control word, default 300]
# Env: SA2V_LIFT_DIR=DIR host objects (boot_<va>.sa2v.host.o; default build/x87sem/lift), SA2V_DT_OUT=DIR,
#      PLAYER_CFLAGS=-DSA2V_PLAYER_FASTR (the fast PC24 variant; test it against lean host objects built with SA2V_PC24_CHECK=fast).
# Missing translated objects: tools/x87sem/glue/build_batch.sh host LIST
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/player_native; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}
SRC=runtime/native/sa2v_native_player.c
NAT="71eaa0 42c730 42c3f0 427750 781a20 781b10 784b50 42d340 725c70 77f3a0 77fc30"
# the tail of 0x42C3F0, _CIsqrt and its CRT helpers (translated on both sides' paths; the native's own direct path for
# 0x8290A0 is compared against the translated _CIsqrt)
CALLEES="41f4e0 8290a0 82c288 8290bd 82c215 82c22c"
OBJS=""
for v in $NAT $CALLEES; do OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
# only the definitions are renamed (the natives' calls to each other go to the translated objects, as the translated side's do)
sed 's/^void \*sub_\([0-9a-f]*\)(void \*state, uint32_t pc, void \*memory) {/void *native_\1(void *state, uint32_t pc, void *memory) {/' $SRC > $O/native_src.c
[ "$(grep -c '^void \*native_' $O/native_src.c)" = 11 ] || { echo "rename failed"; exit 1; }
grep -o 'COVX(0x[0-9a-f]*)' $SRC | sed 's/COVX(\(0x[0-9a-f]*\))/\1u,/' | sort -u > $O/player_cov.h
cp build/x87sem/x86c/player/player_globals.h $O/player_globals.h
echo 'void player_cov(unsigned);' > $O/cov_proto.h
clang -O2 -w $PLAYER_CFLAGS -Ibuild/x87sem -Iruntime/native -include $O/cov_proto.h '-DCOVX(a)=player_cov(a)' -c $O/native_src.c -o $O/native.o
clang -O1 -w -Ibuild/x87sem -I$O tools/x87sem/difftest/player_native_diff.c $O/native.o $OBJS -o $O/diff
$O/diff ${1:-300} game-files/steam/sonic2app.exe.unpacked.exe
