#!/usr/bin/env python3
"""Classify the ARM instructions of translated Vita objects into useful work vs translation overhead (static counts).

Usage: arm_census.py OBJDIR VA [VA ...]        (VA hex without 0x; objects OBJDIR/sub_VA.o)
       arm_census.py OBJDIR @LIST.txt           (one VA per line; prints the aggregate too)
Only the fast path is counted (the unversioned function or its .top0 clone + wrapper; .generic clones are cold).
Categories (pattern based, approximate; the state register is r0 or the register `mov rN, r0` sets at entry, the
guest-memory register likewise r2):
  proto      entry/exit protocol: push/pop, sp frame, preempt-flag check, sa2v_cur_fn store, __remill_function_return
  flag_st    strb of an arithmetic-flag / x87-condition byte into the state (write-back at returns and jumps)
  flag_ld    ldrb of such a byte (entry load or a direct read)
  flag_cmp   flag arithmetic idioms: parity (uxtb/eor-lsr 4,2,1/bic), ZF (clz + lsr #5), SF (lsr #31)
  gpr        guest GPR loads/stores in the state (EAX..EBP, not ESP)
  esp        ESP loads/stores in the state
  seg        segment-base loads (SS/ES/DS/CS)
  x87        x87 slot / TOP / SW / CW accesses in the state (vld1/vst1/vldr/vstr/ldr/str/ldrh/strh at 2486..2800)
  pc24       PC24 rounding: vcvt f32<->f64, VFP->core transfers (vmov rN, sM), exponent test (ubfx/sub/cmp/b after it),
             __sa2v_round24_wide calls
  spill      ldr/str through sp
  call       bl/blx to translated functions, remill intrinsics, soft-float and other helpers
  addr       guest address formation: add with the memory register
  mem        guest memory loads/stores (any other ldr/str/vldr/vstr not through the state or sp)
  other      everything else (arithmetic, branches, moves: the useful work plus what the patterns miss)
"""
import collections, re, subprocess, sys

OD = "/usr/local/vitasdk/bin/arm-vita-eabi-objdump"
FLAG_OFFS = {2065, 2067, 2069, 2071, 2073, 2077, 2737, 2739, 2741, 2743}
GPR_OFFS = {2216, 2232, 2248, 2264, 2280, 2296, 2328}
SEG_OFFS = {2120, 2136, 2184, 2200}
CATS = ["proto", "flag_st", "flag_ld", "flag_cmp", "gpr", "esp", "seg", "x87", "pc24", "spill", "call", "addr", "mem", "other"]
OVERHEAD = ["proto", "flag_st", "flag_ld", "flag_cmp", "gpr", "esp", "seg", "x87", "pc24", "spill", "addr"]


def functions(path):
    d = subprocess.run([OD, "-dr", "--no-show-raw-insn", path], capture_output=True, text=True).stdout
    fns, cur = {}, None
    for line in d.split("\n"):
        m = re.match(r"^[0-9a-f]+ <([^>]+)>:", line)
        if m:
            cur = m.group(1); fns[cur] = []; continue
        if cur is None: continue
        r = re.search(r"R_ARM_\w+\s+(\S+)", line)
        if r:
            if fns[cur]: fns[cur][-1][2] = r.group(1)
            continue
        m = re.match(r"^\s+[0-9a-f]+:\s+(\S+)\s*(.*)$", line)
        if m: fns[cur].append([m.group(1), m.group(2), None])
    return fns


