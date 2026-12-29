#!/usr/bin/env python3
# hunt2 (2026-10-31): x87 stack delta (values left minus taken) of guest functions by a depth-only walk of every path (no
# semantics: x86c refuses functions for reasons that do not matter to the delta, e.g. SETLE, FCOM flags over a label).
# For DIN = 0, 1, 2 (values taken): walk the control flow from the entry (direct jumps, Jcc both ways, jump tables bounded
# as x86c does incl. the two-level form, calls with the callee's delta, recursively derived), each instruction's depth effect;
# a DIN is refused on an underflow, an ST(i) beyond the depth, a join with two depths, an unknown x87 instruction or an
# indirect jump / call; the first DIN with one depth at every RET gives delta = depth - DIN. The result is a hypothesis the
# hunt2 verify checks (the status word's TOP and the x87 values are compared at every recorded call).
# Usage: depth.py EXE IN.json OUT.json VA... (listings in build/hm2/dl); prints what it decided and why.
import json, os, re, struct, subprocess, sys
exe, cj, out = sys.argv[1], sys.argv[2], sys.argv[3]
C = json.load(open(cj)); T = "build/hm2/dl"; os.makedirs(T, exist_ok=True)
b = open(exe, "rb").read(); pe = struct.unpack_from("<I", b, 0x3C)[0]
nsec = struct.unpack_from("<H", b, pe + 6)[0]; opt = struct.unpack_from("<H", b, pe + 20)[0]
base = struct.unpack_from("<I", b, pe + 24 + 28)[0]; secs = []
for i in range(nsec):
    o = pe + 24 + opt + 40 * i; vs, va_, rs, ro = struct.unpack_from("<IIII", b, o + 8); secs.append((base + va_, max(vs, rs), ro))
def rd(va, n=4):
    for sva, sz, ro in secs:
        if sva <= va < sva + sz: return int.from_bytes(b[ro + va - sva: ro + va - sva + n], "little")
    raise KeyError("%x outside the image" % va)
def listing(va):
    p = "%s/%s.s" % (T, va)
    if not os.path.exists(p):
        r = subprocess.run(["objdump", "-d", "--x86-asm-syntax=intel", "--no-show-raw-insn", "--start-address=0x" + va,
                            "--stop-address=0x%x" % (int(va, 16) + 0x6000), exe], capture_output=True, text=True).stdout.split("\n")[6:]
        L = []
        for l in r:
            l = re.sub(r" <[^>]*>", "", l)
            if "int3" in l: break
            L.append(l)
        open(p, "w").write("\n".join(L) + "\n")
    ins, order = {}, []
    for l in open(p):
        m = re.match(r"\s*([0-9a-f]+):\s+(\w+)\s*(.*)", l.rstrip())
        if m: a = int(m.group(1), 16); ins[a] = (m.group(2), m.group(3).strip()); order.append(a)
    return ins, order
PUSH = {"fld", "fild", "fld1", "fldz", "fldpi", "fldl2e", "fldl2t", "fldlg2", "fldln2", "fbld", "fsincos", "fptan"}
POP = {"fstp", "fistp", "fisttp", "fcomp", "fucomp", "ficomp", "fcomip", "fucomip", "faddp", "fsubp", "fmulp", "fdivp", "fsubrp",
       "fdivrp", "fbstp", "fyl2x", "fpatan", "fyl2xp1"}
POP2 = {"fcompp", "fucompp"}
ZERO = {"fst", "fist", "fcom", "fucom", "ficom", "fcomi", "fucomi", "fxch", "fchs", "fabs", "fadd", "fsub", "fmul", "fdiv", "fsubr",
        "fdivr", "fiadd", "fisub", "fimul", "fidiv", "fisubr", "fidivr", "fsqrt", "fsin", "fcos", "frndint", "fscale", "fnstsw",
        "fnstcw", "fldcw", "fstsw", "fstcw", "ftst", "fxam", "f2xm1", "fprem", "fprem1", "fnclex", "fwait", "wait", "fxtract",
        "fcmovb", "fcmove", "fcmovbe", "fcmovu", "fcmovnb", "fcmovne", "fcmovnbe", "fcmovnu", "fnop"}
def need(mn, ops):   # the depth an x87 instruction needs before it runs
    sts = [int(x) for x in re.findall(r"st\((\d)\)", ops)]
    if re.search(r"\bst\b(?!\()", ops): sts.append(0)
    if mn in ("fld", "fild", "fld1", "fldz", "fldpi", "fldl2e", "fldl2t", "fldlg2", "fldln2", "fbld", "fnstsw", "fnstcw", "fldcw",
              "fstsw", "fstcw", "fnclex", "fwait", "wait", "fnop"):
        return (max(sts) + 1) if mn == "fld" and sts else 0
    if mn in ("fcompp", "fucompp") or (mn in ("fcom", "fcomp", "fucom", "fucomp", "fxch") and not ops): return 2
    if mn in ("faddp", "fsubp", "fmulp", "fdivp", "fsubrp", "fdivrp") and not ops: return 2
    if mn in ("fyl2x", "fpatan", "fyl2xp1", "fprem", "fprem1", "fscale"): return 2
    return max([1] + [s + 1 for s in sts])
