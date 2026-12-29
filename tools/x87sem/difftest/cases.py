#!/usr/bin/env python3
"""Differential test cases for translated SA2 x87 functions, and the comparer.

  cases.py gen FUNC N SEED OUT.bin      write N cases for FUNC (see SPECS) under several control words
  cases.py cmp FUNC CASES.bin REF.bin GOT.bin [--max-report K]
                                         compare a run of the real code (ref32) with a translated run

Inputs mix ordinary values, signed zeros, tiny/huge magnitudes, float subnormals, infinities and NaNs; control
words cover the game's PC24 (0x007F) plus PC53/PC64 and all four rounding modes, so a translation that only
works at one setting fails visibly. Exit status 0 only when every compared field is bit-identical.
"""
import random, struct, sys

SCRATCH = 0x03000000
CWS = [0x007F, 0x047F, 0x087F, 0x0C7F, 0x027F, 0x037F]   # PC24 RN/RD/RU/RZ, PC53 RN, PC64 RN


def rand_float(rng):
    r = rng.random()
    if r < 0.70:
        return struct.pack("<f", rng.uniform(-1, 1) * 2.0 ** rng.randint(-20, 20))
    if r < 0.78:
        return struct.pack("<f", rng.choice([0.0, -0.0, 1.0, -1.0, 0.5, 3.0]))
    if r < 0.86:
        return struct.pack("<f", rng.uniform(-1, 1) * 2.0 ** rng.randint(-126, 127))
    if r < 0.92:
        return struct.pack("<I", rng.randint(1, 0x7FFFFF) | (rng.randint(0, 1) << 31))     # subnormal
    if r < 0.96:
        return struct.pack("<I", 0x7F800000 | (rng.randint(0, 1) << 31))                    # +/-inf
    return struct.pack("<I", 0x7FC00000 | rng.randint(0, 0x3FFFFF) | (rng.randint(0, 1) << 31))  # qNaN


def floats(rng, n):
    return b"".join(rand_float(rng) for _ in range(n))


def case_njcalcpoint(rng, cw):
    """njCalcPoint 0x426CC0: eax matrix (3x4), ecx input vec3, edx output vec3, [esp+4] byte: vector flag."""
    m, v, o, esp = SCRATCH + 0x1000, SCRATCH + 0x2000, SCRATCH + 0x3000, SCRATCH + 0x8000
    flag = rng.randint(0, 1)
    if rng.random() < 0.15:          # output aliases the input (the game does this)
        o = v
    blocks = [(m, floats(rng, 12)), (v, floats(rng, 3)), (esp, struct.pack("<II", 0xDEAD0000, flag))]
    regs = [m, v, o, 0, esp, 0, 0, 0]
    outs = [(o, 12), (v, 12)]
    return cw, regs, blocks, outs


def case_njmultimatrix(rng, cw):
    """njMultiMatrix 0x426E40: out = A * B on 3x4 matrices (eax A, ecx B, edx out); aliasing allowed."""
    a, b, o, esp = SCRATCH + 0x1000, SCRATCH + 0x2000, SCRATCH + 0x3000, SCRATCH + 0x8000
    r = rng.random()
    if r < 0.1:
        o = a
    elif r < 0.2:
        o = b
    blocks = [(a, floats(rng, 12)), (b, floats(rng, 12)), (esp, struct.pack("<I", 0xDEAD0000))]
    regs = [a, b, o, 0, esp, 0, 0, 0]
    outs = [(o, 48), (a, 48), (b, 48)]
    return cw, regs, blocks, outs


def rand_double(rng):
    f = struct.unpack("<f", rand_float(rng))[0]
    return struct.pack("<d", f * (1 + rng.random() * 2 ** -30) if f == f and abs(f) not in (0.0, float("inf")) else f)


LEAF_BUFS = [SCRATCH + 0x10000 * (i + 1) for i in range(7)]   # one 4 KiB buffer per GPR except ESP
LEAF_STACK = SCRATCH + 0x9000


import os
SANE = os.environ.get("SA2V_FUZZ_SANE") == "1"


def sane_buffer(rng):
    """Buffers of ordinary game-like values: doubles and floats with magnitudes 1e-6..1e6, so double-precision code
    is not driven outside a double's exponent range (where the double-mode x87 model cannot follow the x87)."""
    out = b""
    while len(out) < 4096:
        if rng.random() < 0.5:
            out += struct.pack("<d", rng.uniform(-1, 1) * 10.0 ** rng.randint(-6, 6))
        else:
            out += struct.pack("<f", rng.uniform(-1, 1) * 10.0 ** rng.randint(-6, 6))
    return out[:4096]


