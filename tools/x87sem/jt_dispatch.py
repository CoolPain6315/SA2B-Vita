#!/usr/bin/env python3
"""Keep switch jump-table dispatch inside the lifted function.

Remill lifts an indirect jump (`jmp [table+reg*4]`) as a tail call to __remill_jump, which leaves the function; the
glue then had to find the target as if it were a function entry, so every jump-table label was translated as its
own "function" duplicating the code from the label to the end (about half of all translated entries).

lift.sh (LIFT_JT) lifts such a function from a small synthetic entry stub placed just after its code:
    jz L1; jz L2; ...; jz Ln; jmp ENTRY
so Remill's trace lifter decodes every table label as a block of the same function. This pass then
  1. names the lifted function after the real entry (sub_ENTRY instead of sub_STUB),
  2. finds the block of each guest address by following the PC arithmetic Remill emits (each instruction block
     starts `%a = load NEXT_PC; store %a, PC; %b = add %a, LEN`; direct branch targets are NEXT_PC + const),
  3. replaces the entry block's branch into the stub with `switch %program_counter` (ENTRY -> its block, each label
     -> its block): the stub becomes dead code; the glue can also enter the function at a label (a jump-table
     entry reached from elsewhere: the link table maps the label to this function),
  4. replaces each `tail call @__remill_jump(state, T, mem); ret` with `switch T` over the labels' blocks, falling
     back to the original tail call for any other target.
At every rewritten edge the guest PC (NEXT_PC/PC allocas) already holds the target address and the memory pointer
is in its alloca, exactly what the target block's code reads first, so no other state needs to move.
Without a stub (plain lift) only step 4 (and the label cases of step 3) apply, for labels that happen to be blocks.

Usage: jt_dispatch.py MODULE.ll JT.json        (JT.json from lift.sh: {"va", "stub", "labels"}; rewrites in place)
       jt_dispatch.py --preserve-entry MODULE.ll JT.json  (before fix_module.py; keep recursive entry body)
       jt_dispatch.py --map MODULE.ll 0xENTRY  (print "addr len" of every instruction block, for checking)"""
import json, os, re, sys

NO_SITE = os.environ.get("JT_NO_SITE") == "1"   # testing: leave __remill_jump sites alone (labels via the glue only)

DEF = re.compile(r"^define [^\n]*@(sub_[0-9a-f]+)\(ptr noalias %state, i32 %program_counter, ptr noalias %memory\)[^\n]*\{\n(.*?)^\}$",
                 re.M | re.S)
LABEL = re.compile(r"^([-\w.$]+):(\s*;.*)?$")
INT = re.compile(r"^-?\d+$")


def preserve_recursive_entry(src, va, stub):
    """Remill can put a recursive owner's real entry in a separate function from the synthetic label stub.
    Keep that body before fix_module drops non-entry definitions. The stub's entry edge and recursive calls
    then reach the preserved body, while indirect label jumps still enter the owner's dispatch switch.
    """
    if stub is None:
        return src, False
    src = re.sub(r"@(sub_[0-9a-f]+)\.\d+\b", r"@\1", src)
    name, helper = "sub_%x" % va, "jt_body_%x" % va
    if not any(m.group(1) == name for m in DEF.finditer(src)):
        return src, False
    src = src.replace("@" + name + "(", "@" + helper + "(")
    # All call shapes have the same lifted ABI; the definition supplies their declaration.
    src = re.sub(r"^declare [^\n]*@%s\([^\n]*\n" % helper, "", src, flags=re.M)
    return src, True


def split_blocks(body):
    """[(name, [lines])]; the entry block is named '0' when unnamed (LLVM numbers it %0)"""
    blocks = [["0", []]]
    for line in body.split("\n"):
        m = LABEL.match(line)
        if m:
            blocks.append([m.group(1), []])
        elif line.strip():
            blocks[-1][1].append(line)
    if not blocks[0][1]: blocks.pop(0)
    return blocks


