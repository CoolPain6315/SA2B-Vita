#!/usr/bin/env python3
"""Version every lifted function on "the x87 stack is empty at entry" (TOP == 0).

With the sa2v semantics the x87 registers are physical slots state.st.elems[(TOP + i) & 7]. When TOP is a
known constant every slot index becomes a constant, so LLVM can forward stored values, delete dead stores and
keep x87 values in host registers. MSVC code enters functions with the x87 stack empty (it is caller-saved and
must be empty at a call), so TOP at entry is almost always the value FNINIT leaves, 0.

For each lifted `define ptr @sub_X(ptr noalias %state, i32 %program_counter, ptr noalias %memory)`:
  @sub_X.generic : the original body, unchanged (any TOP)
  @sub_X.top0    : the same body with `llvm.assume(TOP == 0)` at entry
  @sub_X         : reads TOP and tail-calls one of the two
Correctness does not depend on the assumption: the wrapper only takes the specialised path when it holds.

The fast clone also requires the control word's precision field to be PC24 (the game thread's setting after
D3D9 CreateDevice), re-storing the word with PC cleared so every op's precision check folds away until a FLDCW
in the function writes a new word.

Speculative PC24 rounding (SA2V_SPEC=1): in the fast clone of a function that calls no other function, every PC24
rounding is the plain float conversion pair, without the per-operation range test (about half of the time in the
matrix kernels on the Vita). The wrapper clears the FPU's cumulative overflow/underflow flags, calls the clone and
reads them: plain rounding differs from the x87's (wide-exponent) PC24 rounding only when the conversion overflows
or underflows inexactly, which raises one of them (checked on the Vita for 1.6 M values in all four rounding modes,
evidence/x87sem-vita-15). Then the wrapper undoes the clone's guest stores (logged), restores the CPU state it may
have written (a snapshot of the register area) and runs the generic version from the start. The undo log is a
per-thread runtime buffer (sa2v_spec_log); a call that overflows it stops logging, and if that call then needs to
roll back the runtime stops with an error (never a silent wrong result).
The flag access is a target matter: inline vmrs/vmsr for the Vita; runtime calls for the host tests.

Usage: top0_version.py IN.ll OUT.ll SW_OFFSET [CW_OFFSET [TARGET]]
"""
import os
import re
import sys

SPEC = os.environ.get("SA2V_SPEC") == "1"
# Byte ranges of the state each clone writes, measured on the optimised code by spec_lint.py (pipeline.sh runs a
# first build to get them); without them the wrapper snapshots the whole region.
# Empty x87 registers are dead at return (SA2V_DEAD_SLOTS=1, D-005): in the fast clone, just before each return,
# every slot outside the occupied part of the stack is overwritten with an unspecified value, which lets the
# optimiser delete all earlier stores of values that were pushed and popped inside the function. The clone is
# entered with TOP == 0 and (MSVC convention) an empty stack, so at return slots TOP..7 are the occupied ones
# (none when TOP == 0). Only FSAVE-type images or reads of empty registers (stack faults) could see the difference.
# Tried 2026-10-22: slower on the Vita (evidence/x87sem-vita-24; the earlier stores survived), so off by default.
DEAD_SLOTS = os.environ.get("SA2V_DEAD_SLOTS") == "1"
# SA2V_PC24_CALLS=assume (opt-in, 2026-10-27): in the fast clone the PC24 fact is re-asserted after every call to a
# translated function (load CW, assume PC == 0, re-store with PC cleared), as at entry. Without it every x87 op after
# a call reloads the control word and selects between the rounded and the unrounded result (the callee might have
# changed PC). Assumption: no callee returns with a different precision than it was entered with. Evidence: the exe's
# 1,416 FLDCW sites are the FIST save/restore idiom (FNSTCW ... FLDCW ... FLDCW) but 32; those 32 are the CRT's
# _controlfp / _fpreset / strtod-family paths and tools-side word restores (PERFORMANCE.md, PC24 dynamic census).
# SA2V_TOP0_GENERIC_ABORT=1 (job-safe twins, tools/jobtwin/gen.sh, 2026-11-15): the generic version is not emitted. A twin entered with a
# non-empty x87 stack or a non-PC24 control word calls sa2v_jt_abort(entry address) instead: the job is undone and runs inline, exactly. The
# generic body was a second full copy of every x87 twin (about half of the twins' code).
GENERIC_ABORT = os.environ.get("SA2V_TOP0_GENERIC_ABORT") == "1"
GENERIC_KEEP = set(os.environ.get("SA2V_TOP0_GENERIC_KEEP", "").replace(",", " ").split())   # sub_X addresses (hex) that keep the generic copy anyway
PC24_CALLS = os.environ.get("SA2V_PC24_CALLS", "reload")
if PC24_CALLS not in ("reload", "assume"): sys.exit(f"SA2V_PC24_CALLS must be reload or assume, not {PC24_CALLS}")


