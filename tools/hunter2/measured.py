#!/usr/bin/env python3
# hunt2 (2026-10-31): the host-measured x87 deltas (tools/hunter/tree_probe.c HM_DELTA, DELTA lines "va NAT|x86 d:count ...")
# merged into a calls.json: a function gets a delta only when every measured call had the same one. Usage:
# measured.py IN.json OUT.json LOG... ; prints conflicts and how many were added.
import json, sys
C = json.load(open(sys.argv[1])); M = {}
for p in sys.argv[3:]:
    for l in open(p, errors="replace"):
        if not l.startswith("DELTA "): continue
        f = l.split(); va = f[1].lstrip("0") or "0"
        for kv in f[3:]: d, c = kv.split(":"); M.setdefault(va, set()).add(int(d))
add = 0
for va, ds in sorted(M.items()):
    if len(ds) != 1: print("conflict", va, sorted(ds)); continue
    d = ds.pop()
    if va in C:
        if C[va]["delta"] != d: print("differs from calls.json", va, C[va]["delta"], d)
        continue
    C[va] = {"delta": d}; add += 1
print("added", add, "measured deltas;", len(C), "total")
json.dump(C, open(sys.argv[2], "w"), indent=0)
