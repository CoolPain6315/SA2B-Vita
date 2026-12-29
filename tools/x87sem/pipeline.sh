#!/bin/bash
# OpenSA2's post-lift pipeline on one lifted module, then compile for a target.
#   lift.ll -> pc24pass (live-CW precision rounding, FIST/FPATAN/f80 fixes) -> f80_double (x87 as binary64)
#   -> vita_ir_cleanup (Remill hooks visible to the optimiser) -> clang -O2 for TARGET
# Usage: tools/x87sem/pipeline.sh IN.ll OUTBASE TARGET   (TARGET: vita | host)
# Writes OUTBASE.pc24.ll, OUTBASE.dbl.ll, OUTBASE.clean.ll, OUTBASE.TARGET.o, OUTBASE.TARGET.opt.ll
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; cd "$ROOT"
IN="$1"; OB="$2"; T="$3"; O=research/OpenSA2; H=build/x87sem/helpers
# Modules lifted with our sa2v x87 semantics handle precision control themselves: they take our pre-pass;
# modules lifted with Remill's own x87 take OpenSA2's pc24pass, as OpenSA2 does.
# preemption point at each lifted function's entry (tools/x87sem/preempt.py); SA2V_NO_PREEMPT=1 leaves it out
SRC="$IN"
if [[ "$IN" == *.sa2v.ll ]] && [ -z "$SA2V_NO_PREEMPT" ]; then
  python3 -I tools/x87sem/preempt.py "$IN" "$OB.pre.ll" >/dev/null; SRC="$OB.pre.ll"
fi
if [[ "$IN" == *.sa2v.ll ]]; then
  python3 -I tools/x87sem/prepass.py "$SRC" "$OB.pc24.ll" > "$OB.pc24.json"
else
  python3 -I $O/tools/spike/pc24pass/pc24pass.py --helper-ll $H/pc_round.ll --int-helper-ll $H/x87_int.ll "$IN" "$OB.pc24.ll" --stats "$OB.pc24.json" >/dev/null 2>&1
fi
if [[ "$IN" == *.sa2v.ll ]]; then DBL=tools/x87sem/f80_double_sa2v.py; else DBL=$O/tools/s8/f80_double.py; fi
python3 -I $DBL rewrite "$OB.pc24.ll" "$OB.dbl.ll" --stats "$OB.dbl.json" >/dev/null
# SA2V_X87_LAYOUT=fx (opt-in): x87 slots in the FXSAVE order, the double 8-byte aligned (tools/x87sem/x87_layout.py)
if [ "$SA2V_X87_LAYOUT" = fx ] && [[ "$IN" == *.sa2v.ll ]]; then
  python3 -I tools/x87sem/x87_layout.py "$OB.dbl.ll" "$OB.dblx.ll" --stats "$OB.dblx.json"   # a refusal stops the script (set -e)
  mv -f "$OB.dblx.ll" "$OB.dbl.ll"
fi
python3 -I tools/vita_ir_cleanup.py "$OB.dbl.ll" "$OB.clean.ll"
# sa2v modules: version each function on an empty x87 stack at entry (tools/x87sem/top0_version.py)
V="$OB.clean.ll"
if [[ "$IN" == *.sa2v.ll ]] && [ -z "$SA2V_NO_TOP0" ]; then
  SWOFF=$(awk '/_FPU_SW /{print $3}' build/x87sem/offsets_$T.h)
  CWOFF=$(awk '/_FPU_CW /{print $3}' build/x87sem/offsets_$T.h)
  python3 -I tools/x87sem/top0_version.py "$OB.clean.ll" "$OB.clean.top0.ll" "$SWOFF" "$CWOFF" "$T" > "$OB.top0.json"
  V="$OB.clean.top0.ll"
fi
case "$T" in
  vita) TF="-target thumbv7a-none-eabihf -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -munaligned-access -ffp-contract=off" ;;
  host) TF="-target x86_64-apple-macos13" ;;
esac
# Two optimisation rounds: late CFG simplification can merge loads after GVN has run (the x87 control word in
# speculative clones), leaving per-operation precision tests that a second round removes (2026-10-22).
opt2() {
  clang $TF -O2 -Wno-override-module -S -emit-llvm "$1" -o "$OB.$T.opt1.ll"
  # arithmetic flags as function-local values (tools/x87sem/flags_local.py), then the second round removes them
  python3 -I tools/x87sem/flags_local.py "$OB.$T.opt1.ll" "$OB.$T.opt1f.ll" > "$OB.$T.flags.json"
  clang $TF -O2 -Wno-override-module -S -emit-llvm "$OB.$T.opt1f.ll" -o "$OB.$T.opt.ll"
  : > "$OB.$T.opt1f.ll"
  : > "$OB.$T.opt1.ll"
}
opt2 "$V"
# Speculative clones may store only inside the CPU-state region their rollback restores
# (tools/x87sem/spec_lint.py). Its measured written ranges then shrink each wrapper's snapshot: version again with
# them and rebuild (the clones are unchanged), then check again.
if [ "$SA2V_SPEC" = 1 ] && [[ "$IN" == *.sa2v.ll ]]; then
  python3 -I tools/x87sem/spec_lint.py "$OB.$T.opt.ll" --ranges "$OB.$T.ranges.json" >&2
  SA2V_SPEC_RANGES="$OB.$T.ranges.json" python3 -I tools/x87sem/top0_version.py "$OB.clean.ll" "$OB.clean.top0.ll" "$SWOFF" "$CWOFF" "$T" > "$OB.top0.json"
  opt2 "$OB.clean.top0.ll"
  python3 -I tools/x87sem/spec_lint.py "$OB.$T.opt.ll" --check-ranges "$OB.$T.ranges.json" >&2
fi
clang $TF -O2 -Wno-override-module -c "$OB.$T.opt.ll" -o "$OB.$T.o"
# NEON float arithmetic never sets the VFP's cumulative OFC/UFC flags, so a vectorised speculative clone could miss
# a PC24 range case: refuse such a build (review evidence/review-01, item 3).
if [ "$SA2V_SPEC" = 1 ] && [ "$T" = vita ]; then
  if /usr/local/vitasdk/bin/arm-vita-eabi-objdump -d "$OB.$T.o" | awk '/\.top0>:$/{f=1;next} /^[0-9a-f]+ <.*>:$/{f=0} f' \
     | grep -qE 'v(add|sub|mul|mla|mls|fma|div)\.f32[[:space:]]+[dq][0-9]'; then
    echo "pipeline: NEON float arithmetic in a speculative clone of $OB (flags would not fire)" >&2; exit 1
  fi
fi
SIZE=$( (size -m "$OB.$T.o" 2>/dev/null | awk '/__text/{print $NF}') ; /usr/local/vitasdk/bin/arm-vita-eabi-size -A "$OB.$T.o" 2>/dev/null | awk '$1==".text"{print $2}')
echo "$OB $T text_bytes=$SIZE"