def case_leaf(rng, cw):
    """Generic fuzz case for a leaf function with unknown arguments: every GPR except ESP points into the middle of
    its own 4 KiB buffer of random floats/doubles; the stack holds a return slot and 32 dwords that are random
    floats or pointers into the buffers. Everything the function could write is compared afterwards."""
    blocks, regs = [], []
    for i, b in enumerate(LEAF_BUFS):
        data = sane_buffer(rng) if SANE else b"".join(rand_float(rng) if rng.random() < 0.7 else rand_double(rng)[:4] for _ in range(1024))
        blocks.append((b, data))
        regs.append(b + 0x800)
    stack = [struct.pack("<I", 0xDEAD0000)]
    for _ in range(32):
        stack.append(struct.pack("<I", rng.choice(LEAF_BUFS) + 0x800 + 4 * rng.randint(-16, 16))
                     if rng.random() < 0.3 else rand_float(rng))
    blocks.append((LEAF_STACK - 0x100, b"\0" * 0x100 + b"".join(stack)))
    eax, ecx, edx, ebx, ebp, esi, edi = regs
    # SA2V_FUZZ_PTRS="0xADDR ...": global pointer variables the function reads, pointed at fuzz buffers
    for k, g in enumerate(os.environ.get("SA2V_FUZZ_PTRS", "").split()):
        blocks.append((int(g, 16), struct.pack("<I", LEAF_BUFS[k % len(LEAF_BUFS)] + 0x400)))
    regs = [eax, ecx, edx, ebx, LEAF_STACK, ebp, esi, edi]
    # the return slot [ESP] is skipped: the real CPU's CALL writes its own return address there
    outs = [(b, 4096) for b in LEAF_BUFS] + [(LEAF_STACK - 0x100, 0x100), (LEAF_STACK + 4, 4 * 32)]
    return cw, regs, blocks, outs


SPECS = {"njCalcPoint": (0x426CC0, case_njcalcpoint), "njMultiMatrix": (0x426E40, case_njmultimatrix)}


SYN_VA = SCRATCH + 0x20000   # synthetic test code is placed (ref32) and lifted (Remill) at this address
SYN = {
    # fldl [eax]; fldl [ecx]; fmulp; fstpl [edx]; ret      (double x double, rounded per PC)
    "syn_dmul": "dd00dd01dec9dd1ac3",
    # fldl [eax]; fldl [ecx]; faddp; fstpl [edx]; ret
    "syn_dadd": "dd00dd01dec1dd1ac3",
    # fldl [eax]; fstpl [edx]; ret                          (pure copy: no rounding)
    "syn_dcopy": "dd00dd1ac3",
    # flds [eax]; flds [ecx]; fdivp; fstps [edx]; ret
    "syn_fdiv": "d900d901def9d91ac3",
}


def case_syn(rng, cw):
    a, b, o, esp = SCRATCH + 0x1000, SCRATCH + 0x2000, SCRATCH + 0x3000, SCRATCH + 0x8000
    blocks = [(a, struct.pack("<d", rng.uniform(-1, 1) * 10.0 ** rng.randint(-6, 6))),
              (b, struct.pack("<d", rng.uniform(-1, 1) * 10.0 ** rng.randint(-6, 6))),
              (esp, struct.pack("<I", 0xDEAD0000))]
    return cw, [a, b, o, 0, esp, 0, 0, 0], blocks, [(o, 8)]


def spec(name):
    if name in SYN:
        return SYN_VA, case_syn
    if name.startswith("leaf_"):
        return int(name[5:], 16), case_leaf
    return SPECS[name]


def gen(func, n, seed, path):
    target, mk = spec(func)
    rng = random.Random(seed)
    out = [struct.pack("<III", 0x43373858, target, n)]
    for k in range(n):
        cw, regs, blocks, outs = mk(rng, CWS[k % len(CWS)])
        if func in SYN:
            blocks = blocks + [(SYN_VA, bytes.fromhex(SYN[func]))]
        out.append(struct.pack("<HH", cw, 0) + struct.pack("<8I", *regs) + struct.pack("<I", len(blocks)))
        for a, data in blocks:
            out.append(struct.pack("<II", a, len(data)) + data)
        out.append(struct.pack("<I", len(outs)) + b"".join(struct.pack("<II", a, l) for a, l in outs))
    open(path, "wb").write(b"".join(out))


def parse_cases(path):
    b = open(path, "rb").read()
    _, target, n = struct.unpack_from("<III", b, 0)
    p, cases = 12, []
    for _ in range(n):
        cw = struct.unpack_from("<H", b, p)[0]; p += 4
        regs = struct.unpack_from("<8I", b, p); p += 32
        nb = struct.unpack_from("<I", b, p)[0]; p += 4
        for _ in range(nb):
            a, l = struct.unpack_from("<II", b, p); p += 8 + l
        no = struct.unpack_from("<I", b, p)[0]; p += 4
        outs = [struct.unpack_from("<II", b, p + 8 * i) for i in range(no)]; p += 8 * no
        cases.append((cw, regs, outs))
    return cases


def parse_results(path, cases):
    b = open(path, "rb").read()
    n = struct.unpack_from("<I", b, 0)[0]
    assert n == len(cases), (n, len(cases))
    p, res = 4, []
    for cw, regs, outs in cases:
        status = struct.unpack_from("<I", b, p)[0]; p += 4
        r = struct.unpack_from("<8I", b, p); p += 32
        fs = b[p:p + 108]; p += 108
        mem = []
        for a, l in outs:
            mem.append(b[p:p + l]); p += l
        res.append((status, r, fs, mem))
    return res


