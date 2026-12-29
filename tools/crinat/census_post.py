#!/usr/bin/env python3
"""census_post.py LOG BINARY: map the CPOSTEV lines of tools/crinat/census_post.c to host function names (nm -n) and print the table
phase / R-W / region / field range -> function. Drops the census wrapper's own reads (sub_846bf0, sub_77ee90). Read-only."""
import bisect, collections, re, subprocess, sys
log, binary = sys.argv[1], sys.argv[2]
syms = []
for ln in subprocess.run(["nm", "-n", binary], capture_output=True, text=True).stdout.splitlines():
    p = ln.split()
    if len(p) == 3 and p[1] in "tTsS":
        syms.append((int(p[0], 16), p[2].lstrip("_")))
addrs = [a for a, _ in syms]
def fn(pc):
    i = bisect.bisect_right(addrs, pc) - 1
    return syms[i][1] if i >= 0 else "?"
rows = collections.defaultdict(lambda: [0, set()])   # (phase, rw, region, fn) -> [n, offsets]
other = []
conflicts = collections.defaultdict(lambda: [0, set()])
for ln in open(log, errors="replace"):
    if ln.startswith("CPOST ") or ln.startswith("CPOST\t"):
        print(ln.rstrip()); continue
    mc = re.match(r"CPOSTCF (\w) (\w) (\w+) \+([0-9a-f]+) pc ([0-9a-f]+) n (\d+)", ln)
    if mc:
        vt, rw, reg, off, pc, n = mc.groups(); f = fn(int(pc, 16))
        if f not in ("sub_846bf0", "sub_77ee90"):
            c = conflicts[(reg + vt, rw, f)]; c[0] += int(n); c[1].add(int(off, 16))
        continue
    m = re.match(r"CPOSTEV (\w) (\w) (\w+) \+([0-9a-f]+) pc ([0-9a-f]+) n (\d+)", ln)
    if not m: continue
    ph, rw, reg, off, pc, n = m.groups()
    f = fn(int(pc, 16))
    if f in ("sub_846bf0", "sub_77ee90"): continue
    k = (ph, rw, reg, f); rows[k][0] += int(n); rows[k][1].add(int(off, 16))
def rng(s):
    s = sorted(s); out = []; a = b = s[0]
    for x in s[1:]:
        if x == b + 4: b = x
        else: out.append((a, b)); a = b = x
    out.append((a, b)); return ",".join("%x" % a if a == b else "%x-%x" % (a, b) for a, b in out)
print("\nphase(J=in 0x846BF0 M=manager,between jobs O=outside) rw region function count offsets(4-byte words)")
for k in sorted(rows, key=lambda k: (k[0], k[2], k[1], k[3])):
    print("%s %s %-6s %-34s %8d  %s" % (k[0], k[1], k[2], k[3], rows[k][0], rng(rows[k][1])))

print("\nCONFLICTS: main-thread accesses to [0x28,0x75C) of a job's object after its job and before the next manager call (class A=0x8996FC B=0x899754 O=other U=unknown)")
for k in sorted(conflicts, key=lambda k: (k[0], k[1], k[2])):
    print("%s %s %-34s %8d  %s" % (k[0], k[1], k[2], conflicts[k][0], rng(conflicts[k][1])))
