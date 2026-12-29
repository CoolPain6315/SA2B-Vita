#!/usr/bin/env python3
"""Keep the x86 arithmetic flags in function-local variables instead of the CPU state (code size).

Remill keeps CF, PF, AF, ZF, SF and OF as bytes of the guest state, so every flag update in a lifted function is a
store the optimiser must keep (the state is visible to callers). MSVC code never passes these flags across a call,
a jump to another function or a return, so in each lifted function they are local values: this pass gives each
flag byte its own alloca, which the next optimisation round turns into SSA values, deleting the stores and most of
the flag arithmetic (evidence/codesize-01: about 45 % of the stores in sampled functions were flag bytes).
DF (2075) and every other state byte stay in the state. The flags' values at entry are unspecified (never read by
MSVC code before being set).

It runs on optimised IR (pipeline.sh, between the two clang -O2 rounds), where every state field is addressed as
`getelementptr inbounds i8, ptr %state, i32 OFFSET`. A function is left unchanged if it touches the flag bytes in
any other way (a wider access, a block copy, a variable offset), which the pass cannot see through.

Usage: flags_local.py IN.ll OUT.ll   (SA2V_FLAGS_LOCAL=0 copies the file unchanged)
"""
import os
import re
import sys

# offset -> access type. Arithmetic flags CF PF AF ZF SF OF (DF at 2075 stays in the state); the x87 condition
# codes C0 C1 C2 C3 of Remill's separate status-flag bytes (FNSTSW copies them into the status word, which stays in
# the state; MSVC code never reads condition codes across a call or return); the guest PC, which the lifted code
# stores before calls and at block ends but nothing reads back (calls and jumps receive the target as an
# argument; returns go through the guest stack).
FLAGS = {2065: "i8", 2067: "i8", 2069: "i8", 2071: "i8", 2073: "i8", 2077: "i8",
         2737: "i8", 2739: "i8", 2741: "i8", 2743: "i8",
         2472: "i32"}
REGIONS = (range(2064, 2080), range(2736, 2744), range(2472, 2476))

TOK = re.compile(r"%([\w.]*)")
WORD = re.compile(r"\w")


def hits(line, start, names):
    """Names (from `names`) that `re.search(re.escape(name) + r"\\b", line)` would match at the '%' at line[start]:
    every prefix of the %-token that is a name and ends on a word boundary (so %5 also matches inside %5.1, as the
    per-name regex scans did). One pass over a line instead of one regex scan of the whole function per name."""
    m = TOK.match(line, start); tok = m.group(1); out = []
    for L in range(1, len(tok) + 1):
        cand = "%" + tok[:L]
        if cand in names:
            nxt = line[start + 1 + L] if start + 1 + L < len(line) else ""
            if bool(WORD.match(cand[-1])) != bool(WORD.match(nxt) if nxt else False): out.append(cand)
    return out


src = open(sys.argv[1]).read()
# Opt-in per-call overhead cuts (2026-10-24 overhead study, PERFORMANCE.md "per-call overhead"; default off = output unchanged):
#   SA2V_LEAN_RET=1  __remill_function_return becomes an inline no-op (the runtime's is `return memory;`) and the flags
#                    are written back once per return (before `ret`) instead of twice (before the opaque call and again
#                    before `ret`). The state at return is the same: no flag operation lies between the call and `ret`.
#   SA2V_SEG0=1      loads of the SS, ES, DS and CS segment bases become 0 (the runtime zeroes the state and only ever
#                    writes the FS base, tools/x87sem/glue/sa2v_glue.c; Remill never writes a base): no state load per
#                    stack/data access region after each call. A function that stores to a base is left unchanged.
#   SA2V_CUR_FN=entry|off  the profiler's `sa2v_cur_fn` stores (tools/x87sem/preempt.py: at entry and after every call):
#                    "entry" keeps only the entry store (after a call returns the sampler charges the last function
#                    entered), "off" drops them all (builds without the 1 ms sampler). Default "all" = unchanged.
LEAN_RET = os.environ.get("SA2V_LEAN_RET") == "1"
#   SA2V_RET_FLAGS=lazy  (2026-10-27 overhead audit, PERFORMANCE.md "Return flag write-back") no arithmetic-flag
#                    write-back before `ret` (nor before __remill_function_return): the caller's local copy is never
#                    reloaded after a call, so only a caller that reads a flag byte straight from the state after a call
#                    (a function flags_local could not localise: CRT assembly such as 0x8290BD after CALL 0x82C288) can
#                    observe them. SA2V_RET_FLAGS_NEED=FILE lists the guest VAs (hex, one per line) whose return
#                    write-back must stay: the direct callees of such readers (tools/x87sem/ret_flags_need.py computes
#                    it from the linked Vita archive; without the file every function keeps it = "all"). Jumps, hyper
#                    calls and the x87 condition codes (FPU state, read by FNSTSW after a call) are written back as before.
DF_BENIGN = os.environ.get("SA2V_FLAGS_DF", "region") == "benign"   # see the region check below
if os.environ.get("SA2V_FLAGS_DF", "region") not in ("region", "benign"): sys.exit("SA2V_FLAGS_DF must be region or benign")
RET_FLAGS = os.environ.get("SA2V_RET_FLAGS", "all")
if RET_FLAGS not in ("all", "lazy"): sys.exit(f"SA2V_RET_FLAGS must be all or lazy, not {RET_FLAGS}")
RET_NEED = None
if RET_FLAGS == "lazy":
    p = os.environ.get("SA2V_RET_FLAGS_NEED")
    RET_NEED = {int(v, 16) for v in open(p).read().split()} if p else set()
