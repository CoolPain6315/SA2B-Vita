#!/bin/bash
# Difftest runtime/native/sa2v_stagenat.c (0x4D55A0, 0x4E69B0, 0x7962B0, 0x647790, 0x46C730) vs the translated guest code (host), PC24 / PC53.
# Usage: stagenat_diff.sh [CASES per function and CW, default 3000]. Then: the bit-off fallback (STAGENAT_BITS=0, tsx_* =
# the translated code), the mutation check (first guest store of each generated body moved by 4 bytes: must differ), the
# verify mode (STAGENAT_BITS=63: still 0 differ, STAGENATV clean) and its mutants (SA2V_STAGEV_MUT=1..4: must be caught).
set -e
cd "$(dirname "$0")/../.."
D=tools/stagenat; O=build/stagenat/diff; mkdir -p $O; L=build/x87sem/lift
python3 -I $D/mk_diff.py $O/stagenat_diff.c
NAT="4d55a0 4e69b0 7962b0 647790 46c730 6368b0 82f6e0 647ca0 6475a0 640730 41fde0"
DEF="-DSN_CALL_7962B0=fkx_7962b0"; OBJS=""
for v in $NAT; do DEF="$DEF -Dsub_$v=native_$v -Dtsx_$v=trn_$v"; done
# translated references: 0x4E69B0 as a copy whose call of 0x7962B0 goes to the fake (same-length Mach-O symbol patch)
python3 -I - $L/boot_4e69b0.sa2v.host.o $O/boot_4e69b0.fkx.o <<'PY'
import sys
b = open(sys.argv[1], 'rb').read(); n = b.count(b'_sub_7962b0\0'); assert n == 1, n
open(sys.argv[2], 'wb').write(b.replace(b'_sub_7962b0\0', b'_fkx_7962b0\0'))
PY
OBJS="$L/boot_4d55a0.sa2v.host.o $O/boot_4e69b0.fkx.o $L/boot_7962b0.sa2v.host.o $L/boot_647790.sa2v.host.o $L/boot_46c730.sa2v.host.o $L/boot_6368b0.sa2v.host.o $L/boot_82f6e0.sa2v.host.o $L/boot_647ca0.sa2v.host.o $L/boot_6475a0.sa2v.host.o $L/boot_640730.sa2v.host.o $L/boot_41fde0.sa2v.host.o"
for v in 42aab0 42ac30 8287c0; do OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
# SN_REAL=1 (the direct-leaf proof, stage_nat bit 256): the translated matrix leaves are linked instead of the recording fakes
# 0x426CC0 / 0x426E40: the production hand natives (as leaf_direct_diff.sh: the direct leaves follow their semantics, which differ from the
# translated leaves for inf / NaN operands; their frames too), the rest of the leaves translated (the x86c natives are proven equal to them)
SNF=""; if [ -n "$SN_REAL" ]; then SNF="-DSN_REAL_LEAF"; for v in 426d50 4273b0 427470 4274e0 4275b0 427680 426bf0; do OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
  if [ -n "$SN_NOHAND" ]; then   # tree drift: ninja2 now drags in half the runtime; use the translated 0x426CC0 / 0x426E40 (same semantics for finite operands)
  for v in 426cc0 426e40; do OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
  echo 'int sa2v_land_fold, sa2v_perdraw, sa2v_ws_sky_active;' > $O/sn_stubs.c; clang -O1 -w -c $O/sn_stubs.c -o $O/sn_stubs.o; OBJS="$OBJS $O/sn_stubs.o"
  else
  clang -O2 -w -Ibuild/x87sem -Iruntime/platform -Iruntime/native -c runtime/native/sa2v_native_ninja.c -o $O/ninja.o
  clang -O2 -w -Ibuild/x87sem -Iruntime/platform -Iruntime/native -Dsub_42aab0=nat2_42aab0 -Dsub_42ac30=nat2_42ac30 -c runtime/native/sa2v_native_ninja2.c -o $O/ninja2.o
  echo 'int sa2v_land_fold, sa2v_perdraw, sa2v_ws_sky_active;   /* data the hand natives test (all off) */' > $O/sn_stubs.c
  clang -O1 -w -c $O/sn_stubs.c -o $O/sn_stubs.o
  OBJS="$OBJS $O/ninja.o $O/ninja2.o $O/sn_stubs.o"; fi; fi
