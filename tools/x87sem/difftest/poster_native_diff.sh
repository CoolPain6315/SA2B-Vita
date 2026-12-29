#!/bin/bash
# Host run of tools/x87sem/difftest/poster_native_diff.c: the logic natives difftest plus the City Escape poster chain
# (display 0x5EB7F0 with translated callees vs the natives, reference-checked). Same build as logic_native_diff.sh plus
# two renamed copies of translated objects (Mach-O string-table patch, same-length names, as tools/profile/build_mods.sh):
#   dsp_5eb7f0 = 0x5EB7F0 calling nat_427470 / nat_4275b0 / nat_41fde0;  nat_41fde0 = 0x41FDE0 calling nat_426bf0 / nat_424350
# Usage: poster_native_diff.sh [CASES per function and control word, default 3000; also the poster random cases]
# Output: build/x87sem/difftest/poster_native/{diff,host.log}; the Vita run of the same program (poc/difftest-vita-native)
# writes ux0:data/sa2vdiff/poster/out.txt, diffed against host.log (the POSTER lines are deterministic).
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/poster_native; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}
NAT="427470 4274e0 4275b0 426bf0 427680 427040 868280 868310 868400 8683b0 866de0 867540 867fb0 42d6d0 424350 424fb0 426ba0
  42b5a0 4241e0 495ff0 4f02f0 42bed0 41be30 4479e0"
CALLEES="42aab0 42ac30 8287c0 424ff0 425350 85e770 427090 41fde0 42b400 426e40 426cc0 42bff0 77fbd0 5eb7f0"
D=""; OBJS=""
for v in $NAT; do D="$D -Dsub_$v=native_$v"; OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
for v in $CALLEES; do OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
python3 -I - $L $O <<'PY'
import sys
L, O = sys.argv[1], sys.argv[2]
def patch(src, dst, pairs):
    d = open(src, "rb").read()
    for a, b in pairs:
        a, b = b"\0_" + a.encode() + b"\0", b"\0_" + b.encode() + b"\0"
        assert len(a) == len(b) and d.count(a) == 1, (src, a, d.count(a))
        d = d.replace(a, b)
    open(dst, "wb").write(d)
patch(L + "/boot_5eb7f0.sa2v.host.o", O + "/dsp_5eb7f0.o",
      [("sub_5eb7f0", "dsp_5eb7f0"), ("sub_427470", "nat_427470"), ("sub_4275b0", "nat_4275b0"), ("sub_41fde0", "nat_41fde0")])
patch(L + "/boot_41fde0.sa2v.host.o", O + "/nat_41fde0.o",
      [("sub_41fde0", "nat_41fde0"), ("sub_426bf0", "nat_426bf0"), ("sub_424350", "nat_424350")])
PY
grep -o 'COVX(0x[0-9a-f]*)' runtime/native/sa2v_native_logic.c | sed 's/COVX(\(0x[0-9a-f]*\))/\1u,/' > $O/logic_cov.h
echo 'void logic_cov(unsigned);' > $O/cov_proto.h
clang -O2 -w -Ibuild/x87sem -include $O/cov_proto.h '-DCOVX(a)=logic_cov(a)' -Dcdx_42bed0=native_42bed0 $D -c runtime/native/sa2v_native_logic.c -o $O/native.o
clang -O1 -w -Ibuild/x87sem -I$O -Itools/x87sem/difftest tools/x87sem/difftest/poster_native_diff.c $O/native.o $OBJS $O/dsp_5eb7f0.o $O/nat_41fde0.o -o $O/diff
$O/diff ${1:-3000} game-files/steam/sonic2app.exe.unpacked.exe 2>$O/host.err | tee $O/host.log
