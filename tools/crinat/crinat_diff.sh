#!/bin/bash
# Difftest runtime/native/sa2v_crinat.c (0x845250, 0x845650, 0x83AA10) vs the translated guest code (host), PC24 / PC53.
# Usage: crinat_diff.sh [CASES per function and CW, default 3000]. Then: the bit-off fallback (CRINAT_BITS=0: the wrappers call the
# translated code), the mutation check (first guest store of each generated body moved by 4 bytes: must differ), the verify mode
# (CRINAT_BITS=15: still 0 differ, CRINAT verify mismatch 0) and its mutants (SA2V_CRINAT_MUT=1..3: must be caught).
set -e
cd "$(dirname "$0")/../.."
D=tools/crinat; O=build/crinat/diff; mkdir -p $O; L=build/x87sem/lift
NAT="845250 845650 83aa10"
DEF=""; OBJS="$L/boot_839fc0.sa2v.host.o"
for v in $NAT; do
  DEF="$DEF -Dsub_$v=native_$v -Dtsx_$v=trn_$v"
  python3 -I -c "import sys; d=open('$L/boot_$v.sa2v.host.o','rb').read(); a=b'\\0_sub_$v\\0'; assert d.count(a)==1; open('$O/trn_$v.o','wb').write(d.replace(a,b'\\0_trn_$v\\0'))"
  OBJS="$OBJS $O/trn_$v.o"
done
SRC=${NATIVE_SRC:-runtime/native/sa2v_crinat.c}
grep -o 'COVX(0x[0-9a-f]*)' runtime/native/sa2v_crinat.c | sed 's/COVX(\(0x[0-9a-f]*\))/\1u,/' > $O/crinat_cov.h
echo 'void crinat_cov(unsigned);' > $O/cov_proto.h
build() {   # build SRC BIN
  clang -O2 -w -ffp-contract=off -Ibuild/x87sem -Iruntime/native -Iruntime/platform -include build/x87sem/offsets_host.h -include $O/cov_proto.h '-DCOVX(a)=crinat_cov(a)' $DEF -c "$1" -o $O/native.o
  clang -O1 -w -Ibuild/x87sem -I$O $D/crinat_diff.c $O/native.o $OBJS -o "$2"
}
build $SRC $O/diff
X=game-files/steam/sonic2app.exe.unpacked.exe
$O/diff ${1:-3000} $X
if [ -n "$CN_QUICK" ]; then exit; fi
echo "== fake callee writes off (CRINAT_NOWRITE=1)"
CRINAT_NOWRITE=1 $O/diff ${1:-3000} $X | grep -E "differ|PASS|FAIL" | sed -E 's/; [0-9]+ faked.*//'
echo "== bit-off fallback (CRINAT_BITS=0: translated vs translated through the wrappers; every line 0 differ)"
CRINAT_BITS=0 $O/diff 300 $X 2>/dev/null | grep -E "differ" | sed -E 's/; [0-9]+ faked.*//'
echo "== mutation check (first guest store of each body moved by 4 bytes; each function must differ)"
python3 -I - runtime/native/sa2v_crinat.c $O/mutant.c <<'PY'
import re, sys
s = open(sys.argv[1]).read()
st = [m.start() for m in re.finditer(r"static inline __attribute__\(\(always_inline\)\) void body_([0-9a-f]+)", s)]
end_gen = s.index("/* ==== end of the generated section")
parts = []; last = 0
for i, a in enumerate(st):
    end = st[i + 1] if i + 1 < len(st) else end_gen
    body = s[a:end]
    # the first store that is not a push (a push moved by 4 bytes is popped back unchanged on most paths)
    body, n = re.subn(r"(wr32|stf)\(g \+ \(uint32_t\)\(", lambda m: m.group(1) + "(g + 4u + (uint32_t)(", body, count=1)
    if n == 0:   # 0x845250: no plain store but the pushes; its 944-byte copy moved by 4 bytes instead
        body, n = re.subn(r"CN_REP_MOVSD\(\);", "edi += 4u; CN_REP_MOVSD();", body, count=1)
    assert n == 1, a
    parts.append(s[last:a]); parts.append(body); last = end
parts.append(s[last:]); open(sys.argv[2], "w").write("".join(parts))
PY
build $O/mutant.c $O/mut
$O/mut 300 $X 2>/dev/null | grep -E "differ|PASS|FAIL" | sed -E 's/; [0-9]+ faked.*//' || true
echo "== verify mode (CRINAT_BITS=15): must stay 0 differ AND CRINAT MISMATCH 0"
CRINAT_BITS=15 $O/diff ${1:-3000} $X 2>&1 | grep -E "differ|CRINAT|PASS|FAIL" | sed -E 's/; [0-9]+ faked.*//'
echo "== verify mutants (SA2V_CRINAT_MUT=1..3: object, EAX, frame): MISMATCH must be > 0"
for M in 1 2 3; do echo "-- mut $M"; SA2V_CRINAT_MUT=$M CRINAT_BITS=15 $O/diff 300 $X 2>&1 | grep -oE "two-run calls [0-9]+ ok [0-9]+ MISMATCH [0-9]+ \([^)]*\)" || true; done
echo "== lean redo dropped (SA2V_CRINAT_MUT=4): 0x845650 PC24 must differ (the redo is what keeps it exact)"
SA2V_CRINAT_MUT=4 $O/diff ${1:-3000} $X 2>/dev/null | grep -E "^0x845650" | sed -E 's/(PC53 [0-9]+ cases, [0-9]+ differ).*/\1/' || true
echo "== verify vs a mutated native (first guest store moved): verify must report mismatches"
CRINAT_BITS=15 $O/mut 300 $X 2>&1 | grep -oE "two-run calls [0-9]+ ok [0-9]+ MISMATCH [0-9]+ \([^)]*\)" || true
