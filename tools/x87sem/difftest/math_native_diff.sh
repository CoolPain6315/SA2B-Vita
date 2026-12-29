#!/bin/bash
# Natives of runtime/native/sa2v_native_math.c vs the translated guest code on the host (see math_native_diff.c).
# Usage: math_native_diff.sh [CASES per function and control word, default 3000]
#        MUTANT=1 math_native_diff.sh   build a copy with one mutation per native (the first guest store of each
#                                       generated body moved by 4 bytes, _CIsqrt's direct path, sa2v_native_sqrt.h, without its PC24 rounding) and
#                                       require the difftest to catch every one
# Missing translated objects: tools/x87sem/glue/build_batch.sh host LIST
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/math_native; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}   # SA2V_LIFT_DIR: test against host objects built elsewhere
NAT="41ae60 42db70 42ac30 77fbd0 8290a0"
CALLEES="82c288 8290bd 82c215 82c22c"
# REAL_ERR=1 (small-wins, run.cfg sqrt_pe=1): link the CRT's real error chain instead of faking 0x82C1B7 and test the
# native _CIsqrt path taken with the state's PE flag set (sa2v_native_sqrt.h cis_pe_path) against it
XD=""; [ -n "$REAL_ERR" ] && { CALLEES="$CALLEES 82c1b7 82e49b 7bd6fc 7bdca0 7bdc77 7bd8de 7a597f"; XD="-DREAL_ERR"; }
INC=${SA2V_INC:-build/x87sem}       # offsets_host.h (a worktree without build/: the main checkout's)
EXE=${SA2V_EXE:-game-files/steam/sonic2app.exe.unpacked.exe}
D=""; OBJS=""
for v in $NAT; do D="$D -Dsub_$v=native_$v"; OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
for v in $CALLEES; do OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
SRC=runtime/native/sa2v_native_math.c
if [ -n "$MUTANT" ]; then
  python3 -I - $SRC $O/mutant.c <<'PY'
import re, sys
s = open(sys.argv[1]).read()
out = []; pos = 0
for m in re.finditer(r"static inline __attribute__\(\(always_inline\)\) void body_([0-9a-f]+)", s):
    out.append(m.start())
parts = []; last = 0
for i, st in enumerate(out):
    end = out[i + 1] if i + 1 < len(out) else len(s)
    body = s[st:end]
    # the first guest store: x86c form g + (uint32_t)(REG + c), or after tools/x87sem/difftest/basefold.py (gp(g, REG) + c)
    body, n = re.subn(r"(stf|wr32)\(g \+ \(uint32_t\)\(|(stf|wr32)\((\(?gp\(g, )",
                      lambda m: m.group(1) + "(g + 4u + (uint32_t)(" if m.group(1) else m.group(2) + "(4 + " + m.group(3), body, count=1)
    assert n == 1, "no guest store found for the mutation"
    parts.append(s[last:st]); parts.append(body); last = end
parts.append(s[last:])
open(sys.argv[2], "w").write("".join(parts))
PY
  # _CIsqrt's direct path lives in sa2v_native_sqrt.h: the mutant's copy (found first, next to mutant.c) drops its PC24 rounding
  python3 -I -c 'import sys; s = open(sys.argv[1]).read(); a = "if ((cw & 0x300u) == 0) r = r24(r);"; assert a in s; open(sys.argv[2], "w").write(s.replace(a, "", 1))' runtime/native/sa2v_native_sqrt.h $O/sa2v_native_sqrt.h
  SRC=$O/mutant.c
fi
if [ -n "$PE_MUTANT" ]; then   # REAL_ERR=1 PE_MUTANT=n: one mutation of cis_pe_path (sa2v_native_sqrt.h); the run must FAIL
  cp runtime/native/sa2v_native_math.c $O/pe_mutant.c
  python3 -I -c 'import sys
s = open(sys.argv[1]).read()
m = {"1": ("W32(B - 4u, ck ^ B);", "W32(B - 4u, ck);"), "2": ("const double pi = 3.141592653589793;", "const double pi = 3.1415927;"),
     "3": ("W32(B - 0xA4u, img);", "W32(B - 0xA4u, 0x20u);"), "4": ("a = (uint32_t)(int32_t)(int16_t)img;", "a = img | 0x10000u;"),
     "5": ("const uint32_t B = (e - 0x58u) & ~0xFu;", "const uint32_t B = (e - 0x58u) & ~0x7u;")}[sys.argv[3]]
assert m[0] in s; open(sys.argv[2], "w").write(s.replace(m[0], m[1], 1))' runtime/native/sa2v_native_sqrt.h $O/sa2v_native_sqrt.h $PE_MUTANT
  SRC=$O/pe_mutant.c
fi
grep -o 'COVX(0x[0-9a-f]*)' runtime/native/sa2v_native_math.c | sed 's/COVX(\(0x[0-9a-f]*\))/\1u,/' > $O/math_cov.h
echo 'void math_cov(unsigned);' > $O/cov_proto.h
clang -O2 -w -I$INC -include $O/cov_proto.h '-DCOVX(a)=math_cov(a)' $D -c $SRC -o $O/native.o
clang -O1 -w -I$INC -I$O $XD tools/x87sem/difftest/math_native_diff.c $O/native.o $OBJS -o $O/diff
if [ -n "$MUTANT" ]; then MATH_MUTANT=1 $O/diff ${1:-300} $EXE; else $O/diff ${1:-3000} $EXE; fi