CUR_FN = os.environ.get("SA2V_CUR_FN", "all")
if CUR_FN not in ("all", "entry", "off"): sys.exit(f"SA2V_CUR_FN must be all, entry or off, not {CUR_FN}")
SEG0 = os.environ.get("SA2V_SEG0") == "1"
X87CC = os.environ.get("SA2V_X87CC_CALLS", "1") == "1"   # x87 C0-C3 handed to/from callees (see the call rewrite below)
SEG0_OFFS = (2120, 2136, 2184, 2200)   # SS, ES, DS, CS base (Remill AddressSpace; FS 2168 = the TEB stays, GS 2152 too)
if os.environ.get("SA2V_FLAGS_LOCAL", "1") != "1":
    open(sys.argv[2], "w").write(src)
    sys.exit(0)

out, pos, changed, skipped = [], 0, 0, 0
n_lazy = [0]   # returns whose arithmetic-flag write-back was dropped (SA2V_RET_FLAGS=lazy)
n_df = [0]     # functions whose DF access was treated as benign (SA2V_FLAGS_DF=benign)
for m in re.finditer(r"^define [^\n]*\(([^)]*)\)[^\n]*\{\n(.*?)^\}\n", src, flags=re.M | re.S):
    params, body = m.group(1), m.group(2)
    va_m = re.match(r"define [^\n]*@sub_([0-9a-f]+)", m.group(0))
    lazy_ret = RET_FLAGS == "lazy" and va_m is not None and int(va_m.group(1), 16) not in RET_NEED
    sm = re.search(r"ptr (?:noalias )?(?:nocapture )?(?:[\w()]+ )*%(state)\b", params)
    if not sm:
        continue
    geps = list(re.finditer(r"^  (%[\w.]+) = getelementptr inbounds (?:nuw )?i8, ptr %state, i(?:32|64) (\d+)\n", body, flags=re.M))
    flag_geps = {g.group(1): int(g.group(2)) for g in geps if int(g.group(2)) in FLAGS}
    if not flag_geps:
        continue
    # Each field is localised on its own: a field is left in the state if anything else reaches its region (another
    # offset inside it, a pointer derived from its gep) or a use is not a plain load/store of its type.
    # (Indexed once per function: for every flag gep name the lines that mention it, and whether a gep derives from it.)
    # SA2V_FLAGS_DF=benign (2026-10-27 audit): a plain i8 load/store of DF (2075, read by REP MOVS/STOS, written by
    # CLD/STD) no longer pins the arithmetic flags of the same region to the state. The region rule guards against
    # wider or derived accesses, which such a DF access is not; with the default "region" rule every function with an
    # inlined memcpy/memset (29 % of the lifted functions) stored all six flags after every flag-setting instruction.
    df_geps = {g.group(1): int(g.group(2)) for g in geps if int(g.group(2)) == 2075} if DF_BENIGN else {}
    names = set(flag_geps) | set(df_geps)
    blines = body.split("\n")
    uses = {n: [] for n in names}; derived = set()
    for li, line in enumerate(blines):
        if "%" not in line:
            continue
        seen = set()
        for tm in TOK.finditer(line):
            for n in hits(line, tm.start(), names):
                if n not in seen: seen.add(n); uses[n].append(li)
        gi = line.find("getelementptr")
        if gi >= 0:
            for pm in re.finditer(r"ptr (?=%)", line):
                if pm.start() >= gi + len("getelementptr"):
                    derived.update(hits(line, pm.end(), names))
    bad_offs = {int(g.group(2)) for g in geps if int(g.group(2)) not in FLAGS}
    if df_geps and all(n not in derived and all(blines[li].startswith(f"  {n} = ") or
                                                 re.search(r"= load i8, ptr " + re.escape(n) + r"\b", blines[li]) or
                                                 re.search(r"store i8 [^,]+, ptr " + re.escape(n) + r"\b", blines[li])
                                                 for li in uses[n]) for n in df_geps):
        bad_offs.discard(2075); n_df[0] += 1
    keep = {}
    for name, o in flag_geps.items():
        region = next(r for r in REGIONS if o in r)
        if any(x in region for x in bad_offs):
            continue
        if name in derived:
            continue
        ty, ok = FLAGS[o], True
        for li in uses[name]:
            line = blines[li]
            if line.startswith(f"  {name} = "):
                continue
            if not (re.search(r"= load " + ty + r", ptr " + re.escape(name) + r"\b", line) or
                    re.search(r"store " + ty + r" [^,]+, ptr " + re.escape(name) + r"\b", line)):
                ok = False
                break
        if ok:
            keep[name] = o
    # a field reached through several geps must be localised through all of them or none
    for o in set(flag_geps.values()):
        names = [n for n, x in flag_geps.items() if x == o]
        if not all(n in keep for n in names):
            for n in names:
                keep.pop(n, None)
    if len(keep) < len(flag_geps):
        skipped += 1
    if not keep:
        continue
    flag_geps = keep
    first_nl = body.index("\n") + 1 if re.match(r"[\w.]+:", body) else 0
    used = sorted(set(flag_geps.values()))
    # Entry: the local copy starts from the state (flags can arrive from a jump into this function: hand-written C
    # runtime code branches on flags set before a JMP, 0x829008). Exits: calls, jumps and returns hand the current
    # value back to the state (one store per exit instead of one per flag-setting instruction). The PC is not
    # written back (callees get their target as an argument; nothing reads the field).
    # x87 condition codes C0-C3 (SA2V_X87CC_CALLS=1, the default; 0 = the old output). Unlike EFLAGS, the x87 status
    # word is FPU state that x86 keeps across CALL and RET: a callee's FNSTSW reads the C-bits its caller's FCOM set
    # (CheckDistance 0x77FBD0 -> _CIsqrt 0x8290A0's FNSTSW at 0x82C2AB), and a caller's FNSTSW after a call reads
    # what the callee left. The local C-byte holds either a value this function set since its entry or its last call,
    # or the sentinel -1 = "the state holds the current value". Entry and every call (after it returns) set the
    # sentinel; a read takes the state byte when it sees the sentinel; every exit and every call stores
    # `sentinel ? the state's own byte : local`. Where the optimiser knows which case holds (nearly always: no FCOM
    # since the last call, or an FCOM result, which is 0 or 1) the select folds and the store either disappears
    # (a byte stored back to itself) or is the plain store a dirty value needs.
    targets = (r"sub_[0-9a-f]+(?:\.\w+)?|__remill_function_call|" if os.environ.get("SA2V_FLAGS_WB_CALLS") == "1" else "")
    cc = [o for o in used if 2736 <= o < 2744] if (X87CC and not targets) else []
    allocas = "".join(f"  %sa2v.flag{o} = alloca {FLAGS[o]}, align 4\n" for o in used)
    allocas += "".join((f"  store i8 -1, ptr %sa2v.flag{o}, align 1\n") if o in cc else
                       (f"  %sa2v.fin{o}.p = getelementptr inbounds i8, ptr %state, i32 {o}\n"
                        f"  %sa2v.fin{o} = load {FLAGS[o]}, ptr %sa2v.fin{o}.p, align 1\n"
                        f"  store {FLAGS[o]} %sa2v.fin{o}, ptr %sa2v.flag{o}, align 1\n") for o in used)
    k = [0]
    def wb_one(o, tag):
        w = f"%sa2v.wb{tag}.{o}"
        t = (f"  {w} = load {FLAGS[o]}, ptr %sa2v.flag{o}, align 1\n"
             f"  %sa2v.wbp{tag}.{o} = getelementptr inbounds i8, ptr %state, i32 {o}\n")
        if o in cc:
            t += (f"  %sa2v.wbs{tag}.{o} = icmp eq i8 {w}, -1\n"
                  f"  %sa2v.wbo{tag}.{o} = load i8, ptr %sa2v.wbp{tag}.{o}, align 1\n"
                  f"  %sa2v.wbv{tag}.{o} = select i1 %sa2v.wbs{tag}.{o}, i8 %sa2v.wbo{tag}.{o}, i8 {w}\n")
            w = f"%sa2v.wbv{tag}.{o}"
        return t + f"  store {FLAGS[o]} {w}, ptr %sa2v.wbp{tag}.{o}, align 1\n"
    def writeback(mm):
        k[0] += 1
        t = mm.group(0)
        if lazy_ret and (t.startswith("  ret ") or "@__remill_function_return(" in t):   # SA2V_RET_FLAGS=lazy
            n_lazy[0] += 1
            return "".join(wb_one(o, k[0]) for o in used if o in cc) + t
        return "".join(wb_one(o, k[0]) for o in used if o != 2472) + t
    # Calls (direct and indirect) no longer hand the arithmetic flags back (SA2V_FLAGS_WB_CALLS=1 restores it): no x86
    # calling convention passes EFLAGS into a callee, and callers never read flags a callee leaves (their local copy
    # is not reloaded after a call anyway). Jumps, returns and hyper calls still write back (0x829008 reads flags
    # after a JMP).
    # SA2V_LEAN_RET=1: no write-back before __remill_function_return, only before the `ret` that always follows it
    # (no flag operation in between: the same values reach the state; see LEAN_RET below)
    fret = "" if LEAN_RET else "__remill_function_return|"
    new = re.sub(r"^  (?:ret |(?:%[\w.]+ = )?(?:tail |musttail )?call [^\n]*@(?:" + targets +
                 r"__remill_jump|__remill_missing_block|" + fret + r"__remill_async_hyper_call|"
                 r"__remill_sync_hyper_call)\()", writeback, body, flags=re.M)
    if cc:
        ccn = {n for n, o in flag_geps.items() if o in cc}
        def cc_call(mm):
            k[0] += 1
            pre = "".join(wb_one(o, k[0]) for o in cc)
            if "musttail " in mm.group(0):   # must stay right before its ret
                return pre + mm.group(0)
            return pre + mm.group(0) + "".join(f"  store i8 -1, ptr %sa2v.flag{o}, align 1\n" for o in cc)
        new = re.sub(r"^  (?:%[\w.]+ = )?(?:tail |musttail |notail )?call [^\n]*@(?:sub_[0-9a-f]+(?:\.\w+)?|"
                     r"__remill_function_call)\([^\n]*\n", cc_call, new, flags=re.M)
        def cc_read(mm):
            v, g, o = mm.group(1), mm.group(2), flag_geps.get(mm.group(2))
            if g not in ccn:
                return mm.group(0)
            k[0] += 1; r = f"%sa2v.rd{k[0]}"   # (numbered values like %43 cannot take a suffix)
            return (f"  {r}.v = load i8, ptr {g}, align 1\n"
                    f"  {r}.s = icmp eq i8 {r}.v, -1\n"
                    f"  {r}.p = getelementptr inbounds i8, ptr %state, i32 {o}\n"
                    f"  {r}.t = load i8, ptr {r}.p, align 1\n"
                    f"  {v} = select i1 {r}.s, i8 {r}.t, i8 {r}.v\n")
        new = re.sub(r"^  (%[\w.]+) = load i8, ptr (%[\w.]+), align \d+\n", cc_read, new, flags=re.M)
    new = re.sub(r"^  (%[\w.]+) = getelementptr inbounds (?:nuw )?i8, ptr %state, i(?:32|64) \d+\n",
                 lambda gm: (f"  {gm.group(1)} = getelementptr inbounds i8, ptr %sa2v.flag{flag_geps[gm.group(1)]}, i32 0\n"
                             if gm.group(1) in flag_geps else gm.group(0)), new, flags=re.M)
    new = new[:first_nl] + allocas + new[first_nl:]
    out.append(src[pos:m.start(2)] + new)
    pos = m.end(2)
    changed += 1
