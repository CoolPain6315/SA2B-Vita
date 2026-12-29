#!/usr/bin/env python3
"""r24 helper (2026-10-31): TEMPORARY host-count instrumentation of every exact PC24 rounding r24() in runtime/native.
Usage: count_patch.py apply  -> inserts a counter into each r24() body (file id i: sa2v_r24_n[3*i + k], k 0 = normal-range
       fast path, 1 = signed zero, 2 = wide/NaN/inf/subnormal) and writes tools/x87sem/r24/files.txt (id -> file).
       Restore afterwards with `git checkout -- runtime/native` (the files are tracked; nothing is deleted).
Host only: the Vita never sees the patched files."""
import sys, glob, re
if sys.argv[1:] not in (["apply"], ["nocheck"], ["perfn"]): sys.exit(__doc__)
NOCHECK = sys.argv[1] == "nocheck"; PERFN = sys.argv[1] == "perfn"   # perfn: count by the sampler mark sa2v_cur_fn   # MEASUREMENT ONLY (not exact): r24 = plain float conversion, the upper bound of any check cut
key = "double r24(double v) {\n    uint64_t b; memcpy(&b, &v, 8);\n"
files = sorted(f for f in glob.glob("runtime/native/*.[ch]") + glob.glob("runtime/native/*.inc") if key in open(f).read())
with open("tools/x87sem/r24/files.txt", "w") as o:
    for i, f in enumerate(files):
        t = open(f).read()
        assert t.count(key) == 1, f
        hook = ("    { extern unsigned long long sa2v_r24_n[]; unsigned e_ = ((unsigned)(b >> 52) & 2047u) - 898u;"
                " sa2v_r24_n[3 * %d + (e_ < 251u ? 0 : (b << 1) == 0 ? 1 : 2)]++; }\n" % i)
        if PERFN: hook = "    { extern void sa2v_r24_fn(unsigned k); unsigned e_ = ((unsigned)(b >> 52) & 2047u) - 898u; sa2v_r24_fn(e_ < 251u ? 0 : (b << 1) == 0 ? 1 : 2); }\n"
        if NOCHECK: hook = "    if (1) return (double)(float)v;\n"
        open(f, "w").write(t.replace(key, key + hook))
        o.write("%d %s\n" % (i, f))
print(len(files), "files patched")
