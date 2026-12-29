#!/bin/bash
# Replay of real Chao-garden 0x48C5E0 calls (see coll_replay.c): translated vs the native vs git HEAD's native, compared
# and timed on the host. The dump comes from the host instrumented harness (build/coll-host, SA2V_COLL_DUMP); game data,
# never in git.
# Usage: coll_replay.sh [DUMP (default build/coll-host/dump1.bin)] [REPS (default 5)]   Env OLD_REV=rev (default HEAD).
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/coll_replay; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}
NAT="426d50 48c5e0 4f0000 47ea90 4273b0 42ba60"
CALLEES="48af70 77f3a0 8287c0 42da00 42db70 8290a0 82c288 8290bd 82c215 82c22c"
DN=""; DO="-Dsa2v_native_logic2_calls=old_logic2_calls"; OBJS=""
for v in $NAT; do DN="$DN -Dsub_$v=native_$v"; DO="$DO -Dsub_$v=old_$v"; OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
for v in $CALLEES; do OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
git show ${OLD_REV:-HEAD}:runtime/native/sa2v_native_logic2.c > runtime/native/.coll_replay_old.c
trap 'rm -f runtime/native/.coll_replay_old.c' EXIT
echo 0x48c5e0u, > $O/logic2_cov.h
echo 'void f48_stat(int);' > $O/proto.h
clang -O2 -w -Ibuild/x87sem -include $O/proto.h '-DF48_STAT(k)=f48_stat(k)' $DN -c runtime/native/sa2v_native_logic2.c -o $O/native.o
clang -O2 -w -Ibuild/x87sem $DO -c runtime/native/.coll_replay_old.c -o $O/old.o
clang -O1 -w -DREAL_CISQRT -Ibuild/x87sem -I$O -Itools/x87sem/difftest tools/x87sem/difftest/coll_replay.c $O/native.o $O/old.o $OBJS -o $O/replay
$O/replay ${1:-build/coll-host/dump1.bin} ${2:-5}
