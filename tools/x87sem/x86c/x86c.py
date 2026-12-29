# x86c.py: translate one loop-carrying, x87-using guest function (llvm-objdump Intel listing) into a C body.
# Model: integer registers are C uint32 variables (eax..edi, esp dynamic); the x87 stack is a C double array x[8] with
# a depth known statically at every instruction (checked at joins); flags are kept symbolically up to their Jcc;
# every branch target is a C label (blocks joined there with equal x87 depth); calls go through the guest stack
# exactly like the guest (return address pushed), with the x87 stack handed over in the state's register slots.
# usage: x86c.py listing.s START SELF  calls.json   -> C statements on stdout
import re, sys, json
import os
FCC_GLOBAL = os.environ.get('X86C_FCC_GLOBAL') == '1'   # qw2: the last x87 compare's condition codes live in a function-level variable (an FNSTSW in another block than its FCOM)
FCC_G0 = 'fcc_g' if FCC_GLOBAL else None
lst = sys.argv[1]; START = int(sys.argv[2], 16); SELFVA = int(sys.argv[3], 16)
CALLS = json.load(open(sys.argv[4]))     # {"hexva": {"delta": n, "name": "sub_x", "native": bool}}
ins = {}; order = []
for l in open(lst):
    m = re.match(r"\s*([0-9a-f]+):\s+(\w+)\s*(.*)", l.rstrip())
    if not m: continue
    a = int(m.group(1), 16); mn = m.group(2); ops = m.group(3).strip()
    if mn == "rep": mn, ops = "rep " + ops.split()[0], " ".join(ops.split()[1:])
    ins[a] = (mn, re.sub(r"\s*<.*>$", "", ops)); order.append(a)
nxt = {order[i]: order[i + 1] for i in range(len(order) - 1)}
# switch jump tables `jmp dword ptr [4*reg + TABLE]` (bounded by a `cmp reg, N` + `ja` just before): the entries are read
# from the PE image named by the environment variable X86C_EXE
import os, struct
JT = {}
def pe_reader(path):
    b = open(path, "rb").read(); pe = struct.unpack_from("<I", b, 0x3C)[0]
    nsec = struct.unpack_from("<H", b, pe + 6)[0]; opt = struct.unpack_from("<H", b, pe + 20)[0]
    base = struct.unpack_from("<I", b, pe + 24 + 28)[0]; secs = []
    for i in range(nsec):
        o = pe + 24 + opt + 40 * i
        vs, va, rs, ro = struct.unpack_from("<IIII", b, o + 8); secs.append((base + va, max(vs, rs), ro))
    def rd(va):
        for sva, sz, ro in secs:
            if sva <= va < sva + sz: return struct.unpack_from("<I", b, ro + va - sva)[0]
        raise SystemExit("jump table entry at %x outside the image" % va)
    return rd
for i, a in enumerate(order):
    mn, ops = ins[a]; m = re.match(r"dword ptr \[4\*(\w+) \+ 0x([0-9a-f]+)\]$", ops)
    if mn == "jmp" and m:
        r, tab = m.group(1), int(m.group(2), 16); n = None
        # a byte-table lookup right before the jump (`movzx r, byte ptr [r + BTAB]`) makes the nearby `cmp r, N` the bound of the BYTE table, not of the
        # dword table: left to the two-level code below (0x6BF610's second switch; qw1 2026-12-12). Listings without that pattern are unchanged.
        two_level = i > 0 and ins[order[i - 1]][0] == "movzx" and re.match(r"(\w+), byte ptr \[(\w+) \+ 0x[0-9a-f]+\]$", ins[order[i - 1]][1]) is not None
        for k in range(max(0, i - 3) if not two_level else i, i):
            mm = re.match(r"(\w+), (0x[0-9a-f]+|\d+)$", ins[order[k]][1])
            if ins[order[k]][0] == "cmp" and mm and mm.group(1) == r: n = int(mm.group(2), 0) + 1
        if "X86C_EXE" not in os.environ: raise SystemExit("jump table at %x: set X86C_EXE to the game executable" % a)
        rdva = pe_reader(os.environ["X86C_EXE"])
        if n is None:
            # two-level switch (added 2026-11-05 for 0x56F180): `cmp r, N; ja default; movzx r, byte ptr [r + BTAB]; jmp [4*r + TABLE]`:
            # the bound N is on the register before the byte-table lookup; the table has max(BTAB[0..N]) + 1 dword entries
            mz = None
            for k in range(max(0, i - 4), i):
                mm = re.match(r"(\w+), byte ptr \[(\w+) \+ 0x([0-9a-f]+)\]$", ins[order[k]][1])
                if ins[order[k]][0] == "movzx" and mm and mm.group(1) == r: mz = (k, int(mm.group(3), 16), mm.group(2))   # (qw2: the byte-table index register may differ from the jump register: movzx edx, [eax + BTAB])
            if mz:
                nb = None
                for k in range(max(0, mz[0] - 6), mz[0]):
                    mm = re.match(r"(\w+), (0x[0-9a-f]+|\d+)$", ins[order[k]][1])
                    if ins[order[k]][0] == "cmp" and mm and mm.group(1) == mz[2]: nb = int(mm.group(2), 0) + 1
                if nb is not None:
                    n = 1 + max((rdva(mz[1] + (j & ~3)) >> (8 * (j & 3))) & 0xFF for j in range(nb))
        if n is None: raise SystemExit("jump table at %x without a bound" % a)
        JT[a] = (r, [rdva(tab + 4 * k) for k in range(n)])