out.append(src[pos:])
res = "".join(out)

# The 2-byte tail of each x87 register slot (bytes 8-9 of state.st.elems[i].val) holds nothing in the double-mode
# model (the register is the 8-byte double; OpenSA2's pass stores 0 there). Nothing reads it back as a value
# (FSTP m80 and FSAVE convert from the double), so its stores are dropped: about 0.1 KB per x87 function.
# SA2V_X87_LAYOUT=fx (tools/x87sem/x87_layout.py): the value is the slot's field 0 at 2480 + 16 k, the tail at + 8.
X87_FX = os.environ.get("SA2V_X87_LAYOUT", "") == "fx"
ST0_OFF, VAL_FIELD = (2480, 0) if X87_FX else (2486, 1)
pad_offs = {ST0_OFF + 16 * k + 8 for k in range(8)}
n_pad = 0


def drop_pads(fm):
    """Per function (value names are function-local)."""
    global n_pad
    body = fm.group(0)
    pads = {m.group(1) for m in re.finditer(r"^  (%[\w.]+) = getelementptr inbounds (?:nuw )?i8, ptr %state, i(?:32|64) (\d+)$",
                                            body, flags=re.M) if int(m.group(2)) in pad_offs}
    pads |= {m.group(1) for m in re.finditer(r"^  (%[\w.]+) = getelementptr inbounds %struct\.State, ptr %state, i(?:32|64) 0, "
                                             r"i32 0, i32 7, i32 0, i(?:32|64) %[\w.]+, i32 " + str(VAL_FIELD) + r", i32 0, i(?:32|64) 8$", body, flags=re.M)}
    if not pads:
        return body
    for line in body.split("\n"):   # a load through a pad pointer (one pass; same prefix/boundary rule as the old regex)
        if "= load " in line:
            for lm in re.finditer(r"= load [^,]+, ptr (?=%)", line):
                if hits(line, lm.end(), pads): return body
    def drop(m):
        global n_pad
        if m.group(1) in pads:
            n_pad += 1
            return ""
        return m.group(0)
    return re.sub(r"^  store i16 [^,\n]+, ptr (%[\w.]+), align \d+\n", drop, body, flags=re.M)