def track(blocks, entry_pc):
    """guest address of each instruction-head block: {block: (addr, len)}, plus conflicts"""
    names = {b[0]: i for i, b in enumerate(blocks)}
    at = {blocks[0][0]: entry_pc}; rat = {blocks[0][0]: None}; work = [blocks[0][0]]; heads = {}; conflicts = []
    done = set()
    while work:
        bn = work.pop()
        if bn in done: continue
        done.add(bn)
        cur = at[bn]; val = {"%program_counter": entry_pc}; ret = rat.get(bn); fall = None
        lines = blocks[names[bn]][1]
        # head block: `%a = load i32, ptr %NEXT_PC` then `store i32 %a, ptr %PC` then `%b = add i32 %a, LEN`
        if len(lines) >= 3:
            m0 = re.match(r"^\s+(%\S+) = load i32, ptr %NEXT_PC\b", lines[0])
            if m0 and re.match(r"^\s+store i32 " + re.escape(m0.group(1)) + r", ptr %PC\b", lines[1]):
                m2 = re.match(r"^\s+%\S+ = add i32 " + re.escape(m0.group(1)) + r", (\d+)$", lines[2])
                if isinstance(cur, int): heads[bn] = (cur, int(m2.group(1)) if m2 else None)
                if isinstance(cur, int) and m2: fall = (cur + int(m2.group(1))) & 0xFFFFFFFF
        def v(x):
            if INT.match(x): return int(x)
            return val.get(x)
        succ = []
        for line in lines:
            s = line.strip()
            m = re.match(r"^(%\S+) = load i32, ptr %NEXT_PC\b", s)
            if m: val[m.group(1)] = cur; continue
            # a direct call keeps the return address in RETURN_PC and continues with NEXT_PC = RETURN_PC
            m = re.match(r"^(%\S+) = load i32, ptr %RETURN_PC\b", s)
            if m: val[m.group(1)] = ret; continue
            m = re.match(r"^store i32 (\S+), ptr %RETURN_PC\b", s)
            if m: ret = v(m.group(1)); continue
            m = re.match(r"^(%\S+) = (add|sub) (?:nuw |nsw )*i32 (\S+), (\S+)$", s)
            if m:
                a, b = v(m.group(3)), v(m.group(4))
                if isinstance(a, int) and isinstance(b, int):
                    val[m.group(1)] = (a + b if m.group(2) == "add" else a - b) & 0xFFFFFFFF
                continue
            m = re.match(r"^(%\S+) = select i1 \S+, i32 (\S+), i32 (\S+)$", s)
            if m:
                a, b = v(m.group(2)), v(m.group(3))
                if isinstance(a, int) and isinstance(b, int): val[m.group(1)] = ("sel", a, b)
                continue
            m = re.match(r"^store i32 (\S+), ptr %NEXT_PC\b", s)
            if m: cur = v(m.group(1)); continue
            m = re.match(r"^br label %(\S+)$", s)
            if m: succ = [(m.group(1), cur if isinstance(cur, int) else None)]; continue
            m = re.match(r"^br i1 (\S+), label %(\S+), label %(\S+)", s)
            if m:
                if isinstance(cur, tuple):
                    # a conditional jump: NEXT_PC = select(c, a, b), one of them the fall-through; the branch
                    # tests BRANCH_TAKEN == 1, so its true edge is the other one (the select's order varies: jp/jnp)
                    a, b = cur[1], cur[2]
                    taken = a if b == fall else b if a == fall else None
                    if taken is None or val.get(m.group(1)) != "taken?":
                        succ = [(m.group(2), None), (m.group(3), None)]
                    else:
                        succ = [(m.group(2), taken), (m.group(3), fall)]
                else: succ = [(m.group(2), cur), (m.group(3), cur)]
                continue
            m = re.match(r"^(%\S+) = load i8, ptr %BRANCH_TAKEN\b", s)
            if m: val[m.group(1)] = "bt"; continue
            m = re.match(r"^(%\S+) = icmp (eq i8 (\S+), 1|ne i8 (\S+), 0)$", s)
            if m and val.get(m.group(3) or m.group(4)) == "bt": val[m.group(1)] = "taken?"; continue
            if s.startswith("switch "):
                succ = [(t, cur if isinstance(cur, int) else None) for t in re.findall(r"label %([-\w.$]+)", s)]
                # the switch's case lines follow on further lines
                continue
            if s.startswith("i32 ") and "label %" in s:   # continuation of a multi-line switch
                succ += [(t, cur if isinstance(cur, int) else None) for t in re.findall(r"label %([-\w.$]+)", s)]
        for t, pc in succ:
            if t not in names: continue
            if t in rat and rat[t] != ret: rat[t] = None   # RETURN_PC carried along (an indirect call's return)
            elif t not in rat: rat[t] = ret if isinstance(ret, int) else None
            if t in at and at[t] != pc:
                conflicts.append((t, at[t], pc)); at[t] = None
            elif t not in at:
                at[t] = pc
            work.append(t)
    return heads, conflicts