def assume_pc24_after_calls(body, cw_off):
    """After each `call ptr @sub_...` (a translated callee) in the fast clone: re-load the control word, assume PC24
    and re-store it with PC cleared, so later precision tests fold again."""
    k = 0
    def repl(m):
        nonlocal k
        k += 1
        c = f"%sa2v.pcc{k}"
        return (m.group(0) +
                f"  {c}.p = getelementptr inbounds i8, ptr %state, i64 {cw_off}\n"
                f"  {c}.cw = load i16, ptr {c}.p, align 2\n  {c}.pc = and i16 {c}.cw, 768\n"
                f"  {c}.is = icmp eq i16 {c}.pc, 0\n  call void @llvm.assume(i1 {c}.is)\n"
                f"  {c}.z = and i16 {c}.cw, -769\n  store i16 {c}.z, ptr {c}.p, align 2\n")
    return re.sub(r"^  %[A-Za-z0-9_.$]+ = (?:tail )?call ptr @sub_[0-9a-f]+\([^\n]*\n", repl, body, flags=re.M)
ST0_OFF, ST_STRIDE = 2486, 16    # keep equal to build/x87sem/offsets_*.h (VITA_ST0 / HOST_ST0)
if os.environ.get("SA2V_X87_LAYOUT", "") == "fx": ST0_OFF = 2480   # tools/x87sem/x87_layout.py (tools/x87sem/x87fx/offsets_*.h)


def dead_slots(body, sw_off):
    k = 0
    def repl(m):
        nonlocal k
        k += 1
        d = f"%ds{k}"
        t = (f"  {d}.swp = getelementptr inbounds i8, ptr %state, i64 {sw_off}\n"
             f"  {d}.sw = load i16, ptr {d}.swp, align 2\n  {d}.ta = and i16 {d}.sw, 14336\n"
             f"  {d}.t = lshr i16 {d}.ta, 11\n  {d}.nz = icmp ne i16 {d}.t, 0\n"
             f"  {d}.z = freeze double poison\n  {d}.zh = freeze i16 poison\n")
        for i in range(8):
            o = ST0_OFF + ST_STRIDE * i
            t += (f"  {d}.ge{i} = icmp ule i16 {d}.t, {i}\n  {d}.occ{i} = and i1 {d}.nz, {d}.ge{i}\n"
                  f"  {d}.p{i} = getelementptr inbounds i8, ptr %state, i64 {o}\n"
                  f"  {d}.v{i} = load double, ptr {d}.p{i}, align 2\n"
                  f"  {d}.s{i} = select i1 {d}.occ{i}, double {d}.v{i}, double {d}.z\n"
                  f"  store double {d}.s{i}, ptr {d}.p{i}, align 2\n"
                  f"  {d}.q{i} = getelementptr inbounds i8, ptr %state, i64 {o + 8}\n"
                  f"  {d}.w{i} = load i16, ptr {d}.q{i}, align 2\n"
                  f"  {d}.h{i} = select i1 {d}.occ{i}, i16 {d}.w{i}, i16 {d}.zh\n"
                  f"  store i16 {d}.h{i}, ptr {d}.q{i}, align 2\n")
        return t + m.group(0)
    return re.sub(r"^  ret ptr %[A-Za-z0-9_.]+\n", repl, body, flags=re.M)



# Arithmetic flags are dead at every return and every call or jump out of the function (SA2V_DEAD_FLAGS, default
# on): MSVC code never passes CF/PF/AF/ZF/SF/OF across a call or return. Remill keeps each flag as a byte in the
# state, so without this every flag update in a function survives as a store; an unspecified value stored just
# before each exit lets the optimiser delete them and the flag arithmetic feeding them (code size: about 45 % of
# the stores in sampled functions were flag bytes, evidence/codesize-01). DF (2075) is left alone.
DEAD_FLAGS = os.environ.get("SA2V_DEAD_FLAGS", "0") == "1"   # superseded by flags_local.py (exit stores did not let DSE remove the earlier ones across paths)
FLAG_OFFS = (2065, 2067, 2069, 2071, 2073, 2077)   # CF PF AF ZF SF OF (keep equal to the State layout)