res = re.sub(r"^define [^\n]*\{\n.*?^\}\n", drop_pads, res, flags=re.M | re.S)

n_seg = 0
if SEG0:
    def seg0(fm):
        """per function: geps to a zero base point at a constant 0 instead (loads fold to 0), unless anything but a
        plain i32 load uses them"""
        global n_seg
        body = fm.group(0)
        segs = {m.group(1) for m in re.finditer(r"^  (%[\w.]+) = getelementptr inbounds (?:nuw )?i8, ptr %state, i(?:32|64) (\d+)$",
                                                body, flags=re.M) if int(m.group(2)) in SEG0_OFFS}
        if not segs:
            return body
        for line in body.split("\n"):
            if "%" not in line: continue
            for tm in TOK.finditer(line):
                for n in hits(line, tm.start(), segs):
                    if line.startswith(f"  {n} = getelementptr"): continue
                    if not re.search(r"= load i32, ptr " + re.escape(n) + r"(?:,|$)", line): return body
        n_seg += len(segs)
        return re.sub(r"^  (%[\w.]+) = getelementptr inbounds (?:nuw )?i8, ptr %state, i(?:32|64) (\d+)$",
                      lambda m: f"  {m.group(1)} = getelementptr inbounds i8, ptr @sa2v.zero32, i32 0" if m.group(1) in segs else m.group(0),
                      body, flags=re.M)
    res = re.sub(r"^define [^\n]*\{\n.*?^\}\n", seg0, res, flags=re.M | re.S)
    if n_seg: res += "@sa2v.zero32 = internal unnamed_addr constant i32 0, align 8\n"
