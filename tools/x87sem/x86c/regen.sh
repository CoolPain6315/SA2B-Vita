#!/bin/bash
# Regenerate the x86c-translated natives (batch 6) at the end of runtime/native/sa2v_native_ninja2.c.
# Disassembles each function from the game executable (read only), translates it with x86c.py, wraps it with
# emit.py, and replaces everything from the first generated function's comment to the end of the file.
# Then run tools/x87sem/difftest/ninja2_native_diff.sh.
set -e
cd "$(dirname "$0")/../../.."
D=tools/x87sem/x86c; T=build/x87sem/x86c; mkdir -p $T
X=game-files/steam/sonic2app.exe.unpacked.exe
dis() {   # dis VA -> listing of one function (to the first int3)
  objdump -d --x86-asm-syntax=intel --no-show-raw-insn --start-address=0x$1 --stop-address=$(printf '0x%x' $((0x$1 + 0x3000))) $X |
    sed -n '7,9000p' | awk '/int3/{exit} {print}'
}
for f in 48c290 47d160 48ce40 4941c0 493e80; do dis $f > $T/$f.s; done
# 0x492970's head only (it ends in two tail jumps), then its two tail-jump targets in the same listing
objdump -d --x86-asm-syntax=intel --no-show-raw-insn --start-address=0x492970 --stop-address=0x4929bb $X | sed -n '7,100p' > $T/492970head.s
cat $T/492970head.s $T/4941c0.s $T/493e80.s > $T/492970.s
python3 - <<'PY'
p = 'runtime/native/sa2v_native_ninja2.c'
s = open(p).read(); i = s.index("/* guest 0x0048C290, collision"); open(p, 'w').write(s[:i])
PY
i=0
for f in 48c290 47d160 48ce40 492970; do
  python3 -I $D/x86c.py $T/$f.s $f $f $D/data/calls.json > $T/$f.c
  python3 -I $D/emit.py $f $T/$f.c $D/data/$f.desc $i >> runtime/native/sa2v_native_ninja2.c
  i=$((i+1))
done
# the Phase 5 land-grid hook (runtime/native/sa2v_landgrid.c) at the head of 0x47D160's land loop
python3 -I - <<'PY'
p = 'runtime/native/sa2v_native_ninja2.c'
s = open(p).read(); a = "        L_47d550: COVX(0x47d550);\n"
assert s.count(a) == 1 and "LANDGRID_HOOK();" not in s
open(p, 'w').write(s.replace(a, a + "        LANDGRID_HOOK();   /* (Phase 5 land grid; regen.sh inserts it) */\n"))
PY
# the fastnat hooks (runtime/native/sa2v_fastnat.h) in 0x48C290's body: locals after the prologue, the scan at each polygon's start
python3 -I - <<'FNPY'
p = 'runtime/native/sa2v_native_ninja2.c'
s = open(p).read()
b = "static inline __attribute__((always_inline)) void body_48c290(u8 *s, u8 *g, const uint32_t SELF, const int p24) {\n    X86C_PROLOGUE\n"
assert s.count(b) == 1 and "FN290_DECL" not in s
s = s.replace(b, b + "    FN290_DECL   /* (fastnat; regen.sh inserts it) */\n")
for lab, h in (("L_48c2f7", "FN290_HEAD();"), ("L_48c40e", "FN290_AT(1);"), ("L_48c5cd", "FN290_AT(0);")):
    t = "        %s: COVX(0x%s);\n" % (lab, lab[2:]); assert s.count(t) == 1
    s = s.replace(t, t + "        %s   /* (fastnat; regen.sh inserts it) */\n" % h)
open(p, 'w').write(s)
FNPY
echo "regenerated: 48c290 47d160 48ce40 492970 (bodies in $T)"
