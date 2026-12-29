#!/bin/bash
# x87 slot layout proof (tools/x87sem/x87_layout.py): the same translated leaf functions built with Remill's layout and with
# SA2V_X87_LAYOUT=fx must give byte-identical layout-neutral results on the same generated cases (layout_diff.c).
#   tools/x87sem/difftest/layout_diff.sh BASEDIR FXDIR OUTDIR [N=300] [SEED=1]
# BASEDIR / FXDIR: host objects boot_X.sa2v.host.o of the same functions (pipeline_batch.py host, without / with
# SA2V_X87_LAYOUT=fx). A function is tested when it is present in both dirs and its objects differ. Its sub_ callees are
# stubs that end the case at the call (layout_diff.c sa2v_stop_hook): the record then holds the state at the call.
# Writes OUTDIR/summary.txt: one line per function (SAME / SAME-PREFIX(k) / DIFF / NO-RECORDS / BUILD-FAIL, cases, faults).
set -e
export LD_ALLMEM=${LD_ALLMEM-1}   # default: the whole guest space readable/writable (layout_diff.c), so wild pointers do not end a case early
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"; cd "$ROOT"
BASE=$1; FX=$2; OUT=$3; N=${4:-300}; SEED=${5:-1}; mkdir -p "$OUT"
EXE=game-files/steam/sonic2app.exe.unpacked.exe
SRC="tools/x87sem/difftest/layout_diff.c tools/x87sem/difftest/rt.c research/OpenSA2/tools/s8/f80_shims_double.c tools/x87sem/runtime/sa2v_x87_rt.c"
: > "$OUT/summary.txt"
one() {
  O=$1; b=$(basename "$O"); X=${b#boot_}; X=${X%.sa2v.host.o}
  [ -f "$FX/$b" ] || return 0
  cmp -s "$O" "$FX/$b" && return 0   # byte-identical objects: the function never touches an x87 slot
  # callee stubs: each sub_ the function calls directly ends the case with its own VA as the stop target
  nm -u "$O" | awk '$NF ~ /^_sub_[0-9a-f]+$/ {print substr($NF, 2)}' | sort -u | awk '{printf "void sa2v_stop_hook(int, unsigned);\nvoid *%s(void *s, unsigned pc, void *m) { sa2v_stop_hook(5, 0x%s); return m; }\n", $1, substr($1, 5)}' > "$OUT/$X.stubs.c"
  ok=1
  clang -O1 -w -DLIFTED_FN=sub_$X -DLIFTED_VA=0x$X -include build/x87sem/offsets_host.h -I research/OpenSA2/runtime \
    -o "$OUT/run_$X.base" $SRC "$OUT/$X.stubs.c" "$O" 2> "$OUT/$X.build.log" || ok=0
  clang -O1 -w -DLIFTED_FN=sub_$X -DLIFTED_VA=0x$X -include tools/x87sem/x87fx/offsets_host.h -I research/OpenSA2/runtime \
    -o "$OUT/run_$X.fx" $SRC "$OUT/$X.stubs.c" "$FX/$b" 2>> "$OUT/$X.build.log" || ok=0
  if [ $ok = 0 ]; then echo "$X BUILD-FAIL" >> "$OUT/summary.txt"; return 0; fi
  r1=$(perl -e 'alarm 120; exec @ARGV' "$OUT/run_$X.base" $EXE $N $SEED "$OUT/$X.base.bin" 2>&1 || true)
  r2=$(perl -e 'alarm 120; exec @ARGV' "$OUT/run_$X.fx" $EXE $N $SEED "$OUT/$X.fx.bin" 2>&1 || true)
  # a run the time limit ended (no summary line) compares on the whole records both runs finished (184 bytes each)
  a=$(stat -f %z "$OUT/$X.base.bin" 2>/dev/null || echo 0); b=$(stat -f %z "$OUT/$X.fx.bin" 2>/dev/null || echo 0)
  m=$(( (a < b ? a : b) / 184 * 184 ))
  # (head -c, not BSD cmp -n: that reported EOF inside the bound)
  if [ $m = 0 ]; then s=NO-RECORDS
  elif cmp -s <(head -c $m "$OUT/$X.base.bin") <(head -c $m "$OUT/$X.fx.bin"); then s=SAME; else s=DIFF; fi
  [ $s = SAME ] && [ $a != $b ] && s="SAME-PREFIX($((m / 184)))"
  echo "$X $s base: $r1 | fx: $r2" >> "$OUT/summary.txt"
  rm -f "$OUT/run_$X.base" "$OUT/run_$X.fx" "$OUT/$X.stubs.c"
  if [ $s = SAME ]; then rm -f "$OUT/$X.base.bin" "$OUT/$X.fx.bin" "$OUT/$X.build.log"; fi
}
export -f one; export BASE FX OUT N SEED EXE SRC
ls "$BASE"/boot_*.sa2v.host.o | xargs -P${JOBS:-4} -n1 bash -c 'one "$0"'
echo "$(grep -c ' SAME' "$OUT/summary.txt") SAME (incl. $(grep -c SAME-PREFIX "$OUT/summary.txt") time-limited prefixes), $(grep -c ' DIFF ' "$OUT/summary.txt") DIFF, $(grep -c BUILD-FAIL "$OUT/summary.txt") BUILD-FAIL, $(grep -c ' NO-RECORDS ' "$OUT/summary.txt") NO-RECORDS (no case finished: 120 s limit or a harness exit)"