busy = set(); why = {}; FAIL = set(); assumed = set()
def tables(ins, order):
    JT = {}
    for i, a in enumerate(order):
        mn, ops = ins[a]; m = re.match(r"dword ptr \[4\*(\w+) \+ 0x([0-9a-f]+)\]$", ops)
        if mn != "jmp" or not m: continue
        r, tab = m.group(1), int(m.group(2), 16); n = None
        prev = ins[order[i - 1]] if i else ("", "")
        mi = re.match(r"(\w+), byte ptr \[(\w+) \+ 0x([0-9a-f]+)\]$", prev[1])
        if prev[0] == "movzx" and mi and mi.group(1) == r:
            for k in range(max(0, i - 4), i - 1):
                mm = re.match(r"(\w+), (0x[0-9a-f]+|\d+)$", ins[order[k]][1])
                if ins[order[k]][0] == "cmp" and mm and mm.group(1) == mi.group(2): n1 = int(mm.group(2), 0) + 1; n = max(rd(int(mi.group(3), 16) + j, 1) for j in range(n1)) + 1
        else:
            for k in range(max(0, i - 3), i):
                mm = re.match(r"(\w+), (0x[0-9a-f]+|\d+)$", ins[order[k]][1])
                if ins[order[k]][0] == "cmp" and mm and mm.group(1) == r: n = int(mm.group(2), 0) + 1
        if n is not None: JT[a] = [rd(tab + 4 * k) for k in range(n)]
    return JT
def walk(va, din):
    ins, order = listing(va); JT = tables(ins, order); nxt = {order[i]: order[i + 1] for i in range(len(order) - 1)}
    seen = {}; work = [(int(va, 16), din)]; rets = set()
    while work:
        a, d = work.pop()
        while True:
            if a in seen:
                if seen[a] != d: return None, "join at %x with depths %d / %d" % (a, seen[a], d)
                break
            seen[a] = d
            if a not in ins: return None, "no instruction at %x" % a
            mn, ops = ins[a]
            if mn.startswith("f"):
                if mn not in PUSH | POP | POP2 | ZERO: return None, "x87 %s at %x" % (mn, a)
                if d < need(mn, ops): return None, "underflow at %x %s %s (depth %d)" % (a, mn, ops, d)
                d += 1 if mn in PUSH else -1 if mn in POP else -2 if mn in POP2 else 0
                if d > 8: return None, "overflow at %x" % a
            elif mn == "call":
                m = re.match(r"0x([0-9a-f]+)$", ops)
                if not m:   # (IDELTA=n env: an indirect callee's delta assumed n, e.g. the allocator vtable call at 0x476C53)
                    if "IDELTA" not in os.environ: return None, "indirect call at %x" % a
                    d += int(os.environ["IDELTA"]); assumed.add(va); a = nxt[a]; continue
                t = m.group(1)
                dd = delta(t)
                if dd is None: return None, "callee %s undecided" % t
                d += dd
                if d < 0: return None, "callee %s underflows at %x" % (t, a)
            elif mn in ("ret", "retn"):
                rets.add(d); break
            elif mn == "jmp":
                if a in JT: work += [(t, d) for t in JT[a]]; break
                m = re.match(r"0x([0-9a-f]+)$", ops)
                if not m: return None, "indirect jump at %x" % a
                t = int(m.group(1), 16)
                if t not in ins and (t < int(va, 16) or t > order[-1]):   # a tail jump into another function: its delta, then as RET
                    dd = delta("%x" % t)
                    if dd is None: return None, "tail callee %x undecided" % t
                    if d + dd < 0: return None, "tail callee %x underflows" % t
                    rets.add(d + dd); break
                a = t; continue
            elif mn.startswith("j"):
                m = re.match(r"0x([0-9a-f]+)$", ops)
                if not m: return None, "odd jump at %x" % a
                work.append((int(m.group(1), 16), d))
            if a not in nxt: return None, "fell off the listing at %x" % a
            a = nxt[a]
    if len(rets) != 1: return None, "depths at the RETs %s" % sorted(rets)
    return rets.pop() - din, "din %d" % din
def delta(va):
    if va in C: return C[va]["delta"]
    if va in busy or va in FAIL: return None
    busy.add(va); res, last = None, ""
    for din in (0, 1, 2):
        res, last = walk(va, din)
        if res is not None: break
    busy.discard(va)
    if res is None: why[va] = "UNDECIDED (%s)" % last; FAIL.add(va); return None
    C[va] = {"delta": res}; why[va] = "depth walk " + last + (" (indirect calls assumed IDELTA)" if va in assumed else ""); return res
if __name__ == "__main__":
    for va in sys.argv[4:]: delta(va)
    for k, v in sorted(why.items()): print(k, C.get(k, {}).get("delta"), v)
    json.dump(C, open(out, "w"), indent=0)