def dead_flags(body):
    k = 0
    def ins(m):
        nonlocal k
        k += 1
        t = f"  %dfl{k}.z = freeze i8 poison\n"
        for o in FLAG_OFFS:
            t += (f"  %dfl{k}.p{o} = getelementptr inbounds i8, ptr %state, i64 {o}\n"
                  f"  store i8 %dfl{k}.z, ptr %dfl{k}.p{o}, align 1\n")
        return t + m.group(0)
    return re.sub(r"^  (?:ret ptr %[A-Za-z0-9_.]+|%[A-Za-z0-9_.]+ = (?:tail |musttail )?call ptr @__remill_(?:function_call|jump)\()",
                  ins, body, flags=re.M)

RANGES = __import__("json").load(open(os.environ["SA2V_SPEC_RANGES"])) if os.environ.get("SA2V_SPEC_RANGES") else {}
SPEC_LOG_CAP = 65536             # undo entries per thread; keep equal to SA2V_SPEC_LOG_CAP in the runtime
SNAP_OFF, SNAP_LEN = 2048, 768   # arithmetic flags, segment bases, GPRs, PC, x87 slots, x87 status/control words
MEM_TY = {"8": ("i8", "i8", 1), "16": ("i16", "i16", 2), "32": ("i32", "i32", 4), "64": ("i64", "i64", 8),
          "f32": ("float", "i32", 4), "f64": ("double", "i64", 8)}
ALLOWED = re.compile(r"llvm\.|__remill_(read|write)_memory_(8|16|32|64|f32|f64|f80_dbl)$|__sa2v_pc24$|sa2v_guest_base$|"
                     r"sa2v_mem(cpy|set)$|__remill_(function_return|missing_block|error|compare_\w+|"
                     r"flag_computation_\w+|undefined_\w+)$")


def _unused_blocks_acyclic(body):
    """True if the function's control-flow graph has no cycle (each block runs at most once per call)."""
    succ, order, cur = {}, [], None
    for line in body.split("\n"):
        m = re.match(r"^([A-Za-z0-9_.$\-]+):", line)
        if m:
            cur = m.group(1); order.append(cur); succ[cur] = []
        elif cur is not None:
            succ[cur] += re.findall(r"label %([A-Za-z0-9_.$\-]+)", line)
    state = {}
    def dfs(b):   # iterative DFS with colours
        stack = [(b, iter(succ.get(b, ())))]
        state[b] = 1
        while stack:
            node, it = stack[-1]
            nxt = next(it, None)
            if nxt is None:
                state[node] = 2; stack.pop(); continue
            if state.get(nxt) == 1:
                return False
            if nxt not in state:
                state[nxt] = 1; stack.append((nxt, iter(succ.get(nxt, ()))))
        return True
    return bool(order) and dfs(order[0])


def add_log_arg(text, callee):
    """Append `, ptr %sa2v.log` to every call of @callee (renamed to @callee.log); returns (text, count)."""
    out, pos, n = [], 0, 0
    key = "@" + callee + "("
    while True:
        i = text.find(key, pos)
        if i < 0:
            break
        j, depth = i + len(key), 1
        while depth:
            depth += {"(": 1, ")": -1}.get(text[j], 0); j += 1
        out.append(text[pos:i] + "@" + callee + ".log(" + text[i + len(key):j - 1] + ", ptr %sa2v.log)")
        pos, n = j, n + 1
    out.append(text[pos:])
    return "".join(out), n


def speculate(body):
    """The fast clone's body with unchecked PC24 rounding and logged guest stores, or None if it does not qualify
    (no PC24 rounding, a call to anything but memory/flag helpers, or 10-byte stores, which are not logged yet).
    The checking itself is in the wrapper (spec_wrapper): the call boundary orders every FP operation of the
    clone between the flag clear and the flag read, whatever the optimiser does inside."""
    if "@__sa2v_pc24(" not in body:
        return None
    if any(not ALLOWED.match(c) for c in re.findall(r"call [^@\n]*@([A-Za-z0-9_.$]+)\(", body)):
        return None
    if "@__remill_write_memory_f80_dbl(" in body:
        return None
    body = body.replace("@__sa2v_pc24(", "@__sa2v_pc24.fast(")
    for suf in MEM_TY:
        body, _ = add_log_arg(body, f"__remill_write_memory_{suf}")
    return body


