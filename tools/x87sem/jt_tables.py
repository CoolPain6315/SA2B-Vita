#!/usr/bin/env python3
"""Switch jump tables of the guest functions, found by recursive descent over the x86 code (objdump), so a function
can be lifted together with its jump-table labels (tools/x87sem/lift.sh LIFT_LABELS, tools/x87sem/jt_dispatch.py)
instead of translating every label as a separate "function" that duplicates the code from the label onwards.

For an entry E it follows the code Remill's trace lifter decodes from E (fall-through, conditional and direct jumps;
calls fall through) and, at each `jmp *TABLE(,%reg,4)`, reads the table: the entry count comes from the bounds
check before it (`cmp $N,%reg; ja`), through a byte index table when there is one (`mov IDX(%reg),%cl`), else from
the run of relocated dwords at TABLE. Table targets join the walk, so nested switches inside cases are found too.

Usage:
  jt_tables.py EXE 0xVA [...]            print the closure summary of each entry
  jt_tables.py EXE --all LIST OUT.json   every entry in LIST (one VA per line): {entry: {labels, tables, end, ...}}
  jt_tables.py EXE --plan ENTRIES MAP OUT.json   table owners for lifting (build/x87sem/jt/tables.json):
                                         {owner: {labels, start, end, stub, insns, tables}}
The linear disassembly is cached in build/x87sem/jt/dis.txt (objdump -d, ~30 s once)."""
import json, os, re, struct, subprocess, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "../.."))
CACHE = os.path.join(ROOT, "build/x87sem/jt")
LINE = re.compile(r"^\s+([0-9a-f]+):\s+(\S+)(?:\s+(.*?))?\s*(?:#.*)?$")