J = set()
for a, (r, ts) in JT.items(): J.update(ts)
for a, (mn, ops) in ins.items():
    if mn.startswith("j"):
        m = re.match(r"0x([0-9a-f]+)$", ops)
        if m: J.add(int(m.group(1), 16))
        if mn != "jmp" and a in nxt: J.add(nxt[a])
out = []; R32 = ["eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"]
R16 = {"ax": "eax", "cx": "ecx", "dx": "edx", "bx": "ebx", "si": "esi", "di": "edi", "bp": "ebp"}
R8 = {"al": ("eax", 0), "cl": ("ecx", 0), "dl": ("edx", 0), "bl": ("ebx", 0), "ah": ("eax", 8), "ch": ("ecx", 8), "dh": ("edx", 8), "bh": ("ebx", 8)}
def E(*a): out.append("    " + " ".join(a))
def ea(op):
    m = re.match(r"(?:(byte|word|dword|qword) ptr )?(fs:)?\[(.*)\]$", op); assert m, op
    terms = m.group(3).replace(" ", "").replace("-", "+-").split("+")
    parts = ["fsbase"] if m.group(2) else []   # FS-relative (the TEB): fsbase comes from the native's prologue
    for t in terms:
        if not t: continue
        if t in R32: parts.append(t)
        elif re.match(r"^\d\*\w+$", t) or re.match(r"^\w+\*\d$", t):
            k, r = t.split("*") if t[0].isdigit() else t.split("*")[::-1]; parts.append("%s*%s" % (k, r))
        else:
            neg = t.startswith("-"); v = int(t.lstrip("-"), 16 if "0x" in t else 10); parts.append("0x%xu" % ((-v) & 0xffffffff if neg else v))
    return "(uint32_t)(" + " + ".join(parts) + ")", m.group(1)
def rd(op):
    op = op.strip()
    if op in R32: return op
    if op in R16: return "(%s & 0xFFFFu)" % R16[op]
    if op in R8: r, sh = R8[op]; return "((%s >> %d) & 0xFFu)" % (r, sh)
    if re.match(r"^-?(0x[0-9a-f]+|\d+)$", op): return "0x%xu" % (int(op, 0) & 0xffffffff)
    a, sz = ea(op)
    return {"dword": "rd32(g + %s)" % a, "word": "rd16z(g + %s)" % a, "byte": "(uint32_t)g[%s]" % a}[sz or "dword"]
def wr(op, v):
    op = op.strip()
    if op in R32: E("%s = %s;" % (op, v)); return
    if op in R16: E("%s = (%s & 0xFFFF0000u) | ((%s) & 0xFFFFu);" % (R16[op], R16[op], v)); return
    if op in R8: r, sh = R8[op]; E("%s = (%s & ~(0xFFu << %d)) | (((%s) & 0xFFu) << %d);" % (r, r, sh, v, sh)); return
    a, sz = ea(op)
    E({"dword": "wr32(g + %s, %s);", "word": "wr16(g + %s, %s);", "byte": ("wr8(g + %s, %s);" if os.environ.get("X86C_WR8") == "1" else "g[%s] = (u8)(%s);")}[sz or "dword"] % (a, v))   # (X86C_WR8=1, qw2: byte stores through wr8 so a verify copy can journal them)
n = [0]
def tmp(ty, expr): v = "t%d" % n[0]; n[0] += 1; E("const %s %s = %s;" % (ty, v, expr)); return v
def fmem(op):
    a, sz = ea(op)
    return ("ldd(g + %s)" % a) if sz == "qword" else ("(double)ldf(g + %s)" % a)
def st(op): return 0 if op.strip() == "st" else int(re.match(r"st\((\d)\)", op.strip()).group(1))
seen = {}; work = [(START, 0)]
def label(a): return "L_%x" % a
def setx(X):
    # parallel assignment of the x87 values into x[] (the right-hand sides may name x[] slots themselves)
    ch = [(i, v) for i, v in enumerate(X) if v != "x[%d]" % i]
    if not ch: return
    E("{ " + " ".join("const double n%d_ = %s;" % (i, v) for i, v in ch) + " " + " ".join("x[%d] = n%d_;" % (i, i) for i, v in ch) + " }")
CARRY = {}
FLC = os.environ.get("X86C_FLC") == "1"
def of(flags):
    # (qw3) the overflow flag of the last producer as a C expression, None when not known
    k = flags.get("k")
    if k == "carried": return None if not FLC else "fl_o"
    if k in ("cmp", "cmp16", "cmp8"):
        bits = 32 if k == "cmp" else 16 if k == "cmp16" else 8
        return "((int64_t)(int%d_t)(uint%d_t)%s - (int64_t)(int%d_t)(uint%d_t)%s) != (int64_t)(int%d_t)(uint%d_t)(%s - %s)" % (bits, bits, flags["a"], bits, bits, flags["b"], bits, bits, flags["a"], flags["b"])
    if k == "sub":
        return "((int64_t)(int32_t)%s - (int64_t)(int32_t)%s) != (int64_t)(int32_t)(%s - %s)" % (flags["a"], flags["b"], flags["a"], flags["b"])
    if k == "logic" and "nega" not in flags: return "0"
    if k == "mulof": return flags["c"]
    return None
