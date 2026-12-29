#!/usr/bin/env python3
"""x87 register slot layout "fx" (FPU audit item 1, opt-in: SA2V_X87_LAYOUT=fx in tools/x87sem/pipeline_batch.py and
pipeline.sh; default off, output unchanged).

Remill's State keeps the eight x87 registers as `[8 x { [6 x i8], %struct.float80_t }]` at 2480 (16-byte slots, the
80-bit value LAST). In the double mode (research/OpenSA2/tools/s8/f80_double.py) the register is the 8-byte double in
the float80's first bytes, so it sits at 2486 + 16 k: 6 mod 8. The loads and stores carry `align 2`, and the Vita
backend emits vld1.16 / vst1.16 plus an address add per access (PERFORMANCE.md census: 23,621 in the hot 987).

This pass swaps the two fields of the slot type to `{ %struct.float80_t, [6 x i8] }` (the FXSAVE order): the value at
2480 + 16 k, its two high bytes at +8, the padding at +10..15. Slot size, State size and every other field stay. Every
GEP whose index path goes through the slot type has its field index swapped (0 <-> 1), so all typed accesses move
together; relative arithmetic inside the float80 (the pass's `-8` from the high piece) and between slots (stride 16,
`(ref - &st[0].val) / 16`) is unchanged. Loads and stores of 4 or more bytes at the value's offset 0 get `align 4`
(the State is 16-byte aligned: every runtime state is `aligned(16)`, and the lifted IR already says `align 16` for the
control word at 2768), so clang emits vldr / vstr with an immediate offset.

Consumers of the new offsets: runtime C via VITA_ST0 / HOST_ST0 = 2480 (tools/x87sem/x87fx/offsets_*.h), flags_local.py
(pad-store drop), top0_version.py / spec_lint.py (ST0_OFF). Run after f80_double_sa2v.py (whose slot recogniser expects
Remill's field order) and before vita_ir_cleanup.py.

Usage: x87_layout.py IN.ll OUT.ll [--stats FILE.json]
Refuses (exit 3) a module where a GEP reaches the slot type through a run-time struct index or an i8 GEP is based on
a pointer to an x87 slot's start (the padding would move under it)."""
import json, re, sys

NAME = r"%[-a-zA-Z$._0-9\"]+"
RE_TYPEDEF = re.compile(r"^(%[-a-zA-Z$._0-9]+) = type (.*)$")
RE_GEP = re.compile(rf"^(\s+({NAME}) = getelementptr (?:inbounds |nuw |nusw |inrange\(\S+\) )*)([^,]+), ptr ({NAME})((?:, i\d+ (?:-?\d+|{NAME}))*)(\s*(?:,\s*!.*)?)$")
RE_ACC = re.compile(rf"^(\s+(?:{NAME} = load (?:volatile )?(\S+), ptr ({NAME})|store (?:volatile )?(\S+) [^,]+, ptr ({NAME})), align )(\d+)(.*)$")
RE_MEMI = re.compile(r"call void @llvm\.mem(?:cpy|move|set)\.")
RE_PARG = re.compile(rf"(ptr (?:noundef )?(?:nonnull )?align )(\d+)( (?:noundef )?(?:nonnull )?(?:dereferenceable\(\d+\) )?)({NAME})(?=[,)])")
STATE_TYS = ("%struct.State", "%struct.X86State")
SIZE = {"double": 8, "i64": 8, "i32": 4, "float": 4, "i80": 10, "x86_fp80": 10, "<2 x i32>": 8, "<2 x float>": 8}


def split_fields(body):
    """`{ a, b, [8 x c] }` -> ['a', 'b', '[8 x c]'] (top level only)"""
    body = body.strip()
    if body.startswith("<{"): body = body[2:-2]
    elif body.startswith("{"): body = body[1:-1]
    out, depth, cur = [], 0, ""
    for ch in body:
        if ch in "{[<(": depth += 1
        elif ch in "}]>)": depth -= 1
        if ch == "," and depth == 0: out.append(cur.strip()); cur = ""
        else: cur += ch
    if cur.strip(): out.append(cur.strip())
    return out


class Refused(Exception): pass