class Image:
    def __init__(self, path):
        self.path = path
        b = self.b = open(path, "rb").read()
        lf = struct.unpack_from("<I", b, 0x3C)[0]
        nsec = struct.unpack_from("<H", b, lf + 6)[0]
        osz = struct.unpack_from("<H", b, lf + 20)[0]
        self.base = struct.unpack_from("<I", b, lf + 52)[0]
        self.secs = []
        for i in range(nsec):
            o = lf + 24 + osz + 40 * i
            vs, va, raw, ptr = struct.unpack_from("<IIII", b, o + 8)
            ch = struct.unpack_from("<I", b, o + 36)[0]
            self.secs.append((self.base + va, vs, raw, ptr, ch))
        self.relocs = set()            # VAs of dwords the loader relocates (absolute pointers)
        rva, size = struct.unpack_from("<II", b, lf + 24 + 96 + 5 * 8)
        r = self.off(self.base + rva); end = r + size
        while r < end:
            page, blk = struct.unpack_from("<II", b, r)
            if blk < 8: break
            for k in range((blk - 8) // 2):
                e = struct.unpack_from("<H", b, r + 8 + 2 * k)[0]
                if e >> 12 == 3: self.relocs.add(self.base + page + (e & 0xFFF))
            r += blk

    def off(self, va):
        for sva, vs, raw, ptr, ch in self.secs:
            if sva <= va < sva + raw: return ptr + va - sva
        return None

    def is_code(self, va):
        return any(sva <= va < sva + raw and ch & 0x20000000 for sva, vs, raw, ptr, ch in self.secs)

    def u32(self, va):
        o = self.off(va); return None if o is None else struct.unpack_from("<I", self.b, o)[0]

    def u8(self, va):
        o = self.off(va); return None if o is None else self.b[o]


def parse(text):
    """objdump -d --no-show-raw-insn lines -> {addr: (len, mnemonic, operands)} (the last line has no length)."""
    rows = []
    for line in text.splitlines():
        m = LINE.match(line)
        if m: rows.append((int(m.group(1), 16), m.group(2), (m.group(3) or "").strip()))
    out = {}
    for (a, mn, op), (n, _, _) in zip(rows, rows[1:]):
        if n > a: out[a] = (n - a, mn, op)
    return out


class Disasm:
    def __init__(self, img):
        self.img = img
        os.makedirs(CACHE, exist_ok=True)
        p = os.path.join(CACHE, "dis.txt")
        if not os.path.exists(p):
            with open(p + ".tmp", "w") as f:
                subprocess.run(["objdump", "-d", "--no-show-raw-insn", img.path], stdout=f, check=True)
            os.replace(p + ".tmp", p)
        self.ins = parse(open(p).read())
        self.extra = 0

    def at(self, a):
        """the instruction at a; the linear sweep can be out of step after data in code: decode from a then"""
        if a in self.ins: return self.ins[a]
        if not self.img.is_code(a): return None
        r = subprocess.run(["objdump", "-d", "--no-show-raw-insn", "--start-address=0x%x" % a,
                            "--stop-address=0x%x" % (a + 0x80), self.img.path], capture_output=True, text=True)
        self.extra += 1
        got = parse(r.stdout)
        for k, v in got.items():
            self.ins.setdefault(k, v)
        # instructions decoded from a take precedence over the linear sweep's (out of step) view of the same bytes
        x = a
        while x in got:
            self.ins[x] = got[x]; x += got[x][0]
        return self.ins.get(a)


JUNK = ("hlt", "ud2", "(bad)", "into", "iretl", "lret", "lretl", "arpl", "bound", "les", "lds")
TARGET = re.compile(r"^0x([0-9a-f]+)\b")
TABLE = re.compile(r"^\*0x([0-9a-f]+)\(,%(e[a-z]{2}),4\)$")
REG8 = {"eax": ("al", "eax"), "ebx": ("bl", "ebx"), "ecx": ("cl", "ecx"), "edx": ("dl", "edx")}


def prev_insns(dis, a, n):
    """up to n instructions before a, by the linear sweep (stops at a gap)"""
    out = []
    keys = dis.ins
    x = a
    for _ in range(n):
        for back in range(1, 16):
            v = keys.get(x - back)
            if v and v[0] == back:
                x -= back; out.append((x,) + v); break
        else:
            break
    return out


def table_targets(img, dis, jaddr, tab, reg):
    """targets of the table jump at jaddr: (list of targets, how the count was found)"""
    count = None; how = "relocs"; idx = None; bound = None
    names = set(REG8.get(reg, (reg,)))
    for x, ln, mn, op in prev_insns(dis, jaddr, 10):
        if mn in ("jmp", "jmpl", "retl", "calll"): break   # left the straight-line block
        m = re.match(r"^0x([0-9a-f]+)\(%(e[a-z]{2})\), %(\w+)$", op)
        if idx is None and mn in ("movb", "movzbl", "movsbl") and m and m.group(3) in names \
                and img.off(int(m.group(1), 16)) is not None:   # an absolute index table, not a struct field
            idx = int(m.group(1), 16); names = set(REG8.get(m.group(2), (m.group(2),))); continue
        m = re.match(r"^\$(0x[0-9a-f]+|\d+), %(\w+)$", op)
        mr = re.match(r"^%(\w+), %(\w+)$", op)
        if mn in ("cmpl", "cmpb", "cmpw") and mr and mr.group(2) in names and bound is None:
            bound = mr.group(1); continue      # cmp %r2,%idx: the bound was loaded into r2 before (mov $N,%r2)
        if not m or not ((bound is not None and mn == "movl" and m.group(2) == bound) or
                         (bound is None and mn in ("cmpl", "cmpb", "cmpw") and m.group(2) in names)):
            continue
        if True:
            n = int(m.group(1), 0) + 1
            if idx is not None:
                bs = [img.u8(idx + i) for i in range(n)]
                if None in bs: break
                count = max(bs) + 1; how = "index-table"
            else:
                count = n; how = "cmp"
            break
    out = []
    i = 0
    while True:
        if count is not None and i >= count: break
        if count is None and (i >= 1024 or tab + 4 * i not in img.relocs): break
        v = img.u32(tab + 4 * i)
        if v is None or not img.is_code(v): break
        out.append(v); i += 1
    return out, how, idx


def closure(img, dis, entry, follow_tables=True, lo=0, hi=1 << 32, owned=None):
    """follow_tables: also walk table targets (only of tables whose jump address is in owned, when given);
    lo/hi: do not follow direct branches outside [lo, hi) (Remill sees only its byte window)"""
    seen = set(); todo = [entry]; tables = []; labels = []; unknown = []; end = entry; calls = set()
    while todo:
        a = todo.pop()
        while a not in seen:
            insn = dis.at(a)
            if insn is None: unknown.append(("undecodable", a)); break
            ln, mn, op = insn
            seen.add(a); end = max(end, a + ln)
            if mn in JUNK or mn.startswith(("ljmp", "lcall", "in", "out")) and mn not in ("incl", "incb", "incw", "int3"):
                unknown.append(("junk", a)); break   # not compiler output: the entry is data or mid-instruction
            if mn in ("retl", "retw", "int3"): break
            if mn in ("jmp", "jmpl"):
                m = TARGET.match(op)
                if m:
                    a = int(m.group(1), 16)
                    if lo <= a < hi: continue
                    break
                m = TABLE.match(op)
                if m:
                    tab = int(m.group(1), 16)
                    ts, how, idx = table_targets(img, dis, a, tab, m.group(2))
                    tables.append({"jump": a, "table": tab, "n": len(ts), "how": how, "index": idx})
                    if owned is not None and a not in owned: break
                    for t in ts:
                        if not lo <= t < hi: continue
                        if t not in labels: labels.append(t)
                        if follow_tables: todo.append(t)
                else:
                    unknown.append(("indirect", a))
                break
            if mn.startswith("call"):
                m = TARGET.match(op)
                if m: calls.add(int(m.group(1), 16))
            if mn.startswith("j") or mn.startswith("loop"):
                m = TARGET.match(op)
                if m and lo <= int(m.group(1), 16) < hi: todo.append(int(m.group(1), 16))
            a += ln
    return {"entry": entry, "labels": labels, "tables": tables, "insns": len(seen), "end": end,
            "unknown": unknown, "addrs": seen, "calls": calls}


def plan(img, dis, entries, mapped):
    """which lifted entry owns each jump table, its labels, window and stub address (for lift.sh LIFT_JT).
    Map functions claim tables first, then other entries by address; an entry that is itself a table label is
    never an owner (its code is lifted inside the owner)."""
    first = {}
    for e in entries:
        c = closure(img, dis, e, lo=e - 0x4000, hi=e + 0xB000)
        if c["tables"]: first[e] = c
    labels = {l for c in first.values() for l in c["labels"]}
    owner = {}; res = {}
    for e in sorted(first, key=lambda a: (a not in mapped, a)):
        if e in labels: continue
        c = first[e]
        if any(k == "junk" for k, _ in c["unknown"]): continue
        mine = {t["jump"] for t in c["tables"] if t["jump"] not in owner}
        if not mine: continue
        for t in mine: owner[t] = e
        if len(mine) != len(c["tables"]):
            c = closure(img, dis, e, lo=e - 0x4000, hi=e + 0xB000, owned=mine)
        ls = [l for l in c["labels"] if l != e]
        # the stub goes just after the code: never at an address the trace decodes or calls (Remill would lift that
        # callee as the stub function), and odd so that it is never a function start
        x = c["end"] | 1
        while x in c["addrs"] or x in c["calls"]: x += 2
        res["0x%x" % e] = {"labels": ["0x%x" % l for l in ls], "start": "0x%x" % min(c["addrs"]), "end": "0x%x" % c["end"],
                           "stub": "0x%x" % x, "insns": c["insns"],
                           "tables": [{"jump": "0x%x" % t["jump"], "table": "0x%x" % t["table"], "n": t["n"],
                                       "how": t["how"]} for t in c["tables"] if t["jump"] in mine]}
    return res


def main():
    a = sys.argv[1:]
    img = Image(a[0]); dis = Disasm(img)
    if a[1] == "--plan":   # --plan ENTRIES.txt MAP.txt OUT.json
        ents = sorted({int(x, 16) for x in open(a[2]).read().split()})
        mapped = {int(x, 16) for x in open(a[3]).read().split()}
        res = plan(img, dis, ents, mapped)
        json.dump(res, open(a[4], "w"), indent=0)
        print("owners %d, labels %d, insns %d" % (len(res), sum(len(r["labels"]) for r in res.values()),
                                                  sum(r["insns"] for r in res.values())))
        return
    if a[1] == "--all":
        res = {}
        for line in open(a[2]):
            if not line.strip(): continue
            e = int(line.split()[0], 16)
            c = closure(img, dis, e)
            if c["tables"]:
                res["0x%x" % e] = {"labels": ["0x%x" % x for x in c["labels"]], "insns": c["insns"],
                                   "end": "0x%x" % c["end"],
                                   "tables": [{k: (hex(v) if isinstance(v, int) and k != "n" else v)
                                               for k, v in t.items()} for t in c["tables"]],
                                   "unknown": [[k, hex(v)] for k, v in c["unknown"]]}
        json.dump(res, open(a[3], "w"), indent=0)
        print("entries with tables: %d, labels: %d, extra decodes: %d"
              % (len(res), len({l for r in res.values() for l in r["labels"]}), dis.extra))
        return
    for x in a[1:]:
        c = closure(img, dis, int(x, 16))
        print("0x%x: %d insns, end 0x%x, %d labels, unknown %s" % (c["entry"], c["insns"], c["end"], len(c["labels"]),
                                                                  [(k, hex(v)) for k, v in c["unknown"]]))
        for t in c["tables"]:
            print("  jump 0x%x table 0x%x n=%d (%s%s)" % (t["jump"], t["table"], t["n"], t["how"],
                                                         ", index 0x%x" % t["index"] if t["index"] else ""))


if __name__ == "__main__":
    main()
