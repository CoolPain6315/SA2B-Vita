#!/bin/bash
# Differential test of one translated SA2 function against the real x87 running the game's own code.
# Usage: tools/x87sem/difftest/run.sh SEMANTICS_DIR FUNC N [SEED]
#   SEMANTICS_DIR: build/x87sem/stock (Remill's own x87) or build/x87sem/sa2v (ours); FUNC: see cases.py SPECS
# Steps: lift with that semantics -> OpenSA2 passes + cleanup -> compile for this Mac -> run cases;
#        run the same cases natively on the VM's real x87 (ref32) -> compare bit for bit.
set -e
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"; cd "$ROOT"
SEM="$1"; FUNC="$2"; N="$3"; SEED="${4:-1}"; TAG="$(basename "$SEM")"
D=build/x87sem/difftest; mkdir -p $D
VA=$(python3 -I -c "import sys; sys.path.insert(0,'tools/x87sem/difftest'); import cases; print(hex(cases.spec('$FUNC')[0]))")
SYM=sub_$(printf '%x' $VA)
EXE=game-files/steam/sonic2app.exe.unpacked.exe
tools/x87sem/lift.sh "$SEM" "$VA" "$FUNC" ${LIFT_BYTES:-0x600} >/dev/null
tools/x87sem/pipeline.sh build/x87sem/lift/$FUNC.$TAG.ll build/x87sem/lift/$FUNC.$TAG host | grep -v '^{'
SHIMS=research/OpenSA2/tools/s8/f80_shims_double.c
PHYS=""; [ "$TAG" = sa2v ] && PHYS="-DSA2V_PHYS_ST"
# Non-leaf tests: CALLEES="0xVA[:BYTES] ..." lifts each callee too and links a dispatcher for the calls.
EXTRA=""
if [ -n "$CALLEES" ]; then
  HOOK=$D/hook_$FUNC.c
  echo '#include <stdint.h>' > $HOOK
  CASES=""
  for C in $CALLEES; do
    CVA=${C%%:*}; CB=${C#*:}; [ "$CB" = "$C" ] && CB=0x600
    CN=callee_$(printf '%08X' $CVA)
    tools/x87sem/lift.sh "$SEM" "$CVA" "$CN" $CB >/dev/null
    tools/x87sem/pipeline.sh build/x87sem/lift/$CN.$TAG.ll build/x87sem/lift/$CN.$TAG host | grep -v '^{'
    CS=sub_$(printf '%x' $CVA)
    echo "void *$CS(void *, uint32_t, void *);" >> $HOOK
    CASES="$CASES    case $CVA: return $CS(s, pc, m);\n"
    EXTRA="$EXTRA build/x87sem/lift/$CN.$TAG.host.o"
  done
  printf 'void *sa2v_call_hook(void *s, uint32_t pc, void *m, int *handled) {\n  *handled = 1;\n  switch (pc) {\n%b    default: *handled = 0; return m;\n  }\n}\n' "$CASES" >> $HOOK
  EXTRA="$EXTRA $HOOK"
fi
clang -O1 -w $PHYS -DLIFTED_FN=$SYM -include build/x87sem/offsets_host.h -I research/OpenSA2/runtime \
  -o $D/run_$FUNC.$TAG tools/x87sem/difftest/lifted_run.c tools/x87sem/difftest/rt.c build/x87sem/lift/$FUNC.$TAG.host.o $EXTRA $SHIMS tools/x87sem/runtime/sa2v_x87_rt.c
python3 -I tools/x87sem/difftest/cases.py gen $FUNC $N $SEED $D/$FUNC.cases.bin
perl -e 'alarm 120; exec @ARGV' $D/run_$FUNC.$TAG $EXE $D/$FUNC.cases.bin $D/$FUNC.$TAG.got.bin
if [ ! -f $D/ref32 ] || [ tools/x87sem/difftest/ref32.c -nt $D/ref32 ]; then
  docker run --rm -v "$ROOT:/p" sa2v-remill gcc -m32 -O1 -no-pie -fno-pic -o /p/$D/ref32 /p/tools/x87sem/difftest/ref32.c
fi
REF=ref32
if [[ "$FUNC" == syn_* ]]; then   # synthetic snippets: 64-bit oracle (evidence/x87sem-oracle-01)
  REF=ref64
  if [ ! -f $D/ref64 ] || [ tools/x87sem/difftest/ref64.c -nt $D/ref64 ]; then
    docker run --rm -v "$ROOT:/p" sa2v-remill gcc -O1 -w -no-pie -fno-pic -o /p/$D/ref64 /p/tools/x87sem/difftest/ref64.c
  fi
fi
# The reference must run on the real x87: Colima registers QEMU for 32-bit binaries (binfmt_misc qemu-i386), and
# QEMU's x87 emulation differs (it rounded FLD m64 under PC24). Refuse to run if that handler is enabled; turn it off
# with: colima ssh -- sh -c 'echo 0 | sudo tee /proc/sys/fs/binfmt_misc/qemu-i386'  (resets when the VM restarts).
docker run --rm -v "$ROOT:/p" -w /p sa2v-remill sh -c \
  "if grep -qx enabled /proc/sys/fs/binfmt_misc/qemu-i386 2>/dev/null; then echo 'ref: qemu-i386 binfmt is enabled; the reference would be emulated' >&2; exit 97; fi; timeout 60 $D/$REF $EXE $D/$FUNC.cases.bin $D/$FUNC.ref.bin"
python3 -I tools/x87sem/difftest/cases.py cmp $FUNC $D/$FUNC.cases.bin $D/$FUNC.ref.bin $D/$FUNC.$TAG.got.bin