n_cur = 0
if CUR_FN != "all":
    CUR = re.compile(r"^  store i32 -?\d+, ptr @sa2v_cur_fn, align \d+\n", re.M)
    def curfn(fm):
        global n_cur
        body = fm.group(0)
        keep = None
        if CUR_FN == "entry":   # the store in the entry block (the text before the function's first block label)
            lab = re.search(r"^[\w.]+:", body, flags=re.M)
            first = CUR.search(body)
            if first and (lab is None or first.start() < lab.start()): keep = first.start()
            elif first: keep = first.start()   # (not expected) keep the first store
        def drop(m):
            global n_cur
            if m.start() == keep: return m.group(0)
            n_cur += 1
            return ""
        return CUR.sub(drop, body)
    res = re.sub(r"^define [^\n]*\{\n.*?^\}\n", curfn, res, flags=re.M | re.S)
n_fret = 0
if LEAN_RET:
    res, n_fret = re.subn(r"call ptr @__remill_function_return\(", "call ptr @sa2v.fret(", res)
    if n_fret:
        res += ("define internal ptr @sa2v.fret(ptr %s, i32 %pc, ptr %m) alwaysinline nounwind {\n"
                "  ret ptr %m\n}\n")
open(sys.argv[2], "w").write(res)
print({"flags_local": changed, "skipped": skipped, "pad_stores_dropped": n_pad, "seg0": n_seg, "fret_inlined": n_fret, "cur_fn_dropped": n_cur, "lazy_rets": n_lazy[0], "df_benign": n_df[0]})
