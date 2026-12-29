#!/bin/bash
# Run a translated SA2 function on the host through the translator glue and the real runtime, translating every
# function it calls on demand: run, and when the glue traps "call/jump to 0xX: no translated function there", lift X
# and run again. A first step towards whole-program translation driven by actual execution.
# Usage: tools/x87sem/glue/boot.sh ENTRY_VA OUTDIR [MAX_ROUNDS] [EBX ECX EDX ESI EDI]
# (env LIFT_JT=build/x87sem/jt/tables.json: jump-table owners are lifted with their labels inside; see lift.sh)
set -e
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"; cd "$ROOT"
if [ "$1" = "--fix" ]; then   # internal: prepare a freshly lifted module for linking
  # a jump-table owner lifted from its stub (LIFT_JT, see lift.sh): merge declarations with the stub as the entry,
  # then rename it to the real entry and keep table dispatch inside the function (tools/x87sem/jt_dispatch.py)
  VA=$2; N=boot_${VA#0x}; J=build/x87sem/lift/$N.jt.json
  if [ -f $J ]; then
    python3 -I tools/x87sem/jt_dispatch.py --preserve-entry build/x87sem/lift/$N.sa2v.ll $J
    python3 -I tools/x87sem/glue/fix_module.py build/x87sem/lift/$N.sa2v.ll $(python3 -I -c "import json; print(json.load(open('$J'))['stub'])")
    python3 -I tools/x87sem/jt_dispatch.py build/x87sem/lift/$N.sa2v.ll $J > build/x87sem/lift/$N.jt.out
  else
    python3 -I tools/x87sem/glue/fix_module.py build/x87sem/lift/$N.sa2v.ll $VA
  fi
  exit 0
fi
if [ "$1" = "--one" ]; then   # internal: translate one function (used in parallel by the main loop)
  VA=$2; N=boot_${VA#0x}
  if [ -f build/x87sem/lift/$N.sa2v.ll.gz ]; then gunzip -f build/x87sem/lift/$N.sa2v.ll.gz   # already lifted and fixed
  else
    LIFT_BEFORE=${BOOT_BEFORE:-0x4000} tools/x87sem/lift.sh build/x87sem/sa2v $VA $N ${BOOT_WINDOW:-0xF000} >/dev/null 2>&1 || exit 0
    "$0" --fix $VA
  fi
  tools/x87sem/pipeline.sh build/x87sem/lift/$N.sa2v.ll build/x87sem/lift/$N.sa2v host >/dev/null 2>&1 || true
  # keep only the object (~1 MB of IR per function would fill the disk over thousands of functions)
  B=build/x87sem/lift/$N.sa2v
  # keep the lifted IR compressed (re-running the pipeline after a pipeline change then needs no re-lift)
  [ -f $B.host.o ] && gzip -f -9 $B.ll && rm -f $B.pre.ll $B.pc24.ll $B.dbl.ll $B.clean.ll $B.clean.top0.ll $B.host.opt.ll $B.host.opt1.ll $B.host.opt1f.ll
  exit 0
fi
ENTRY=$1; OUT=$2; MAX=${3:-50}; shift 3 || true; REGS="$*"
EXE=game-files/steam/sonic2app.exe.unpacked.exe
mkdir -p "$OUT"; touch "$OUT/functions.txt"
grep -qx "$ENTRY" "$OUT/functions.txt" || echo "$ENTRY" >> "$OUT/functions.txt"
RT_SRCS=$(python3 -I - <<'PY'
import re
mk = open("runtime/Makefile").read().replace("\\\n", " ")
out = []
for var in ("SRCS", "HOSTP"):
    for m in re.finditer(r"^" + var + r"\s*[:+]=\s*(.*)$", mk, flags=re.M):
        out += ["runtime/" + f for f in m.group(1).split() if f.endswith(".c")]
print(" ".join(out))
PY
)
INC=$(find runtime -type d -not -path '*/build*' -not -path '*/tests*' | sed 's/^/-I/' | tr '\n' ' ')
for round in $(seq 1 "$MAX"); do
  OBJS=""; TABLE="$OUT/table.c"
  echo '#include "sa2v_glue.h"' > "$TABLE"
  # translate every listed function not built yet, three at a time (each lift is one docker run + a compile)
  sort -u "$OUT/functions.txt" | while read VA; do [ -f build/x87sem/lift/boot_${VA#0x}.sa2v.host.o ] || echo $VA; done \
    | xargs -P3 -n1 "$0" --one 2>/dev/null || true
  for VA in $(sort -u "$OUT/functions.txt"); do
    N=boot_${VA#0x}; S=sub_$(printf '%x' $VA)
    if [ ! -f build/x87sem/lift/$N.sa2v.host.o ]; then
      LIFT_BEFORE=${BOOT_BEFORE:-0x4000} tools/x87sem/lift.sh build/x87sem/sa2v $VA $N ${BOOT_WINDOW:-0xF000} >/dev/null
      # (window: Linux limits one argument to 128 KiB, so at most ~0xF000 bytes of hex)
  # Remill declares a callee once per distinct call shape (sub_X, sub_X.1, ...): all are the same guest function
      "$0" --fix $VA
      tools/x87sem/pipeline.sh build/x87sem/lift/$N.sa2v.ll build/x87sem/lift/$N.sa2v host >/dev/null
    fi
    OBJS="$OBJS build/x87sem/lift/$N.sa2v.host.o"
    echo "void *$S(void *, uint32_t, void *);" >> "$TABLE"
  done
  # direct calls are lifted as calls to declared sub_X symbols: give every callee not translated yet a stub that
  # traps with its address (the next round translates it)
  # (read from the objects' undefined symbols, so the large intermediate IR files can be deleted)
  for S in $(nm -u $OBJS 2>/dev/null | sed -n 's/^ *_\{0,1\}\(sub_[0-9a-f]*\)$/\1/p' | sort -u); do
    V=0x${S#sub_}
    if ! sort -u "$OUT/functions.txt" | python3 -c "import sys; sys.exit(0 if int('$V',16) in [int(x,16) for x in sys.stdin.read().split()] else 1)"; then
      echo "void sa2v_glue_fatal(const char *); void *$S(void *s, uint32_t pc, void *m) { (void)s; (void)pc; sa2v_glue_fatal(\"call to $V: no translated function there\"); return m; }" >> "$TABLE"
    fi
  done
  echo 'const sa2v_glue_fn sa2v_glue_table[] = {' >> "$TABLE"
  for VA in $(sort -u "$OUT/functions.txt" | python3 -c "import sys; print('\n'.join(sorted(sys.stdin.read().split(), key=lambda x: int(x, 16))))"); do
    echo "  {$VA, sub_$(printf '%x' $VA)}," >> "$TABLE"
  done
  echo '};' >> "$TABLE"
  echo "const unsigned sa2v_glue_table_n = sizeof sa2v_glue_table / sizeof sa2v_glue_table[0];" >> "$TABLE"
  clang -O1 -w -include build/x87sem/offsets_host.h -Ibuild/x87sem -Itools/x87sem/glue $INC -o "$OUT/test_glue" \
    tools/x87sem/glue/test_glue.c tools/x87sem/glue/sa2v_glue.c "$TABLE" $OBJS $RT_SRCS \
    research/OpenSA2/tools/s8/f80_shims_double.c tools/x87sem/runtime/sa2v_x87_rt.c tools/x87sem/difftest/rt_mem.c tools/x87sem/runtime/sa2v_f80_soft.c
  set +e; "$OUT/test_glue" $EXE $ENTRY $REGS > "$OUT/run$round.txt" 2>&1; rc=$?; set -e
  tail -2 "$OUT/run$round.txt"
  NEXT=$(sed -nE 's/^TRAP (call|jump|guest call) to (0x[0-9a-f]+): no translated function there$/\2/p' "$OUT/run$round.txt" | sed -E 's/^0x0*/0x/')
  if [ $rc -ne 3 ] || [ -z "$NEXT" ]; then echo "round $round: rc=$rc"; exit $rc; fi
  echo "$NEXT" >> "$OUT/functions.txt"
  # also queue every direct callee already declared by translated modules: translated in parallel next round
  sed -n 's/.*sa2v_glue_fatal("call to \(0x[0-9a-f]*\): no translated.*/\1/p' "$TABLE" >> "$OUT/functions.txt"
done