def rewrite(text):
    lines = text.split("\n")
    types = {}
    for l in lines:
        m = RE_TYPEDEF.match(l)
        if m and m.group(2).lstrip().startswith(("{", "<{")): types[m.group(1)] = split_fields(m.group(2))
    st = types.get("%struct.X87Stack")
    if not st:
        return text, {"slot_type": None}
    am = re.fullmatch(r"\[8 x (%[-a-zA-Z$._0-9]+)\]", st[0])
    E = am.group(1)
    if types.get(E) != ["[6 x i8]", "%struct.float80_t"]:
        raise Refused(f"unexpected x87 slot type {E} = {types.get(E)}")
    stats = {"slot_type": E, "geps": 0, "align": 0, "slot_ptrs": 0}

    def child(ty, idx):
        """the type an index selects inside ty (idx: int or None for a run-time value)"""
        if ty.startswith("["):
            return re.fullmatch(r"\[\d+ x (.*)\]", ty).group(1)
        f = types.get(ty)
        if f is None: return None
        if idx is None: raise Refused(f"run-time struct index into {ty}")
        return f[idx]

    out = []
    region = set()   # pointers to a slot's start (before the field index) or to the slot array
    slot = {}   # pointer name -> byte offset inside the float80 value of an x87 slot (function-local names, reset per define)
    for l in lines:
        if l.startswith("define "): slot = {}; region = set()
        elif region and any(re.search(re.escape(r) + r"(?=[,)\s]|$)", l) for r in region) and not RE_GEP.match(l):
            raise Refused(f"an x87 slot-start / slot-array pointer used outside a GEP: {l.strip()[:160]}")
        m = RE_TYPEDEF.match(l)
        if m and m.group(1) == E:
            out.append(f"{E} = type {{ %struct.float80_t, [6 x i8] }}"); continue
        g = RE_GEP.match(l)
        if g:
            pre, res, ty, base, idxs, tail = g.group(1), g.group(2), g.group(3).strip(), g.group(4), g.group(5), g.group(6)
            toks = [t.strip() for t in idxs.split(",")[1:]] if idxs else []
            vals = [int(t.split()[1]) if re.fullmatch(r"-?\d+", t.split()[1]) else None for t in toks]
            cur, touched, path_off = ty, False, None
            newtoks = list(toks)
            for i in range(1, len(toks)):
                if cur is None: break
                if cur == E:
                    if vals[i] not in (0, 1): raise Refused(f"slot field index {toks[i]}: {l.strip()[:160]}")
                    nf = 1 - vals[i]
                    newtoks[i] = f"{toks[i].split()[0]} {nf}"
                    touched = True
                    path_off = 0 if vals[i] == 1 else None   # the value (old field 1) / the padding
                    cur = child(cur, vals[i])
                    continue
                if path_off is not None:   # inside the float80: { [10 x i8] } then byte index
                    if cur == "%struct.float80_t" and vals[i] == 0: cur = "[10 x i8]"; continue
                    if cur == "[10 x i8]" and vals[i] is not None: path_off += vals[i]; cur = "i8"; continue
                    path_off = None
                cur = child(cur, vals[i])
            typed = ty in STATE_TYS + ("%struct.X87Stack", f"[8 x {E}]", E)
            if base in region and not typed:   # e.g. an i8 GEP from &state.st.elems[i]: the padding would move under it
                raise Refused(f"an untyped GEP from a pointer to an x87 slot's start or the slot array: {l.strip()[:160]}")
            if typed and cur in ("%struct.X87Stack", f"[8 x {E}]", E):
                region.add(res)   # only typed GEPs may follow (checked above and for every other use)
            if base == "%state" and ty == "i8" and len(vals) == 1 and vals[0] is not None and 2480 <= vals[0] < 2608:
                raise Refused(f"a constant byte offset into the x87 slots: {l.strip()[:160]}")
            if touched:
                stats["geps"] += 1
                l = f"{pre}{ty}, ptr {base}" + "".join(", " + t for t in newtoks) + tail
                if path_off is not None: slot[res] = path_off
            elif base in slot:
                off = slot[base]
                if ty in ("%struct.float80_t", "[10 x i8]") and len(vals) == 3 and vals[:2] == [0, 0]: slot[res] = off + vals[2]
                elif ty == "[10 x i8]" and len(vals) == 2 and vals[0] == 0: slot[res] = off + vals[1]
                elif ty == "i8" and len(vals) == 1 and vals[0] is not None:
                    if off + vals[0] < 0 or off + vals[0] >= 10:
                        raise Refused(f"i8 GEP leaves the slot value ({off} + {vals[0]}): {l.strip()[:160]}")
                    slot[res] = off + vals[0]
                elif all(v == 0 for v in vals): slot[res] = off
                elif ty == "i8" and len(vals) == 1:
                    raise Refused(f"run-time i8 offset from an x87 slot pointer: {l.strip()[:160]}")
            out.append(l); continue
        if RE_MEMI.search(l) and slot:   # memcpy/memmove/memset of a slot value: its pointer argument's alignment too
            def raise_arg(m):
                if m.group(4) in slot and slot[m.group(4)] == 0 and int(m.group(2)) < 4:
                    stats["align"] += 1
                    return f"{m.group(1)}4{m.group(3)}{m.group(4)}"
                return m.group(0)
            l = RE_PARG.sub(raise_arg, l)
        a = RE_ACC.match(l)
        if a:
            aty, ptr = (a.group(2), a.group(3)) if a.group(2) else (a.group(4), a.group(5))
            if ptr in slot and slot[ptr] == 0 and SIZE.get(aty, 0) >= 4 and int(a.group(6)) < 4:
                l = f"{a.group(1)}4{a.group(7)}"; stats["align"] += 1
        out.append(l)
    stats["slot_ptrs"] = sum(1 for _ in slot)
    return "\n".join(out), stats


def main(argv):
    if len(argv) < 2: sys.exit(__doc__)
    try:
        res, stats = rewrite(open(argv[0]).read())
    except Refused as e:
        print(f"x87_layout: REFUSED {argv[0]}: {e}", file=sys.stderr); sys.exit(3)
    open(argv[1], "w").write(res)
    if "--stats" in argv: json.dump(stats, open(argv[argv.index("--stats") + 1], "w"))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