def zs(flags):
    k = flags.get("k")
    if k in ("cmp", "cmp16", "cmp8"):
        bits = 32 if k == "cmp" else 16 if k == "cmp16" else 8
        A, B = flags["a"], flags["b"]
        return "(uint%d_t)%s == (uint%d_t)%s" % (bits, A, bits, B), "((int%d_t)(uint%d_t)(%s - %s) < 0)" % (bits, bits, A, B)
    if k in ("sub", "dec", "inc"): return "%s == 0" % flags["r"], "((int32_t)%s < 0)" % flags["r"]
    if k == "logic": sz = flags.get("sz", 32); return "%s == 0" % flags["r"], "((int%d_t)%s < 0)" % (sz, flags["r"])
    if k == "carried": return "fl_z", "fl_s"
    return None
def cf(flags):
    # the carry flag of the last flag producer, as a C expression (for SBB/ADC); None when it is not known
    k = flags.get("k")
    if k in ("cmp", "cmp16", "cmp8"):
        bits = 32 if k == "cmp" else 16 if k == "cmp16" else 8
        return "((uint%d_t)%s < (uint%d_t)%s)" % (bits, flags["a"], bits, flags["b"])
    if k == "sub": return "(%s < %s)" % (flags["a"], flags["b"])
    if k == "carried" and FLC: return "fl_c"   # (qw3, X86C_FLC=1: the carry carried over a join in the function-level fl_c; 2 = unknown, trapped by SBB/ADC)
    if k == "carried_zs" and "c" in flags: return flags["c"]   # (qw3: SBB r, r leaves CF as it was)
    if k == "mulof": return flags["c"]   # (qw3) MUL / IMUL r/m: CF = OF = the high half is significant
    if k == "logic": return "(%s != 0u)" % flags["nega"] if "nega" in flags else "0"   # NEG: CF = (source != 0)
    return None
# FLDCW/FNSTCW/FISTP (only emitted for listings that contain FLDCW, so earlier outputs are unchanged): the generated code
# keeps the guest CW in the wrapper's state (X86C_FNSTCW() reads it, X86C_FLDCW(v) loads it); the host rounding mode
# follows the CW's RC lazily: X86C_RCSYNC() before every rounding x87 operation, call and ret after a FLDCW (the
# translated FLDCW sets it at once; nothing between can observe the difference). FISTP rounds by the CW's RC.
HAS_FLDCW = any(mn == "fldcw" for mn, _ in ins.values())
TAIL = {int(v, 16) for v in os.environ.get("X86C_TAIL", "").split(",") if v}   # `jmp VA` into these functions = tail call
EXACT87 = ("fld", "fild", "fld1", "fldz", "fxch", "fistp", "fnstcw", "fldcw", "fnstsw", "fchs", "fabs",
           "fcom", "fcomp", "fcompp", "fucom", "fucomp", "fucompp")
def goto(a, depth, X, flags=None):
    # materialise the x87 values into x[] (and ZF/SF for a Jcc after the label) and jump
    setx(X)
    if flags and flags.get("k") != "carried" and zs(flags): z, sg = zs(flags); E("fl_z = %s; fl_s = %s;" % (z, sg))
    if FLC and not (flags and flags.get("k") == "carried"):
        cfx = cf(flags) if flags else None
        E("fl_c = %s;" % ("(int)(%s)" % cfx if cfx else "2"))
        ofx = of(flags) if flags else None
        E("fl_o = %s;" % ("(int)(%s)" % ofx if ofx else "2"))
    if a in seen: assert seen[a] == depth, "x87 depth %d vs %d at %x" % (depth, seen[a], a)
    else: seen[a] = depth; work.append((a, depth))
    E("goto %s;" % label(a))
