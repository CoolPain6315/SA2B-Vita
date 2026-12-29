#!/usr/bin/env python3
"""qw3: translate one guest function with x86c; callees without a known x87 delta get delta 0 (recorded in the printed list)
and the run is repeated. Usage: try.py VA CALLS.json OUT.c  (listing build/qw3/VA.n.s). Env passes through (X86C_*)."""
import json, os, re, subprocess, sys
va, cj, out = sys.argv[1:4]
C = json.load(open(cj)); added = []
for _ in range(60):
    json.dump(C, open(cj + ".try", "w"))
    r = subprocess.run(["python3", "-I", "tools/x87sem/x86c/x86c.py", "build/qw3/%s.n.s" % va, os.environ.get("QW3_START", va), va, cj + ".try"], capture_output=True, text=True)
    if r.returncode == 0:
        open(out, "w").write(r.stdout); print(va, "OK", "lines", r.stdout.count("\n"), "assumed-delta0:", " ".join(added)); sys.exit(0)
    m = re.search(r"KeyError: '([0-9a-f]{6,8})'", r.stderr)
    if m: C[m.group(1)] = {"delta": 0}; added.append(m.group(1)); continue
    print(va, "FAIL", r.stderr.strip().split("\n")[-1][:150], "assumed:", " ".join(added)); sys.exit(1)
print(va, "FAIL loop")
