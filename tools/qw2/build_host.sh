#!/bin/bash
# qw2 host harness (2026-12-12): build/native/ne_glue_qw2 = the native-engine host game (tools/native/build_host.sh) + runtime/native/sa2v_qw2.c
# (regenerated first) + the renamed lifted objects of its set: tsx_X (the translated bodies, key off) and q2t_X (the verify copies: callees inside the
# set q2t_, outside q2c_ = the replay stubs of sa2v_qw2.c, ___remill_function_call -> ___remill_function_q2ic, sa2v_preempt_flag -> q2_nopreempt_flag;
# same-length symbol renames in the Mach-O string table, as tools/hunter/build_tree.sh).
set -e
cd "$(dirname "$0")/../.."
[ -n "${QW2_NOGEN:-}" ] || python3 -I tools/qw2/gen.py > /dev/null
O=build/native; mkdir -p $O/qw2
python3 -I - $O/qw2 <<'PY'
import re, sys
o = sys.argv[1]
cm = open("tools/qw2/qw2_set.cmake").read()
SET = re.search(r"set\(QW2_SET ([^)]*)\)", cm).group(1).split(); EXT = re.search(r"set\(QW2_EXT ([^)]*)\)", cm).group(1).split()
L = "build/x87sem/lift"
objs = []
for va in SET:
    d = open("%s/boot_%s.sa2v.host.o" % (L, va), "rb").read()
    a, b = b"\0_sub_%s\0" % va.encode(), b"\0_tsx_%s\0" % va.encode()
    assert d.count(a) == 1, (va, d.count(a))
    vs = sorted(set(re.findall(rb"\0_sub_%s(\.[a-z0-9]+)(?=\0)" % va.encode(), d)))   # the host objects export the .top0 / .generic variants as globals: renamed per copy
    t = d.replace(a, b)
    for v in vs:
        for _ in range(2): t = t.replace(b"\0_sub_%s%s\0" % (va.encode(), v), b"\0_tsx_%s%s\0" % (va.encode(), v))
    open("%s/tsx_%s.o" % (o, va), "wb").write(t); objs.append("%s/tsx_%s.o" % (o, va))
    ren = [(b"_sub_" + y.encode(), b"_q2t_" + y.encode()) for y in SET] + [(b"_sub_" + y.encode(), b"_q2c_" + y.encode()) for y in EXT]
    ren.append((b"___remill_function_call", b"___remill_function_q2ic")); ren.append((b"___remill_jump", b"___remill_q2jp")); ren.append((b"___remill_missing_block", b"___remill_q2missing_blk")); ren.append((b"_sa2v_preempt_flag", b"_q2_nopreempt_flag"))
    for x, y in ren:
        assert len(x) == len(y)
        for _ in range(2): d = d.replace(b"\0" + x + b"\0", b"\0" + y + b"\0")   # (twice: adjacent strings share their NUL)
    for v in vs:
        for _ in range(2): d = d.replace(b"\0_sub_%s%s\0" % (va.encode(), v), b"\0_q2t_%s%s\0" % (va.encode(), v))
    assert b"\0_sub_" not in d, va
    open("%s/q2t_%s.o" % (o, va), "wb").write(d); objs.append("%s/q2t_%s.o" % (o, va))
open(o + "/objs.txt", "w").write(" ".join(objs))
PY
clang -O1 -w -c -o $O/qw2/host_stubs.o tools/qw2/host_stubs.c; echo -n " $O/qw2/host_stubs.o" >> $O/qw2/objs.txt
NE_LDFLAGS="${NE_LDFLAGS:--Wl,-undefined,dynamic_lookup}" NTICK_MODS="sa2v_qw2 ${NTICK_MODS:-}" NTICK_OBJS="$(cat $O/qw2/objs.txt)" NE_OUT=${NE_OUT:-ne_glue_qw2} bash tools/native/build_host.sh