def block(a, depth):
    X = ["x[%d]" % i for i in range(depth)]
    flags = {"k": "carried"}; fccs = {}   # fccs: the last x87 compare's condition codes (integer instructions clear `flags`, not the x87 status; qw1 2026-12-12)
    E("%s: COVX(0x%x);" % (label(a), a))
    rcdirty = HAS_FLDCW
    while True:
        if a not in ins: raise SystemExit("no instruction at %x" % a)
        if a in J and out[-1] != "    %s: COVX(0x%x);" % (label(a), a):
            goto(a, len(X), X, flags); return
        mn, ops = ins[a]; aa = [o.strip() for o in ops.split(",")] if ops else []
        if mn in ("rol", "ror") and len(aa) == 1: aa.append("1")   # `rol r` = rotate by 1 (objdump omits the count; qw1 2026-12-12)
        out.append("    /* %x %s %s */" % (a, mn, ops))
        nx = nxt.get(a)
        if rcdirty and ((mn.startswith("f") and mn not in EXACT87 and not (mn in ("fst", "fstp") and not aa[0].startswith("dword")))
                        or mn in ("call", "ret")):
            E("X86C_RCSYNC();"); rcdirty = False
        if mn == "mov": (wr(aa[0], rd(aa[1])) if aa[0] != aa[1] else None)
        elif mn == "movzx": wr(aa[0], rd(aa[1]))
        elif mn == "movsx":
            src = rd(aa[1]); a_, sz = (None, None)
            if aa[1] in R16 or aa[1].startswith("word"): wr(aa[0], "(uint32_t)(int32_t)(int16_t)%s" % src)
            else: wr(aa[0], "(uint32_t)(int32_t)(int8_t)%s" % src)
        elif mn == "lea": wr(aa[0], ea(aa[1])[0])
        elif mn in ("add", "sub", "and", "or", "xor", "imul") and len(aa) == 2:
            o = {"add": "+", "sub": "-", "and": "&", "or": "|", "xor": "^", "imul": "*"}[mn]
            x = rd(aa[0]); y = rd(aa[1])
            # X86C_SIZED_FLAGS=1 (hunt, 2026-10-31): a 16- / 8-bit destination's result (and so ZF / SF for a Jcc) is the
            # sign-extended operand-size value (default off: the earlier outputs are unchanged; there the flags were the
            # 32-bit sum, wrong for e.g. `add word ptr [m], dx` / `jne` at 0x48ED40); a Jcc on a sized sub has no rule (stops);
            # a sized imul is refused
            sz_ = 16 if aa[0] in R16 or aa[0].startswith("word") else 8 if aa[0] in R8 or aa[0].startswith("byte") else 32
            if os.environ.get("X86C_SIZED_FLAGS") == "1" and sz_ != 32:
                if mn == "imul": raise SystemExit("sized imul at %x: not modelled" % a)
                r = "0u" if (mn == "xor" and aa[0] == aa[1]) else tmp("uint32_t", "(uint32_t)(int32_t)(int%d_t)(%s %s %s)" % (sz_, x, o, y))
                flags.clear(); flags.update(k="logic" if mn != "sub" else "sized", r=r)
                if aa[0] in R16: r = "(%s & 0xFFFFu)" % r
                wr(aa[0], r)
            else:
                if mn == "xor" and aa[0] == aa[1]: r = "0u"
                else: r = tmp("uint32_t", "(uint32_t)(%s %s %s)" % (x, o, y))
                if mn in ("sub",): flags.clear(); flags.update(k="sub", a=tmp("uint32_t", x) if not x.startswith("t") else x, b=y, r=r)
                else: flags.clear(); flags.update(k="logic", r=r)
                if aa[0] in R16: r = "(%s & 0xFFFFu)" % r
                wr(aa[0], r)
        elif mn == "imul" and len(aa) == 3:
            r = tmp("uint32_t", "(uint32_t)(%s * %s)" % (rd(aa[1]), rd(aa[2]))); wr(aa[0], r); flags.clear(); flags.update(k="logic", r=r)
        elif mn in ("inc", "dec"):
            x = rd(aa[0]); r = tmp("uint32_t", "(uint32_t)(%s %s 1u)" % (x, "+" if mn == "inc" else "-"))
            wr(aa[0], r); flags.clear(); flags.update(k=mn, a=x, r=r)
        elif mn == "neg":
            x = rd(aa[0]); r = tmp("uint32_t", "(uint32_t)(0u - %s)" % x); wr(aa[0], r); flags.clear(); flags.update(k="logic", r=r, nega=r)
        elif mn in ("shl", "shr", "sar") and len(aa) > 1 and aa[1] == "cl":
            # count in CL (masked to 5 bits; a zero count leaves the flags, so none are kept for a Jcc)
            x = rd(aa[0]); c = "(ecx & 31u)"
            r = {"shl": "(uint32_t)(%s << %s)", "shr": "(uint32_t)(%s >> %s)", "sar": "(uint32_t)((int32_t)%s >> %s)"}[mn] % (x, c)
            r = tmp("uint32_t", r); wr(aa[0], r); flags.clear()
        elif mn in ("shl", "shr", "sar"):
            x = rd(aa[0]); c = int(aa[1], 0) if len(aa) > 1 else 1
            r = {"shl": "(uint32_t)(%s << %d)", "shr": "(uint32_t)(%s >> %d)", "sar": "(uint32_t)((int32_t)%s >> %d)"}[mn] % (x, c)
            r = tmp("uint32_t", r); wr(aa[0], r); flags.clear(); flags.update(k="logic", r=r)
        elif mn == "cmp":
            x = tmp("uint32_t", rd(aa[0])); y = tmp("uint32_t", rd(aa[1]))
            if aa[0] in R16 or aa[0].startswith("word"): flags.clear(); flags.update(k="cmp16", a=x, b=y)
            elif aa[0] in R8 or aa[0].startswith("byte"): flags.clear(); flags.update(k="cmp8", a=x, b=y)
            else: flags.clear(); flags.update(k="cmp", a=x, b=y)
        elif mn == "test":
            if aa[0] == "ah": flags.clear(); flags.update(k="sw", r="((ax_sw >> 8) & %s)" % rd(aa[1]))
            else:
                r = tmp("uint32_t", "(%s & %s)" % (rd(aa[0]), rd(aa[1])))
                sz = 8 if (aa[0] in R8 or aa[0].startswith("byte")) else 16 if aa[0] in R16 else 32
                flags.clear(); flags.update(k="logic", r=r, sz=sz)
        elif mn in ("sete", "setne"):
            z = zs(flags)[0]; wr(aa[0], ("(uint32_t)(%s)" if mn == "sete" else "(uint32_t)!(%s)") % z)
        elif mn in ("setl", "setge", "setg", "setle") and flags.get("k") in ("cmp", "cmp16", "cmp8"):   # (qw2 2026-12-12: signed compares after a CMP; OF is exact via the wide subtraction)
            bits = 32 if flags["k"] == "cmp" else 16 if flags["k"] == "cmp16" else 8
            cmpx = "((int64_t)(int%d_t)(uint%d_t)%s %s (int64_t)(int%d_t)(uint%d_t)%s)" % (bits, bits, flags["a"], {"setl": "<", "setge": ">=", "setg": ">", "setle": "<="}[mn], bits, bits, flags["b"])
            wr(aa[0], "(uint32_t)%s" % cmpx)
        elif mn == "seto" and flags.get("k") == "mulof": wr(aa[0], "(uint32_t)%s" % flags["c"])   # (qw3 2026-12-12: 0x430B10 `mul edx; seto cl`)
        elif mn in ("setb", "setae") and cf(flags):   # (added 2026-10-30, drawwrap: 0x42134C setb cl after a cmp; flags unchanged)
            c_ = cf(flags); wr(aa[0], ("(uint32_t)%s" if mn == "setb" else "(uint32_t)!%s") % c_)
        elif mn == "jmp" and a not in JT and not re.match(r"0x[0-9a-f]+$", aa[0]):
            # register / memory indirect tail jump (added 2026-12-10, d3dw: 0x866E80 `jmp ecx` into the COM method): the target is read first, the
            # wrapper's TAILJMPI hands the registers over like a call but without a return address (the callee returns to our caller through the
            # one at ESP) and ends the body; the x87 stack must be empty, as at a ret
            assert not X, "x87 stack not empty at the indirect tail jump %x" % a
            tv = tmp("uint32_t", rd(aa[0])); E("TAILJMPI(%s);" % tv); E("goto out;"); return
        elif mn.startswith("j") and a not in JT:
            t = int(re.match(r"0x([0-9a-f]+)$", aa[0]).group(1), 16)
            if mn == "jmp" and t in TAIL:
                # tail jump into another function (added 2026-10-30, particle natives): the callee returns to our caller through
                # the return address already at ESP; the wrapper's TAILJMP(fn, va) hands the registers over like CALL (no
                # return address pushed) and ends the body (x87 stack must be empty, as at a ret)
                assert not X, "x87 stack not empty at the tail jump %x" % a
                E("TAILJMP(sub_%x, 0x%xu);" % (t, t)); E("goto out;"); return
            if mn == "jmp": goto(t, len(X), X, flags); return
            if "k" not in flags: raise SystemExit("Jcc without a known flag producer at %x" % a)
            k = flags["k"]
            def sgn(v, sz=32): return "((int%d_t)%s < 0)" % (sz, v)
            if k == "cmp" or k == "cmp16" or k == "cmp8":
                bits = 32 if k == "cmp" else 16 if k == "cmp16" else 8
                A, B = flags["a"], flags["b"]
                if bits != 32: A = "(uint%d_t)%s" % (bits, A); B = "(uint%d_t)%s" % (bits, B)
                si = "int%d_t" % bits
                c = {"je": "%s == %s" % (A, B), "jne": "%s != %s" % (A, B), "jb": "%s < %s" % (A, B), "jae": "%s >= %s" % (A, B),
                     "ja": "%s > %s" % (A, B), "jbe": "%s <= %s" % (A, B), "jl": "(%s)%s < (%s)%s" % (si, A, si, B),
                     "jge": "(%s)%s >= (%s)%s" % (si, A, si, B), "jg": "(%s)%s > (%s)%s" % (si, A, si, B),
                     "jle": "(%s)%s <= (%s)%s" % (si, A, si, B), "js": sgn("(uint32_t)(%s - %s)" % (A, B), bits), "jns": "!" + sgn("(uint32_t)(%s - %s)" % (A, B), bits)}[mn]
            elif k == "sub":
                A, B, Rr = flags["a"], flags["b"], flags["r"]
                c = {"je": "%s == 0" % Rr, "jne": "%s != 0" % Rr, "jb": "%s < %s" % (A, B), "jae": "%s >= %s" % (A, B),
                     "ja": "%s > %s" % (A, B), "jbe": "%s <= %s" % (A, B), "jl": "(int32_t)%s < (int32_t)%s" % (A, B),
                     "jge": "(int32_t)%s >= (int32_t)%s" % (A, B), "jg": "(int32_t)%s > (int32_t)%s" % (A, B),
                     "jle": "(int32_t)%s <= (int32_t)%s" % (A, B), "js": sgn(Rr), "jns": "!" + sgn(Rr)}[mn]
            elif k in ("dec", "inc"):
                A, Rr = flags["a"], flags["r"]; d = "1" if k == "dec" else "-1"
                c = {"je": "%s == 0" % Rr, "jne": "%s != 0" % Rr, "js": sgn(Rr), "jns": "!" + sgn(Rr),
                     "jg": "(int64_t)(int32_t)%s - (%s) > 0" % (A, d), "jle": "(int64_t)(int32_t)%s - (%s) <= 0" % (A, d),
                     "jl": "(int64_t)(int32_t)%s - (%s) < 0" % (A, d), "jge": "(int64_t)(int32_t)%s - (%s) >= 0" % (A, d)}[mn]
            elif k == "logic":
                Rr = flags["r"]; sz = flags.get("sz", 32)
                c = {"je": "%s == 0" % Rr, "jne": "%s != 0" % Rr, "js": sgn(Rr, sz), "jns": "!" + sgn(Rr, sz),
                     "jle": "(int%d_t)%s <= 0" % (sz, Rr), "jg": "(int%d_t)%s > 0" % (sz, Rr), "jl": sgn(Rr, sz), "jge": "!" + sgn(Rr, sz),
                     "jbe": "%s == 0" % Rr, "ja": "%s != 0" % Rr, "jb": "0", "jae": "1"}[mn]   # logic ops clear CF and OF
            elif k == "carried":
                if FLC and mn not in ("je", "jne", "js", "jns"): E("if (fl_c == 2 || fl_o == 2) __builtin_trap();")   # (qw3) unknown CF/OF on some path
                c = {"je": "fl_z", "jne": "!fl_z", "js": "fl_s", "jns": "!fl_s"}[mn] if not FLC else {"je": "fl_z", "jne": "!fl_z", "js": "fl_s", "jns": "!fl_s",
                     "jb": "fl_c", "jae": "!fl_c", "ja": "(!fl_c && !fl_z)", "jbe": "(fl_c || fl_z)", "jl": "(fl_s != fl_o)", "jge": "(fl_s == fl_o)",
                     "jg": "(!fl_z && fl_s == fl_o)", "jle": "(fl_z || fl_s != fl_o)"}[mn]
            elif k == "sw":
                Rr = flags["r"]
                c = {"je": "%s == 0" % Rr, "jne": "%s != 0" % Rr, "jp": "!par8(%s)" % Rr, "jnp": "par8(%s)" % Rr}[mn]
            else: raise SystemExit("flags %s for %s at %x" % (k, mn, a))
            E("if (%s) {" % c); goto(t, len(X), X, flags); E("}")
        elif mn == "cdq": E("edx = (uint32_t)((int32_t)eax >> 31);")
        elif mn == "cwde": E("eax = (uint32_t)(int32_t)(int16_t)(eax & 0xFFFFu);")
        elif mn == "not" and len(aa) == 1 and aa[0] in R32: wr(aa[0], tmp("uint32_t", "~%s" % rd(aa[0])))   # NOT leaves the flags
        elif mn in ("imul", "mul") and len(aa) == 1:
            if mn == "imul": r = tmp("int64_t", "(int64_t)(int32_t)eax * (int32_t)%s" % rd(aa[0]))
            else: r = tmp("uint64_t", "(uint64_t)eax * %s" % rd(aa[0]))
            E("eax = (uint32_t)%s; edx = (uint32_t)((uint64_t)%s >> 32);" % (r, r)); flags.clear()
            flags.update(k="mulof", c=tmp("uint32_t", "(%s)" % ("%s != (int64_t)(int32_t)%s" % (r, r) if mn == "imul" else "(edx != 0u)")))   # (qw3: SETO / SETB right after the multiply)
        elif mn == "xchg":
            x = tmp("uint32_t", rd(aa[0])); y = tmp("uint32_t", rd(aa[1])); wr(aa[0], y); wr(aa[1], x)
        elif mn in ("rol", "ror") and len(aa) == 2 and re.match(r"^(0x[0-9a-f]+|\d+)$", aa[1]):
            bits = 16 if aa[0] in R16 or aa[0].startswith("word") else 8 if aa[0] in R8 or aa[0].startswith("byte") else 32
            c = int(aa[1], 0) % bits; x = rd(aa[0]); msk = (1 << bits) - 1
            if mn == "ror": c = (bits - c) % bits
            r = tmp("uint32_t", "(uint32_t)(((%s << %d) | (%s >> %d)) & 0x%xu)" % (x, c, x, (bits - c) % bits, msk) if c else x)
            wr(aa[0], r); flags.clear()
        elif mn == "jmp" and a in JT:
            r, ts = JT[a]
            E("switch (%s) {" % r)
            for k, t in enumerate(ts): E("case %du:" % k); goto(t, len(X), X, None)
            E("default: __builtin_unreachable();"); E("}"); return
        # ---- stack / calls
        elif mn == "push": v = tmp("uint32_t", rd(aa[0])); E("esp -= 4; wr32(g + esp, %s);" % v)
        elif mn == "pop": v = tmp("uint32_t", "rd32(g + esp)"); E("esp += 4;"); wr(aa[0], v)
        elif mn == "leave": E("esp = ebp;"); v = tmp("uint32_t", "rd32(g + esp)"); E("esp += 4;"); wr("ebp", v)   # (qw2)
        elif mn == "call" and not re.match(r"0x([0-9a-f]+)$", aa[0]):
            # indirect call (register or memory operand; added 2026-10-24 for the CRI sound natives, sa2v_native_snd2.c):
            # the target is read before the push, as the guest does; the wrapper's CALLI goes through
            # __remill_function_call(state, target, memory) like the translated code. The callee's x87 delta comes from
            # the environment X86C_IDELTA (default 0). Listings without indirect calls translate exactly as before.
            tv = tmp("uint32_t", rd(aa[0])); dl = int(os.environ.get("X86C_IDELTA", "0"))
            # X86C_IDELTA_AT="va:delta,...": a per-call-site delta (overrides X86C_IDELTA there; 2026-12-10, p1-cri 0x83AA10)
            for it in filter(None, os.environ.get("X86C_IDELTA_AT", "").split(",")):
                k, v = it.split(":")
                if int(k, 16) == a: dl = int(v)
            setx(X)
            E("CALLI(%s, 0x%xu, %d, %d);" % (tv, nx, len(X), len(X) + dl))
            X = ["x[%d]" % i for i in range(len(X) + dl)]
        elif mn == "call":
            t = int(re.match(r"0x([0-9a-f]+)$", aa[0]).group(1), 16); c = CALLS["%x" % t]
            setx(X)
            E("CALL(sub_%x, 0x%xu, 0x%xu, %d, %d);" % (t, t, nx, len(X), len(X) + c["delta"]))
            X = ["x[%d]" % i for i in range(len(X) + c["delta"])]
        elif mn == "ret":
            if DOUT and len(X) == DOUT:   # ST-out convention (X86C_DOUT): values left in ST0.. for the caller
                setx(X); E("X86C_RET_ST(%d);" % DOUT); X = []
            assert not X, "x87 stack not empty at ret %x" % a
            E("esp += 4%s;" % ((" + " + aa[0]) if aa else "")); E("goto out;"); return
        elif mn == "rep stosd":   # DF = 0 as for rep movsd (qw1 2026-12-12, 0x6E8260)
            E("while (ecx) { wr32(g + edi, eax); edi += 4; ecx--; }")
        elif mn == "rep movsd":
            E("while (ecx) { wr32(g + edi, rd32(g + esi)); esi += 4; edi += 4; ecx--; }")
        # ---- x87
        elif mn == "fld":
            if aa[0].startswith(("dword", "qword")): X.insert(0, tmp("double", fmem(aa[0])))
            else: X.insert(0, X[st(aa[0])])
        elif mn == "fild": X.insert(0, tmp("double", "(double)(int32_t)%s" % rd(aa[0])))
        elif mn == "fld1": X.insert(0, "1.0")
        elif mn == "fldz": X.insert(0, "0.0")
        elif mn in ("fst", "fstp"):
            if aa[0].startswith("dword"): E("stf(g + %s, (float)%s);" % (ea(aa[0])[0], X[0]))
            elif aa[0].startswith("qword"): E("std_(g + %s, %s);" % (ea(aa[0])[0], X[0]))
            else: X[st(aa[0])] = X[0]
            if mn == "fstp": X.pop(0)
        elif mn == "fxch": i = st(aa[0]) if aa else 1; X[0], X[i] = X[i], X[0]
        elif mn == "fchs": X[0] = tmp("double", "-" + X[0])
        elif mn == "fabs": X[0] = tmp("double", "__builtin_fabs(%s)" % X[0])
        elif mn in ("fadd", "fsub", "fmul", "fsubr", "fdiv", "fdivr"):
            o = {"fadd": "+", "fsub": "-", "fmul": "*", "fsubr": "-", "fdiv": "/", "fdivr": "/"}[mn]; rev = mn in ("fsubr", "fdivr")
            if len(aa) == 1:
                y = fmem(aa[0]); X[0] = tmp("double", "R(%s %s %s)" % ((y, o, X[0]) if rev else (X[0], o, y)))
            elif aa[0] in ("st", "st(0)"):
                i = st(aa[1]); X[0] = tmp("double", "R(%s %s %s)" % ((X[i], o, X[0]) if rev else (X[0], o, X[i])))
            else:
                i = st(aa[0]); X[i] = tmp("double", "R(%s %s %s)" % ((X[0], o, X[i]) if rev else (X[i], o, X[0])))
        elif mn in ("fiadd", "fisub", "fimul", "fidiv", "fisubr", "fidivr") and aa[0].startswith("dword"):
            o = {"fiadd": "+", "fisub": "-", "fimul": "*", "fidiv": "/", "fisubr": "-", "fidivr": "/"}[mn]
            y = "(double)(int32_t)%s" % rd(aa[0])
            X[0] = tmp("double", "R(%s %s %s)" % ((y, o, X[0]) if mn.endswith("r") else (X[0], o, y)))
        elif mn in ("faddp", "fsubp", "fmulp", "fsubrp", "fdivp", "fdivrp"):
            o = {"faddp": "+", "fsubp": "-", "fmulp": "*", "fsubrp": "-", "fdivp": "/", "fdivrp": "/"}[mn]; rev = mn in ("fsubrp", "fdivrp")
            i = st(aa[0]) if aa else 1
            X[i] = tmp("double", "R(%s %s %s)" % ((X[0], o, X[i]) if rev else (X[i], o, X[0]))); X.pop(0)
        elif mn in ("fcom", "fcomp", "fcompp", "fucom", "fucomp", "fucompp"):
            other = "st(1)" if not aa else aa[0]
            b = fmem(other) if other.startswith(("dword", "qword")) else X[st(other)]
            flags["fcc"] = fccs["fcc"] = tmp("unsigned", "cmpcc(%s, %s)" % (X[0], b))
            if FCC_GLOBAL: E("fcc_g = %s;" % flags["fcc"])
            for _ in range(2 if mn.endswith("pp") else 1 if mn.endswith("p") else 0): X.pop(0)
        elif mn == "fnstsw" and os.environ.get("X86C_FNSTSW_STATE"):
            # the translated FNSTSW: the image is built from the state's status flags (the wrapper's X86C_FNSTSW macro)
            E("ax_sw = X86C_FNSTSW(%s, %du);" % (flags.get("fcc") or fccs.get("fcc") or FCC_G0, len(X)))
            E("eax = (eax & 0xFFFF0000u) | ax_sw;")
        elif mn == "fnstsw":
            E("ax_sw = swbase | %s | (((top0 - %du) & 7u) << 11);" % (flags.get("fcc") or fccs.get("fcc") or FCC_G0, len(X)))
            E("eax = (eax & 0xFFFF0000u) | ax_sw;")
        # ---- additions for 0x5DEA20 (logic4): x87 control word, FISTP, integer division, SBB/ADC, NEG's carry
        elif mn == "fnstcw" and aa[0].startswith("word"): E("wr16(g + %s, X86C_FNSTCW());" % ea(aa[0])[0])
        elif mn == "fldcw" and aa[0].startswith("word"): E("X86C_FLDCW(rd16z(g + %s));" % ea(aa[0])[0]); rcdirty = True
        elif mn == "fistp" and aa[0].startswith("dword"):
            E("wr32(g + %s, X86C_FIST32(%s));" % (ea(aa[0])[0], X[0])); X.pop(0)
        elif mn == "fistp" and aa[0].startswith("qword"):   # m64: the wrapper's X86C_FIST64 (8000000000000000h out of range)
            E("wr64(g + %s, X86C_FIST64(%s));" % (ea(aa[0])[0], X[0])); X.pop(0)
        elif mn in ("idiv", "div") and len(aa) == 1 and (aa[0] in R32 or aa[0].startswith("dword")):
            # X86C_IDIV_NOFAULT_AT="va,...": sites where the divisor is a nonzero constant by inspection (0x6CD890: mov ecx, 3 / idiv ecx on a masked
            # 0..15 dividend), so no #DE can happen: allowed with x87 values live, no fault check emitted (qw1 2026-12-12)
            nofault = a in {int(v, 16) for v in os.environ.get("X86C_IDIV_NOFAULT_AT", "").split(",") if v}
            trap = a in {int(v, 16) for v in os.environ.get("X86C_IDIV_TRAP_AT", "").split(",") if v}   # (qw3) x87 values live: a #DE case runs __builtin_trap() (the guest would die with a divide error there too)
            if X and not nofault and not trap: raise SystemExit("%s with x87 values live at %x" % (mn, a))
            d = tmp("uint32_t", rd(aa[0])); nm = tmp("uint64_t", "((uint64_t)edx << 32) | eax")
            if nofault:
                E("eax = (uint32_t)(int32_t)((int64_t)%s / (int32_t)%s); edx = (uint32_t)(int32_t)((int64_t)%s %% (int32_t)%s);" % (nm, d, nm, d)) if mn == "idiv" else E("eax = (uint32_t)(%s / %s); edx = (uint32_t)(%s %% %s);" % (nm, d, nm, d))
            elif trap and mn == "idiv":
                E("if ((int32_t)%s == 0 || ((int32_t)%s == -1 && %s == 0x8000000000000000ull) || (int64_t)%s / (int32_t)%s != (int32_t)((int64_t)%s / (int32_t)%s)) { __builtin_trap(); }" % (d, d, nm, nm, d, nm, d))
                E("eax = (uint32_t)(int32_t)((int64_t)%s / (int32_t)%s); edx = (uint32_t)(int32_t)((int64_t)%s %% (int32_t)%s);" % (nm, d, nm, d))
            elif mn == "idiv":
                E("if ((int32_t)%s == 0 || ((int32_t)%s == -1 && %s == 0x8000000000000000ull) || (int64_t)%s / (int32_t)%s != (int32_t)((int64_t)%s / (int32_t)%s)) { X86C_DIVERR(0x%xu); }"
                  % (d, d, nm, nm, d, nm, d, nx))
                E("eax = (uint32_t)(int32_t)((int64_t)%s / (int32_t)%s); edx = (uint32_t)(int32_t)((int64_t)%s %% (int32_t)%s);" % (nm, d, nm, d))
            else:
                E("if (%s == 0 || %s / %s > 0xFFFFFFFFull) { X86C_DIVERR(0x%xu); }" % (d, nm, d, nx))
                E("eax = (uint32_t)(%s / %s); edx = (uint32_t)(%s %% %s);" % (nm, d, nm, d))
            flags.clear()
        elif mn in ("sbb", "adc") and len(aa) == 2 and (aa[0] in R32 or aa[0].startswith("dword")):
            c = cf(flags)
            if c is None: raise SystemExit("%s without a known carry at %x" % (mn, a))
            if c == "fl_c": E("if (fl_c == 2) __builtin_trap();")   # (qw3: carry unknown on some path into this block)
            if mn == "sbb" and aa[0] == aa[1]: r = tmp("uint32_t", "(uint32_t)(0u - (uint32_t)%s)" % c)
            else: r = tmp("uint32_t", "(uint32_t)(%s %s %s %s (uint32_t)%s)" % (rd(aa[0]), "-" if mn == "sbb" else "+", rd(aa[1]), "-" if mn == "sbb" else "+", c))
            wr(aa[0], r); flags.clear(); flags.update(k="carried_zs", r=r)
            if mn == "sbb" and aa[0] == aa[1]: flags["c"] = c   # CF unchanged
        else: raise SystemExit("unhandled %x %s %s" % (a, mn, ops))
        a = nx
# ST-in/ST-out conventions (default 0/0): X86C_DIN x87 values live in ST0.. at entry, X86C_DOUT left at every ret.
# The generated code names the depth-0 TOP `top0`; the wrapper's prologue sets it to entry TOP + DIN, loads x[0..DIN)
# (X86C_LOAD_ST) and X86C_RET_ST(n) stores x[0..n) and sets the TOP the epilogue writes.
DIN = int(os.environ.get("X86C_DIN", "0")); DOUT = int(os.environ.get("X86C_DOUT", "0"))
if FCC_GLOBAL: out.append("    unsigned fcc_g = X86C_FCC_ENTRY(); (void)fcc_g;")
if DIN: out.append("    X86C_LOAD_ST(%d);" % DIN)
seen[START] = DIN; work[0] = (START, DIN)
while work:
    a, d = work.pop(0)
    try: block(a, d)
    except IndexError: sys.stderr.write("x87 stack underflow in the block at %x (last lines:)\n%s\n" % (a, "\n".join(out[-12:]))); sys.exit(1)
print("\n".join(out))