SRC=runtime/native/sa2v_stagenat.c
grep -o 'COVX(0x[0-9a-f]*)' $SRC | sed 's/COVX(\(0x[0-9a-f]*\))/\1u,/' > $O/math_cov.h
echo 'void math_cov(unsigned);' > $O/cov_proto.h
build() {   # build SRC BIN
  clang -O2 -w $SN_CFLAGS ${SN_LFDM:+-DLFD_MUTANT=$SN_LFDM} $([ -z "$SN_REAL" ] && echo -DSN_D426BF0_BITS=256) -Ibuild/x87sem -Iruntime/native -include build/x87sem/offsets_host.h -include $O/cov_proto.h '-DCOVX(a)=math_cov(a)' $DEF -c "$1" -o $O/native.o
  clang -O1 -w $SNF -Ibuild/x87sem -I$O $O/stagenat_diff.c tools/objnat/real_stubs.c $O/native.o $OBJS ${SN_REAL:+-Wl,-undefined,dynamic_lookup} -o "$2"
}
build $SRC $O/diff
if [ -n "$SN_QUICK" ]; then $O/diff ${1:-3000} game-files/steam/sonic2app.exe.unpacked.exe; exit; fi   # debug: the main compare only
$O/diff ${1:-3000} game-files/steam/sonic2app.exe.unpacked.exe
echo "== bit-off fallback (STAGENAT_BITS=0; pass = every line 0 differ: no native label is reached here, so no PASS/FAIL line)"
STAGENAT_BITS=0 $O/diff 300 game-files/steam/sonic2app.exe.unpacked.exe 2>/dev/null | grep -vE "label coverage|never reached|^FAIL$|^PASS$" || true
echo "== mutation check"
python3 -I - $SRC $O/mutant.c <<'PY'
import re, sys
s = open(sys.argv[1]).read()
st = [m.start() for m in re.finditer(r"static inline __attribute__\(\(always_inline\)\) void body_([0-9a-f]+)", s)]
parts = []; last = 0
for i, a in enumerate(st):
    end = st[i + 1] if i + 1 < len(st) else len(s)
    body = s[a:end]
    # the first float store (else the first dword store): 0x6368B0's first dword store is the CW word its FLDCW loads, and a
    # moved one makes the native trap on the precision check (as designed) instead of differing
    # (the display roots 0x647CA0 / 0x6475A0 / 0x640730: a moved push of EBP / EBX would crash the body, so their first float store, a callee argument)
    pat = r"(stf)\(g \+ \(uint32_t\)\(" if re.search(r"stf\(g \+ \(uint32_t\)\(", body) and ("X86C_FLDCW" in body or re.match(r"[^\n]*body_(647ca0|6475a0|640730)\(", body)) else r"(stf|wr32)\(g \+ \(uint32_t\)\("
    body, n = re.subn(pat, lambda m: m.group(1) + "(g + 4u + (uint32_t)(", body, count=1)
    if n == 0:   # 0x41FDE0: plain `wr32(g + edi, ...)` stores only (the REP MOVSD loop): its destination moved by 4 bytes
        body, n = re.subn(r"wr32\(g \+ edi, ", "wr32(g + 4u + edi, ", body, count=1)
    assert n == 1
    parts.append(s[last:a]); parts.append(body); last = end
parts.append(s[last:]); open(sys.argv[2], "w").write("".join(parts))
PY
build $O/mutant.c $O/mut
MATH_MUTANT=1 $O/mut 300 game-files/steam/sonic2app.exe.unpacked.exe
echo "== stage_nat bit 8 verify (STAGENAT_BITS=1791): must stay 0 differ AND STAGENATV mismatch 0"
STAGENAT_BITS=1791 $O/diff ${1:-3000} game-files/steam/sonic2app.exe.unpacked.exe 2>&1 | grep -v "never reached\|label coverage"
echo "== verify mutants (SA2V_STAGEV_MUT 1..4: out0, regs, frame, sw): >=97% of calls must mismatch (the rest: flips inside NaN dwords of the odd-float cases, tolerated by design)"
for M in 1 2 3 4; do echo "-- mut $M"; SA2V_STAGEV_MUT=$M STAGENAT_BITS=1791 $O/diff 300 game-files/steam/sonic2app.exe.unpacked.exe 2>&1 | grep "STAGEV\|verify mutant\|NOT CAUGHT" || true; done
echo "== verify vs a mutated native (first guest store moved by 4 bytes): verify must report mismatches"
STAGENAT_BITS=1791 $O/mut 300 game-files/steam/sonic2app.exe.unpacked.exe 2>&1 | grep "STAGENATV" || true
if [ -z "$SN_REAL" ]; then
  echo "== direct matrix leaves (stage_nat bit 256): translated leaves + the production hand natives of 0x426CC0 / 0x426E40 linked (SN_REAL=1); hook off (1783), hook on (2039: must stay 0 differ), LFD mutants 2 / 3 (must differ)"
  for B in 1783 2039; do echo "-- STAGENAT_BITS=$B"; SN_REAL=1 SN_QUICK=1 STAGENAT_BITS=$B bash "$0" ${1:-3000} 2>&1 | grep -E "PC24|coverage|PASS|FAIL" | sed -E 's/(PC24 [0-9]+ cases, [0-9]+ differ).*/\1/'; done
  for M in 2 3 4; do echo "-- LFD mutant $M (bits 2039)"; SN_LFDM=$M SN_REAL=1 SN_QUICK=1 STAGENAT_BITS=2039 bash "$0" 300 2>&1 | grep -E "PC24" | sed -E 's/(PC24 [0-9]+ cases, [0-9]+ differ).*/\1/'; done
fi