def rewrite(src, va, stub, labels):
    va_name = "sub_%x" % va
    entry_name = "sub_%x" % (stub if stub is not None else va)
    m = next((m for m in DEF.finditer(src) if m.group(1) == entry_name), None)
    if not m: raise SystemExit("jt_dispatch: no definition of %s" % entry_name)
    body = m.group(2)
    blocks = split_blocks(body)
    heads, conflicts = track(blocks, stub if stub is not None else va)
    if conflicts: raise SystemExit("jt_dispatch: PC conflicts %s" % conflicts[:4])
    by_addr = {}
    for bn, (a, ln) in heads.items(): by_addr.setdefault(a, []).append(bn)
    names = {b[0]: b for b in blocks}
    def usable(bn):
        first = names[bn][1][0].strip() if names[bn][1] else ""
        return " = phi " not in first
    target = {}
    for L in labels:
        bs = [b for b in by_addr.get(L, []) if usable(b)]
        if len(bs) == 1: target[L] = bs[0]
    stats = {"labels": len(labels), "label_blocks": len(target), "missing": [hex(L) for L in labels if L not in target]}
    entry_blk = by_addr.get(va, [None])
    if len(entry_blk) != 1 or entry_blk[0] is None: raise SystemExit("jt_dispatch: no unique block for entry 0x%x" % va)
    entry_blk = entry_blk[0]
    if any(re.search(r"\bcall ptr @%s\(" % va_name, line) for line in names[entry_blk][1]):
        raise SystemExit("jt_dispatch: entry 0x%x calls itself without executing its body; preserve the real entry before fix_module" % va)
    if stub is not None and entry_blk == blocks[0][0]: raise SystemExit("jt_dispatch: stub entry not found")
    cases = "\n".join("    i32 %d, label %%%s" % (L, target[L]) for L in sorted(target))
    out = []
    njump = 0
    for i, (bn, lines) in enumerate(blocks):
        if i > 0: out.append("\n%s:" % bn)
        k = 0
        while k < len(lines):
            line = lines[k]
            if i == 0 and k == len(lines) - 1:
                # entry terminator: dispatch on the address the caller entered at
                assert re.match(r"^\s+br label %", line), line
                out.append("  switch i32 %%program_counter, label %%%s [\n%s\n  ]" % (entry_blk, cases))
                k += 1; continue
            mj = re.match(r"^\s+(%\S+) = tail call ptr @__remill_jump\(ptr %state, i32 (\S+), ptr (\S+)\)$", line)
            if mj and target and not NO_SITE and k + 1 < len(lines) and lines[k + 1].strip() == "ret ptr %s" % mj.group(1):
                r, t, mem = mj.groups()
                out.append("  switch i32 %s, label %%jt.out.%d [\n%s\n  ]" % (t, njump, cases))
                out.append("\njt.out.%d:" % njump)
                out.append("  %%jt.r.%d = tail call ptr @__remill_jump(ptr %%state, i32 %s, ptr %s)" % (njump, t, mem))
                out.append("  ret ptr %%jt.r.%d" % njump)
                njump += 1; k += 2; continue
            out.append(line); k += 1
    stats["jump_sites"] = njump
    new = "\n".join(out) + "\n"
    head = src[:m.start(2)]; tail = src[m.end(2):]
    if stub is not None:
        head = head.replace("@%s(" % entry_name, "@%s(" % va_name, 1)
        # the real entry may also be declared (a recursive call): the definition replaces the declaration
        head = re.sub(r"^declare [^\n]*@%s\([^\n]*\n" % va_name, "", head, flags=re.M)
        tail = re.sub(r"^declare [^\n]*@%s\([^\n]*\n" % va_name, "", tail, flags=re.M)
        head = head.replace("@%s(" % entry_name, "@%s(" % va_name)
        tail = tail.replace("@%s(" % entry_name, "@%s(" % va_name)
    return head + new + tail, stats


def main():
    if sys.argv[1] == "--preserve-entry":
        p, jt = sys.argv[2], json.load(open(sys.argv[3]))
        src, kept = preserve_recursive_entry(open(p).read(), int(jt["va"], 16),
                                            int(jt["stub"], 16) if jt.get("stub") else None)
        open(p, "w").write(src)
        print(json.dumps({"recursive_entry_preserved": kept}))
        return
    if sys.argv[1] == "--map":
        src = open(sys.argv[2]).read(); e = int(sys.argv[3], 16)
        m = next(m for m in DEF.finditer(src) if m.group(1) == "sub_%x" % e)
        heads, conflicts = track(split_blocks(m.group(2)), e)
        for bn, (a, ln) in sorted(heads.items(), key=lambda x: x[1][0]): print("0x%x %s %s" % (a, ln, bn))
        if conflicts: print("CONFLICTS", conflicts)
        return
    p, jt = sys.argv[1], json.load(open(sys.argv[2]))
    va = int(jt["va"], 16); stub = int(jt["stub"], 16) if jt.get("stub") else None
    labels = [int(x, 16) for x in jt["labels"]]
    src, stats = rewrite(open(p).read(), va, stub, labels)
    open(p, "w").write(src)
    print(json.dumps(stats))


if __name__ == "__main__":
    main()