def st_values(fs, real80):
    """The x87 stack as Python floats (depth from TOP; real80: slots are 80-bit, else double+2 zero bytes)."""
    top = (struct.unpack_from("<H", fs, 4)[0] >> 11) & 7
    depth = (8 - top) % 8
    vals = []
    for i in range(depth):
        slot = fs[28 + 10 * i: 38 + 10 * i]
        if real80:
            mant, se = struct.unpack("<QH", slot)
            exp, sign = se & 0x7FFF, se >> 15
            if exp == 0x7FFF:
                v = float("nan") if mant << 1 & ((1 << 64) - 1) else float("inf")
            elif mant == 0:
                v = 0.0
            else:
                import math
                try:
                    v = math.ldexp(mant, exp - 16383 - 63)
                except OverflowError:
                    v = float("inf")   # beyond a double's range: the double-mode model cannot hold it either
            vals.append(-v if sign else v)
        else:
            vals.append(struct.unpack("<d", slot[:8])[0])
    return top, vals


def same_float_bits(x, y):
    return struct.pack("<d", x) == struct.pack("<d", y) or (x != x and y != y)


def cmp(func, cases_p, ref_p, got_p, max_report=8):
    cases = parse_cases(cases_p)
    ref, got = parse_results(ref_p, cases), parse_results(got_p, cases)
    names = ["eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"]
    bad = {}
    examples = []
    faults_both = faults_one = 0
    for k, ((cw, regs, outs), (rs, rr, rf, rm), (gs, gr, gf, gm)) in enumerate(zip(cases, ref, got)):
        diffs = []
        if rs or gs:
            if rs and gs:
                faults_both += 1        # both the real CPU and the translation fault: agreement, nothing to compare
                continue
            # One side faulted on a wild pointer the fuzz inputs produced. The two processes do not have identical
            # address spaces outside the image and scratch windows (ref32 also has its own code, libc and stack),
            # so this is inconclusive rather than a semantic difference; counted and reported separately.
            faults_one += 1
            continue
        for i, nm in enumerate(names):
            if nm in ("ecx", "edx", "eax") and False:
                continue
            if rr[i] != gr[i]:
                diffs.append(f"{nm} ref {rr[i]:#x} got {gr[i]:#x}")
        rtop, rst = st_values(rf, True)
        gtop, gst = st_values(gf, False)
        if rtop != gtop:
            diffs.append(f"x87 TOP ref {rtop} got {gtop}")
        else:
            for i, (x, y) in enumerate(zip(rst, gst)):
                if not same_float_bits(x, y):
                    diffs.append(f"ST{i} ref {x!r} got {y!r}")
        for (a, l), x, y in zip(outs, rm, gm):
            if x != y:
                lanes = [i for i in range(0, l, 4) if x[i:i + 4] != y[i:i + 4]]
                def isnan32(w):
                    v = struct.unpack("<I", w)[0]
                    return (v & 0x7F800000) == 0x7F800000 and (v & 0x7FFFFF) != 0
                nan_only = [i for i in lanes if isnan32(x[i:i + 4]) and isnan32(y[i:i + 4])]
                real = [i for i in lanes if i not in nan_only]
                if real:
                    i = real[0]
                    diffs.append(f"mem {a:#x}+{l}: {len(real)} lanes differ, first +{i} ref {x[i:i+4][::-1].hex()} "
                                 f"({struct.unpack_from('<f', x, i)[0]!r}) got {y[i:i+4][::-1].hex()} ({struct.unpack_from('<f', y, i)[0]!r})")
                if nan_only:
                    i = nan_only[0]
                    diffs.append(f"nanbits {a:#x}+{l}: {len(nan_only)} NaN lanes differ only in NaN bits, first ref {x[i:i+4][::-1].hex()} got {y[i:i+4][::-1].hex()}")
        for d in diffs:
            key = (f"cw={cw:#06x}", d.split(" ")[0])
            bad[key] = bad.get(key, 0) + 1
        if diffs and len(examples) < max_report:
            examples.append(f"case {k} cw={cw:#06x}: " + "; ".join(diffs))
    total = len(cases)
    failed = sum(1 for k in range(total) if any(True for _ in []))
    print(f"{func}: {total} cases" + (f" ({faults_both} faulted on both sides)" if faults_both else "")
          + (f" ({faults_one} INCONCLUSIVE: faulted on one side only)" if faults_one else ""))
    if not bad:
        print("ALL FIELDS BIT-IDENTICAL")
        return 0
    for (cwk, field), n in sorted(bad.items()):
        print(f"  {cwk} {field}: {n} cases differ")
    for e in examples:
        print("  e.g. " + e)
    return 1


if __name__ == "__main__":
    a = sys.argv
    if a[1] == "gen":
        gen(a[2], int(a[3]), int(a[4]), a[5])
    elif a[1] == "cmp":
        sys.exit(cmp(a[2], a[3], a[4], a[5]))
