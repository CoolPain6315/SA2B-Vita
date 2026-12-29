#!/usr/bin/env python3
"""Which translated functions must keep their arithmetic-flag write-back at `ret` (SA2V_RET_FLAGS=lazy, flags_local.py).

A function's flags at return are observable only by a caller that loads a flag byte straight from the CPU state
after the call (flags_local.py could not localise that flag: hand-written CRT assembly such as 0x8290BD, which tests
the ZF that CALL 0x82C288 returns). Localised callers keep a function-local copy that is never reloaded after a call.

Usage: ret_flags_need.py ARCHIVE OUTDIR          (ARCHIVE: the linked Vita archive, build/link-vita-min/libsa2v_lifted.a)
Writes OUTDIR/need.txt (guest VAs, hex, one per line: the direct callees of every post-call reader),
OUTDIR/readers.txt (the post-call readers), OUTDIR/readers_indirect.txt (readers that also call indirectly:
their indirect targets are not in need.txt; review them) and OUTDIR/extract.txt (the objdump lines it used; reused
when it is newer than the archive).
A flag load counts as post-call when it comes after a call (bl/blx to anything but the pure rounding/soft-float
helpers) in the function's text, or lies inside a loop (a backward branch) that contains such a call. Entry loads
(flags_local's "the local copy starts from the state") come before every call and are not readers.
"""
import collections, os, re, subprocess, sys

OD = "/usr/local/vitasdk/bin/arm-vita-eabi-objdump"
NM = "/usr/local/vitasdk/bin/arm-vita-eabi-nm"
FLAG_LDRB = re.compile(r"ldrb[^\[]*\[(?:r\d+|sl|fp|ip|lr), #(?:2065|2067|2069|2071|2073|2077)\]")
PURE = re.compile(r"^(__sa2v_round24_wide|__aeabi_|sa2_df80_|sa2_x87_|__remill_read_memory_f80|sa2v_f80|__sa2v_)")
BR = re.compile(r"^\s+([0-9a-f]+):\s+(bl|blx|b|bne|beq|bhi|bls|bcc|bcs|bge|blt|bgt|ble|bmi|bpl|bvs|bvc|bx|cbz|cbnz)(?:\.w)?\s+(.*)$")


def extract(archive, out):
    if os.path.exists(out) and os.path.getmtime(out) > os.path.getmtime(archive):
        return
    p = subprocess.Popen([OD, "-dr", "--no-show-raw-insn", archive], stdout=subprocess.PIPE, text=True)
    with open(out, "w") as f:
        for line in p.stdout:
            if line.startswith("sub_") or re.match(r"^[0-9a-f]+ <", line) or "ldrb" in line and FLAG_LDRB.search(line) \
               or BR.match(line) or "R_ARM_CALL" in line or "R_ARM_JUMP24" in line:
                f.write(line)
    p.wait()


def post_call_readers(extract_path):
    """members (sub_X) with a flag load after a call or in a loop with a call; per clone"""
    readers = set(); member = None; clone = None
    items = []   # per clone: list of (addr, kind, target)

    def flush():
        if not clone or not items: return
        calls = [a for a, k, t in items if k == "call"]
        loads = [a for a, k, t in items if k == "load"]
        if not calls or not loads: return
        loops = [(t, a) for a, k, t in items if k == "br" and t is not None and t < a]
        first_call = min(calls)
        for la in loads:
            if la > first_call: readers.add(member); return
            for lo, hi in loops:
                if lo <= la <= hi and any(lo <= c <= hi for c in calls): readers.add(member); return

    pending_call = None
    for line in open(extract_path):
        m = re.match(r"^(sub_[0-9a-f]+)\.o:", line)
        if m: flush(); items = []; member = m.group(1); clone = None; continue
        m = re.match(r"^[0-9a-f]+ <([^>]+)>:", line)
        if m: flush(); items = []; clone = m.group(1); continue
        if clone is None: continue
        r = re.search(r"R_ARM_(?:CALL|JUMP24)\s+(\S+)", line)
        if r and pending_call is not None:
            if not PURE.match(r.group(1)): items.append((pending_call, "call", r.group(1)))
            pending_call = None; continue
        b = BR.match(line)
        if b:
            addr = int(b.group(1), 16); op, arg = b.group(2), b.group(3)
            if op in ("bl", "blx"):
                if op == "blx" or "<" not in arg: items.append((addr, "call", "indirect")); pending_call = None
                else: pending_call = addr   # the target comes with the relocation line that follows
            else:
                tm = re.match(r"([0-9a-f]+) <", arg) or re.match(r"(?:r\d+, )?([0-9a-f]+) <", arg)
                items.append((addr, "br", int(tm.group(1), 16) if tm else None))
            continue
        if FLAG_LDRB.search(line):
            am = re.match(r"^\s+([0-9a-f]+):", line)
            if am: items.append((int(am.group(1), 16), "load", None))
    flush()
    return readers


def main():
    archive, outdir = sys.argv[1], sys.argv[2]
    os.makedirs(outdir, exist_ok=True)
    ex = os.path.join(outdir, "extract.txt"); extract(archive, ex)
    readers = post_call_readers(ex)
    callees = collections.defaultdict(set); indirect = set()
    nm = subprocess.run([NM, "-A", archive], capture_output=True, text=True).stdout
    for line in nm.split("\n"):
        m = re.match(r"^[^:]+:(sub_[0-9a-f]+)\.o:\s+U (\S+)", line)
        if not m: continue
        f, u = m.group(1), m.group(2)
        if re.match(r"sub_[0-9a-f]+$", u): callees[f].add(u)
        elif u == "__remill_function_call": indirect.add(f)
    need = set()
    for r in readers: need |= callees[r]
    r_ind = sorted(readers & indirect)
    open(os.path.join(outdir, "need.txt"), "w").write("".join(x[4:] + "\n" for x in sorted(need)))
    open(os.path.join(outdir, "readers.txt"), "w").write("".join(x[4:] + "\n" for x in sorted(readers)))
    open(os.path.join(outdir, "readers_indirect.txt"), "w").write("".join(x[4:] + "\n" for x in r_ind))
    print(f"post-call readers {len(readers)}, need (their direct callees) {len(need)}, readers with indirect calls {len(r_ind)}")


if __name__ == "__main__":
    main()
