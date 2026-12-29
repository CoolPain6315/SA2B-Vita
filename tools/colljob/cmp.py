"""Compare the CJH lines (tools/colljob/census.c) of two host runs, keyed by the guest frame counter (fc, the second number; the tick index n
is NOT comparable between runs: the number of loading ticks before the stage starts depends on the host's thread timing, VERIFIED 2026-11-15:
two coll_job=0 runs of the same stage can differ by one loading tick, which shifts every n). Ticks with fc 0 (loading) are skipped; for an fc
seen on several ticks the last one is used. Prints the regions-hash and, where both runs have it, the whole-memory hash comparison.
Usage: cmp.py A.log B.log [--from FC]"""
import sys, re
def load(p):
    d = {}
    for l in open(p, errors="replace"):
        m = re.match(r"CJH n (\d+) fc (\d+) regions ([0-9a-f]+)(?: full ([0-9a-f]+))?(?: draw ([0-9a-f]+))?", l)
        if m and int(m.group(2)) > 0: d[int(m.group(2))] = (m.group(3), m.group(4), m.group(5))
    return d
def family(p):   # the boot family: the first CJH line (tick 1, before any stage tick): heap addresses depend on boot thread timing
    for l in open(p, errors="replace"):
        m = re.match(r"CJH n 1 fc \d+ regions ([0-9a-f]+)", l)
        if m: return m.group(1)
fa, fb_ = family(sys.argv[1]), family(sys.argv[2])
if fa != fb_:
    print("BOOT FAMILY MISMATCH (%s vs %s): heap addresses differ from boot, not comparable" % (fa, fb_)); sys.exit(2)
a, b = load(sys.argv[1]), load(sys.argv[2])
fr = int(sys.argv[sys.argv.index("--from") + 1]) if "--from" in sys.argv else 1
common = sorted(f for f in set(a) & set(b) if f >= fr)
rb = [f for f in common if a[f][0] != b[f][0]]
full = [f for f in common if a[f][1] and b[f][1]]
fb = [f for f in full if a[f][1] != b[f][1]]
dw = [f for f in common if a[f][2] and b[f][2]]   # the draw hash (SA2V_DRAW_HASH=2, branch dlnext): where both runs have it
db = [f for f in dw if a[f][2] != b[f][2]]
print("frames common %d (A %d B %d) | regions hash differ %d%s | full-memory hash compared %d differ %d%s | draw hash compared %d differ %d%s" % (
    len(common), len(a), len(b), len(rb), (" first fc %d %s" % (rb[0], rb[:8])) if rb else "", len(full), len(fb), (" first fc %d" % fb[0]) if fb else "",
    len(dw), len(db), (" first fc %d" % db[0]) if db else ""))
sys.exit(1 if rb or fb or db or not common else 0)