def spec_wrapper(name, go, target):
    """Wrapper for a speculative function: generic unless TOP == 0 and PC24; else snapshot the register area, reset
    the undo log, clear the FPU's overflow/underflow flags, call the fast clone, read the flags; on a hit undo the
    clone's guest stores, restore the snapshot and run the generic version from the start."""
    if target == "vita":
        clear = ("  %fp0 = call i32 asm sideeffect \"vmrs $0, fpscr\", \"=r,~{memory}\"()\n"
                 "  %fp1 = and i32 %fp0, -13\n"
                 "  call void asm sideeffect \"vmsr fpscr, $0\", \"r,~{memory}\"(i32 %fp1)\n")
        test = ("  %fl = call i32 asm sideeffect \"vmrs $0, fpscr\", \"=r,~{memory}\"()\n"
                "  %fm = and i32 %fl, 12\n")
    else:
        clear = "  call void @sa2v_spec_flags_clear()\n"
        test = "  %fm = call i32 @sa2v_spec_flags()\n"
    rs = RANGES.get(name, [[SNAP_OFF, SNAP_LEN]])
    save = restore = ""
    for i, (o, n) in enumerate(rs):
        save += (f"  %src{i} = getelementptr inbounds i8, ptr %state, i64 {o}\n"
                 f"  %dst{i} = getelementptr inbounds i8, ptr %snap, i64 {o - SNAP_OFF}\n"
                 f"  call void @llvm.memcpy.p0.p0.i64(ptr align 1 %dst{i}, ptr align 1 %src{i}, i64 {n}, i1 false)\n")
        restore += f"  call void @llvm.memcpy.p0.p0.i64(ptr align 1 %src{i}, ptr align 1 %dst{i}, i64 {n}, i1 false)\n"
    return (f"define ptr @{name}(ptr noalias %state, i32 %program_counter, ptr noalias %memory) {{\n"
            f"entry:\n  %snap = alloca [{SNAP_LEN} x i8], align 8\n" + go +
            f"  br i1 %go, label %fast, label %slow\n"
            f"fast:\n" + save +
            f"  %log = call ptr @sa2v_spec_log()\n  store i32 0, ptr %log, align 8\n" + clear +
            f"  %r0 = call ptr @{name}.top0(ptr %state, i32 %program_counter, ptr %memory, ptr %log)\n" + test +
            f"  %bad = icmp ne i32 %fm, 0\n"
            f"  br i1 %bad, label %undo, label %ok, !prof !{{!\"branch_weights\", i32 1, i32 100000}}\n"
            f"ok:\n  ret ptr %r0\n"
            f"undo:\n  call void @sa2v_spec_undo(ptr %log)\n"
            + restore +
            f"  %r2 = tail call ptr @{name}.generic(ptr %state, i32 %program_counter, ptr %memory)\n  ret ptr %r2\n"
            f"slow:\n  %r1 = musttail call ptr @{name}.generic(ptr %state, i32 %program_counter, ptr %memory)\n"
            f"  ret ptr %r1\n}}\n")


def log_helpers(target):
    h = ""
    for suf, (ty, ity, size) in MEM_TY.items():
        h += (f"define internal ptr @__remill_write_memory_{suf}.log(ptr %m, i32 %a, {ty} %v, ptr %L) alwaysinline {{\n"
              f"  %x = zext i32 %a to i64\n  %p = getelementptr i8, ptr %m, i64 %x\n"
              f"  %old = load {ity}, ptr %p, align 1\n"
              + (f"  %o = zext {ity} %old to i64\n" if ity != "i64" else "  %o = or i64 %old, 0\n") +
              f"  %n = load i32, ptr %L, align 8\n  %n1 = add i32 %n, 1\n  store i32 %n1, ptr %L, align 8\n"
              f"  %room = icmp ult i32 %n, {SPEC_LOG_CAP}\n  br i1 %room, label %log, label %done\nlog:\n"
              f"  %nx = zext i32 %n to i64\n  %o16 = shl i64 %nx, 4\n  %o8 = add i64 %o16, 8\n"
              f"  %e = getelementptr inbounds i8, ptr %L, i64 %o8\n  store i64 %o, ptr %e, align 8\n"
              f"  %ea = getelementptr inbounds i8, ptr %e, i64 8\n  store i32 %a, ptr %ea, align 4\n"
              f"  %es = getelementptr inbounds i8, ptr %e, i64 12\n  store i32 {size}, ptr %es, align 4\n"
              f"  br label %done\ndone:\n"
              f"  store {ty} %v, ptr %p, align 1\n  ret ptr %m\n}}\n")
    h += ("declare void @sa2v_spec_undo(ptr)\n"
          "declare ptr @sa2v_spec_log() memory(none) nounwind willreturn\n")
    if target != "vita":
        h += "declare void @sa2v_spec_flags_clear()\ndeclare i32 @sa2v_spec_flags()\n"
    return h

