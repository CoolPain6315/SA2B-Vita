#!/usr/bin/env python3
# hunt (2026-10-31): static x87 stack delta (values left minus taken) of guest functions not measured by the probe (HM_DELTA):
# a function whose listing (to its first int3) has no x87 instruction and only delta-known callees with delta 0 gets 0;
# otherwise x86c.py is tried with (DIN, DOUT) in (0,0) (0,1) (1,1) (1,0) (2,1) and the first that translates is taken (recursive on
# callees). Usage: deltas.py EXE calls.json OUT.json VA... ; prints what it decided and why.
import json, os, re, subprocess, sys
exe, cj, out = sys.argv[1], sys.argv[2], sys.argv[3]
C = json.load(open(cj)); T = "build/qw3/asm"; os.makedirs(T, exist_ok=True)
X87 = re.compile(r"\sf[a-z]+\s|\sf[a-z]+$")
def lst(va):
    p = "%s/%s.n.s" % (T, va)
    if not os.path.exists(p):
        r = subprocess.run(["objdump", "-d", "--x86-asm-syntax=intel", "--no-show-raw-insn", "--start-address=0x" + va,
                            "--stop-address=0x%x" % (int(va, 16) + 0x3000), exe], capture_output=True, text=True).stdout.split("\n")[6:]
        L = []
        for l in r:
            l = re.sub(r" <\.textd[^>]*>", "", l)
            if "int3" in l: break
            if l.split()[1:2] == ["nop"]: continue
            L.append(l)
        open(p, "w").write("\n".join(L) + "\n")
    return open(p).read()
busy = set()
def tails(s):   # qw3: `jmp VA` leaving the listing = tail call (X86C_TAIL)
    ad = {int(l.split(":")[0], 16) for l in s.split("\n") if ":" in l}
    return {m for m in re.findall(r"\bjmp\s+0x([0-9a-f]+)", s) if int(m, 16) not in ad}
def delta(va, why):
    if va in C: return C[va]["delta"]
    if va in busy: why[va + '~cycle'] = 'assumed 0 (recursion)'; C.setdefault(va, {'delta': 0}); return 0
    busy.add(va)
    s = lst(va)
    calls = sorted(set(re.findall(r"call\s+0x([0-9a-f]+)", s)) | tails(s))
    for c in calls:
        if c != va and delta(c, why) is None: busy.discard(va); return None
    has = any(X87.search(" " + l.split("\t", 1)[-1] + " ") for l in s.split("\n") if ":" in l)
    if not has and all(C.get(c, {"delta": 0})["delta"] == 0 for c in calls if c != va):
        C[va] = {"delta": 0}; why[va] = "no x87"; busy.discard(va); return 0
    json.dump(C, open(cj + ".tmp", "w"))
    for din, dout in ((0, 0), (0, 1), (1, 1), (1, 0), (2, 1)):
        env = dict(os.environ, X86C_EXE=exe, X86C_FNSTSW_STATE="1", X86C_DIN=str(din), X86C_DOUT=str(dout), X86C_TAIL=",".join(tails(s)))
        r = subprocess.run(["python3", "-I", "tools/x87sem/x86c/x86c.py", "%s/%s.n.s" % (T, va), va, va, cj + ".tmp"], capture_output=True, text=True, env=env)
        if r.returncode == 0:
            C[va] = {"delta": dout - din}; why[va] = "x86c din %d dout %d" % (din, dout); busy.discard(va); return dout - din
        last = (r.stderr.strip().split("\n") or [""])[-1]
    why[va] = "UNDECIDED (%s)" % last[:80]; busy.discard(va); return None
why = {}
for va in sys.argv[4:]:
    d = delta(va, why)
for k, v in sorted(why.items()): print(k, C.get(k, {}).get("delta"), v)
json.dump(C, open(out, "w"), indent=0)