def classify(ins):
    n = len(ins); cat = ["other"] * n
    state, mem = "r0", "r2"
    for op, a, _ in ins[:12]:
        m = re.match(r"(\w+), (r\d+|sl|fp|ip|lr)$", a)
        if op == "mov" and m and m.group(2) == "r0": state = m.group(1)
        if op == "mov" and m and m.group(2) == "r2": mem = m.group(1)
    for i, (op, a, rel) in enumerate(ins):
        if op in ("push", "pop", "vpush", "vpop") or (op in ("sub", "add") and a.startswith("sp, sp")):
            cat[i] = "proto"; continue
        if rel in ("sa2v_preempt_flag", "sa2v_cur_fn", "sa2v_preempt", "__remill_function_return"):
            cat[i] = "proto"; continue
        if op.startswith("ldrb") and re.search(r"\[r\d+\]$", a) and i >= 1 and ins[i - 1][2] == "sa2v_preempt_flag" or \
           (op.startswith("ldrb") and re.search(r"\[r\d+\]$", a) and any(x[2] == "sa2v_preempt_flag" for x in ins[max(0, i - 4):i])):
            cat[i] = "proto"
            # cmp #0 + bne that follow
            for j in range(i + 1, min(n, i + 8)):
                if ins[j][0] == "cmp" and ins[j][1].endswith("#0"): cat[j] = "proto"
                if ins[j][0] == "bne" and cat[j - 1] == "proto" or (ins[j][0] == "bne" and any(cat[k] == "proto" and ins[k][0] == "cmp" for k in range(i, j))):
                    cat[j] = "proto"; break
            continue
        if op == "str" and re.search(r"\[r\d+\]$", a) and any(x[2] == "sa2v_cur_fn" for x in ins[max(0, i - 6):i]):
            cat[i] = "proto"; continue
        if op.startswith(("bl", "blx")):
            if rel == "__sa2v_round24_wide": cat[i] = "pc24"
            else: cat[i] = "call"
            continue
        m = re.search(r"\[(r\d+|sl|fp|ip|lr|sp), #(-?\d+)\]", a) or re.search(r"\[(r\d+|sl|fp|ip|lr|sp)\]", a)
        if m:
            base = m.group(1); off = int(m.group(2)) if m.lastindex and m.lastindex >= 2 else 0
            if base == "sp":
                cat[i] = "spill"; continue
            if base == state:
                if off in FLAG_OFFS: cat[i] = "flag_st" if op.startswith("str") else "flag_ld"
                elif off == 2312: cat[i] = "esp"
                elif off in GPR_OFFS: cat[i] = "gpr"
                elif off in SEG_OFFS: cat[i] = "seg"
                elif 2480 <= off < 2800: cat[i] = "x87"
                else: cat[i] = "gpr" if 2064 <= off < 2480 else "mem"
                continue
            if re.match(r"(v?ld|v?st|ldr|str)", op): cat[i] = "mem"; continue
        if re.match(r"(ldr|str)\w*$", op) and re.search(r"\[(r\d+|sl|fp|ip|lr), (r\d+|sl|fp|ip|lr)", a):
            cat[i] = "mem"; continue
        if op.startswith("vcvt") and (".f32.f64" in op or ".f64.f32" in op):
            cat[i] = "pc24"; continue
        if op == "vmov" and re.match(r"(r\d+|sl|fp|ip|lr), s\d+$", a):
            cat[i] = "pc24"
            # exponent test that follows: ubfx/lsr/sub/add/cmp/b{hi,ls,cs,cc}
            for j in range(i + 1, min(n, i + 6)):
                if ins[j][0] in ("ubfx", "sub", "add", "cmp", "lsr", "bic", "and", "movw", "sbfx") or ins[j][0] in ("bhi", "bls", "bcs", "bcc", "bge", "blt", "beq", "bne"):
                    cat[j] = "pc24"
                    if ins[j][0].startswith("b"): break
                else: break
            continue
        if op == "add" and re.match(r"(\w+), (\w+), (\w+)$", a):
            parts = a.split(", ")
            if mem in parts[1:]: cat[i] = "addr"; continue
        # flag idioms
        if op == "uxtb" and i + 3 < n and ins[i + 1][0] == "eor" and "lsr #4" in ins[i + 1][1]:
            for j in range(i, min(n, i + 6)):
                if ins[j][0] in ("uxtb", "eor", "bic", "and", "mov", "mvn") : cat[j] = "flag_cmp"
                else: break
            continue
        if op == "clz" and i + 1 < n and ins[i + 1][0] == "lsr" and ins[i + 1][1].endswith("#5"):
            cat[i] = cat[i + 1] = "flag_cmp"; continue
        if op == "lsr" and a.endswith("#31") and cat[i] == "other":
            cat[i] = "flag_cmp"; continue
    return cat


def census(path):
    fns = functions(path)
    C = collections.Counter(); names = []
    for name, ins in fns.items():
        if name.endswith(".generic"): continue
        names.append(name)
        for c in classify(ins): C[c] += 1
    return C, names


def main():
    objdir, args = sys.argv[1], sys.argv[2:]
    vas = []
    for a in args:
        if a.startswith("@"): vas += open(a[1:]).read().split()
        else: vas.append(a)
    total = collections.Counter()
    hdr = "%-8s %6s " % ("fn", "insn") + " ".join("%7s" % c for c in CATS) + "  overhead%"
    print(hdr)
    for va in vas:
        C, _ = census(f"{objdir}/sub_{va.lower().replace('0x', '')}.o")
        n = sum(C.values()); total.update(C)
        ov = sum(C[c] for c in OVERHEAD)
        print("%-8s %6d " % (va, n) + " ".join("%6.1f%%" % (100.0 * C[c] / max(n, 1)) for c in CATS) + "  %5.1f%%" % (100.0 * ov / max(n, 1)))
    if len(vas) > 1:
        n = sum(total.values()); ov = sum(total[c] for c in OVERHEAD)
        print("%-8s %6d " % ("ALL", n) + " ".join("%6.1f%%" % (100.0 * total[c] / max(n, 1)) for c in CATS) + "  %5.1f%%" % (100.0 * ov / max(n, 1)))
        print("counts:", dict(total))


if __name__ == "__main__":
    main()