src = open(sys.argv[1]).read()
sw_off = int(sys.argv[3])
cw_off = int(sys.argv[4]) if len(sys.argv) > 4 else None
target = sys.argv[5] if len(sys.argv) > 5 else "host"
n_spec = 0
defs = list(re.finditer(r"^define ptr @(sub_[0-9a-f]+)\(ptr noalias %state, i32 %program_counter, ptr noalias %memory\)([^{]*)\{\n",
                        src, flags=re.M))
out, pos, n = [], 0, 0
for m in defs:
    name, attrs = m.group(1), m.group(2)
    end = src.index("\n}\n", m.end()) + 3
    body = src[m.end():end]                       # everything after the opening brace, through "}\n"
    if DEAD_FLAGS:
        body = dead_flags(body)
    # Only functions that execute x87 instructions gain from the clone; others stay single (code size: every
    # clone doubles the function, evidence/codesize-01). Remill's inlined semantics keep their mangled names
    # (_GLOBAL__N_1 + length + name), and every x87 mnemonic starts with F (DEF_FPU_SEM helpers with DoF).
    if not re.search(r"_GLOBAL__N_1\d+(?:Do)?F[A-Z]", body):
        out.append(src[pos:m.end()] + body)
        pos = end
        n_plain = globals().get("n_plain", 0) + 1
        globals()["n_plain"] = n_plain
        continue
    out.append(src[pos:m.start()])
    # noinline: the wrapper reaches each version by a tail call (a branch), and spec_lint.py can find the clone
    hdr = lambda nm: f"define internal ptr @{nm}(ptr noalias %state, i32 %program_counter, ptr noalias %memory) noinline{attrs}{{\n"
    # The generic version runs only when the x87 stack is not empty at entry or the precision is not PC24 (start-up,
    # rare paths): compiled for size (code size, evidence/codesize-01). SA2V_GENERIC_SPEED=1 keeps -O2 speed.
    gattr = "" if os.environ.get("SA2V_GENERIC_SPEED") == "1" else " minsize optsize cold"
    if GENERIC_ABORT and name[4:] not in GENERIC_KEEP:
        out.append(hdr(name + ".generic").replace(" noinline", " noinline cold", 1) +
                   "entry:\n  call void @sa2v_jt_abort(i32 %program_counter)\n  unreachable\n}\n")
    else:
        out.append(hdr(name + ".generic").replace(" noinline", " noinline" + gattr, 1) + body)
    first_nl = body.index("\n") + 1               # after the entry block's label line
    assume = (f"  %sa2v.swp = getelementptr inbounds i8, ptr %state, i64 {sw_off}\n"
              f"  %sa2v.sw = load i16, ptr %sa2v.swp, align 2\n"
              f"  %sa2v.top = and i16 %sa2v.sw, 14336\n"
              f"  %sa2v.top0 = icmp eq i16 %sa2v.top, 0\n"
              f"  call void @llvm.assume(i1 %sa2v.top0)\n"
              # Re-store the word with TOP cleared (a no-op on this path, where TOP is 0): later loads of the
              # status word forward from this store, so TOP is a known constant to the optimiser.
              f"  %sa2v.swz = and i16 %sa2v.sw, -14337\n"
              f"  store i16 %sa2v.swz, ptr %sa2v.swp, align 2\n")
    if cw_off is not None:
        assume += (f"  %sa2v.cwp = getelementptr inbounds i8, ptr %state, i64 {cw_off}\n"
                   f"  %sa2v.cw = load i16, ptr %sa2v.cwp, align 2\n"
                   f"  %sa2v.pc = and i16 %sa2v.cw, 768\n"
                   f"  %sa2v.pc24 = icmp eq i16 %sa2v.pc, 0\n"
                   f"  call void @llvm.assume(i1 %sa2v.pc24)\n"
                   f"  %sa2v.cwz = and i16 %sa2v.cw, -769\n"
                   f"  store i16 %sa2v.cwz, ptr %sa2v.cwp, align 2\n")
    # After the preemption check (tools/x87sem/preempt.py puts it at the end of the entry block): its rare path calls
    # the scheduler, an opaque call that would make the optimiser forget the TOP/PC facts established before it.
    pre = body.find("  call void @sa2v_preempt_check(ptr %state)\n")
    at = body.index("\n", pre) + 1 if pre >= 0 else first_nl
    fast = body[:at] + assume + body[at:]
    if PC24_CALLS == "assume" and cw_off is not None:
        fast = assume_pc24_after_calls(fast, cw_off)
    if DEAD_SLOTS:
        fast = dead_slots(fast, sw_off)
    spec = speculate(fast) if SPEC and cw_off is not None else None
    if spec is not None:
        fast, n_spec = spec, n_spec + 1
    if spec is not None:
        # the undo log as a noalias argument: a distinct object to the optimiser, so log writes never look like
        # writes to the CPU state or guest memory (a call result would, once the state pointer has escaped)
        out.append(hdr(name + ".top0").replace("ptr noalias %memory)", "ptr noalias %memory, ptr noalias %sa2v.log)") + fast)
    else:
        out.append(hdr(name + ".top0") + fast)
    go = (f"  %swp = getelementptr inbounds i8, ptr %state, i64 {sw_off}\n"
          f"  %sw = load i16, ptr %swp, align 2\n"
          f"  %top = and i16 %sw, 14336\n"
          f"  %is0 = icmp eq i16 %top, 0\n"
          + (f"  %cwp = getelementptr inbounds i8, ptr %state, i64 {cw_off}\n"
             f"  %cw = load i16, ptr %cwp, align 2\n"
             f"  %pcb = and i16 %cw, 768\n"
             f"  %ispc24 = icmp eq i16 %pcb, 0\n"
             f"  %go = and i1 %is0, %ispc24\n" if cw_off is not None else "  %go = and i1 %is0, true\n"))
    if spec is not None:
        out.append(spec_wrapper(name, go, target))
        pos = end
        n += 1
        continue
    out.append(f"define ptr @{name}(ptr noalias %state, i32 %program_counter, ptr noalias %memory) {{\n"
               f"entry:\n"
               f"  %swp = getelementptr inbounds i8, ptr %state, i64 {sw_off}\n"
               f"  %sw = load i16, ptr %swp, align 2\n"
               f"  %top = and i16 %sw, 14336\n"
               f"  %is0 = icmp eq i16 %top, 0\n"
               + (f"  %cwp = getelementptr inbounds i8, ptr %state, i64 {cw_off}\n"
                  f"  %cw = load i16, ptr %cwp, align 2\n"
                  f"  %pcb = and i16 %cw, 768\n"
                  f"  %ispc24 = icmp eq i16 %pcb, 0\n"
                  f"  %go = and i1 %is0, %ispc24\n" if cw_off is not None else "  %go = and i1 %is0, true\n")
               + f"  br i1 %go, label %fast, label %slow\n"
               f"fast:\n  %r0 = musttail call ptr @{name}.top0(ptr %state, i32 %program_counter, ptr %memory)\n  ret ptr %r0\n"
               f"slow:\n  %r1 = musttail call ptr @{name}.generic(ptr %state, i32 %program_counter, ptr %memory)\n  ret ptr %r1\n"
               f"}}\n")
    pos = end
    n += 1
out.append(src[pos:])
res = "".join(out)
if n and GENERIC_ABORT and "declare void @sa2v_jt_abort(" not in res:
    res += "declare void @sa2v_jt_abort(i32) noreturn\n"
if n and "declare void @llvm.assume(i1" not in res:
    res += "declare void @llvm.assume(i1 noundef)\n"
if n_spec:
    res += log_helpers(target)
    if "declare void @llvm.memcpy.p0.p0.i64(" not in res:
        res += "declare void @llvm.memcpy.p0.p0.i64(ptr noalias nocapture writeonly, ptr noalias nocapture readonly, i64, i1 immarg)\n"
open(sys.argv[2], "w").write(res)
print({"versioned": n, "speculative": n_spec, "not_x87": globals().get("n_plain", 0)})
