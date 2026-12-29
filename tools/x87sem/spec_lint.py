#!/usr/bin/env python3
"""Check speculative clones after optimisation (tools/x87sem/top0_version.py, SA2V_SPEC=1).

A speculative clone's rollback (in its wrapper) restores only the CPU-state snapshot region [SNAP_OFF, SNAP_OFF + SNAP_LEN). A
clone that stores anywhere else in the state (vector registers, for example) could not be rolled back exactly,
so this lint fails the build for it. It reads the optimised IR (OUTBASE.TARGET.opt.ll) and follows the
getelementptr offsets from %state, which is how the lifted code addresses every state field.

It also reports, per speculative function, the byte ranges of the state the clone writes; with --ranges OUT.json
they are saved for top0_version.py, whose wrapper then snapshots only those bytes (a 768-byte copy per call cost
~1 µs on the Vita).

Usage: spec_lint.py OPT.ll [--ranges OUT.json]   (exit 1 and a list of offending functions/offsets on failure)
"""
import json
import re
import sys

SNAP_OFF, SNAP_LEN = 2048, 768   # keep equal to top0_version.py
ST_OFF, ST_LEN = 2486, 128       # the eight x87 register slots (16 bytes each)
if __import__("os").environ.get("SA2V_X87_LAYOUT", "") == "fx": ST_OFF = 2480   # tools/x87sem/x87_layout.py
SIZE = {"i8": 1, "i16": 2, "i32": 4, "i64": 8, "float": 4, "double": 8, "ptr": 4}


def store_size(ty):
    m = re.match(r"<(\d+) x (\w+)>", ty)
    if m:
        return int(m.group(1)) * SIZE.get(m.group(2), 16)
    return SIZE.get(ty, 16)    # unknown types: assume up to 16 bytes

src = open(sys.argv[1]).read()
bad = []
ranges = {}
funcs = {m.group(1): (m.group(2), m.group(3)) for m in
         re.finditer(r"^define [^\n]*@(sub_[0-9a-f]+(?:\.\w+)?)\(([^)]*)\)[^{]*\{\n(.*?)^\}", src, flags=re.M | re.S)}
spec = [n for n, (_, b) in funcs.items() if "." not in n and "@sa2v_spec_undo(" in b]
for base in spec:
    name = base + ".top0"
    if name not in funcs:
        bad.append(f"{base}: speculative wrapper but no separate {name} (inlined?)")
        continue
    params, body = funcs[name]
    written = set()
    state = re.search(r"ptr [^,%]*%([\w.]+)", params).group(1)
    off = {state: 0}
    for g in re.finditer(r"^\s*%([\w.]+) = getelementptr (?:inbounds )?(?:nuw )?i8, ptr %([\w.]+), i(?:32|64) (-?\d+)", body, flags=re.M):
        if g.group(2) in off:
            off[g.group(1)] = off[g.group(2)] + int(g.group(3))
    # x87 registers indexed at run time: state.st.elems[i] (struct path 0, 0, 7, 0, i), all inside the region
    for g in re.finditer(r"^\s*%([\w.]+) = getelementptr inbounds %struct\.State, ptr %([\w.]+), i(?:32|64) 0, i32 0, i32 7, i32 0, ",
                         body, flags=re.M):
        if g.group(2) == state:
            off[g.group(1)] = "st"
    # any other derivation of a state pointer (variable offsets) is reported as unknown
    for g in re.finditer(r"^\s*%([\w.]+) = getelementptr [^\n]*ptr %([\w.]+), [^\n]*$", body, flags=re.M):
        if g.group(2) in off and g.group(1) not in off:
            off[g.group(1)] = None
    for s in re.finditer(r"^\s*store (<[^>]*>|\S+) [^\n]*, ptr %([\w.]+)", body, flags=re.M):
        p = s.group(2)
        if p not in off:
            continue
        o = off[p]
        if o == "st":
            written.update(range(ST_OFF, ST_OFF + ST_LEN))
            continue
        n = store_size(s.group(1))
        if o is None or not (SNAP_OFF <= o and o + n <= SNAP_OFF + SNAP_LEN):
            bad.append(f"{name}: state store at offset {o} ({s.group(1)}) outside the snapshot region")
        else:
            written.update(range(o, o + n))
    # block copies/fills into the state (x87 slot exchanges are 10-byte memcpys): tracked like stores when the
    # destination and the length are known
    for c in re.finditer(r"call void @llvm\.mem(?:cpy|move|set)[^(]*\(ptr [^%]*%([\w.]+),[^\n]*?, i(?:32|64) (\d+), i1 ",
                         body):
        d = c.group(1)
        if d not in off:
            continue
        o, n = off[d], int(c.group(2))
        if o == "st":
            written.update(range(ST_OFF, ST_OFF + ST_LEN))
        elif o is None or not (SNAP_OFF <= o and o + n <= SNAP_OFF + SNAP_LEN):
            bad.append(f"{name}: block copy/fill into the state at offset {o} ({n} bytes) outside the snapshot region")
        else:
            written.update(range(o, o + n))
    for c in re.finditer(r"call void @llvm\.mem(?:cpy|move|set)[^(]*\(ptr [^%]*%([\w.]+),[^\n]*?, i(?:32|64) %", body):
        if c.group(1) in off:
            bad.append(f"{name}: variable-length block copy/fill into the state (not tracked)")
    rs, cur = [], None   # merge into ranges, joining gaps under 8 bytes (one copy beats several)
    for b in sorted(written):
        if cur and b <= cur[1] + 8:
            cur[1] = max(cur[1], b + 1)
        else:
            cur = [b, b + 1]; rs.append(cur)
    ranges[base] = [[a, e - a] for a, e in rs]
if "--check-ranges" in sys.argv:   # the rebuilt clones must write nothing outside the snapshot ranges given
    want = json.load(open(sys.argv[sys.argv.index("--check-ranges") + 1]))
    for k, v in ranges.items():
        cover = {b for a, n in want.get(k, []) for b in range(a, a + n)}
        got = {b for a, n in v for b in range(a, a + n)}
        if not got <= cover:
            bad.append(f"{k}: writes state bytes outside its snapshot ranges: {sorted(got - cover)[:8]}")
if "--ranges" in sys.argv:
    json.dump(ranges, open(sys.argv[sys.argv.index("--ranges") + 1], "w"))
print(f"spec_lint: {len(bad)} problem(s); written state bytes: " +
      ", ".join(f"{k} {sum(n for _, n in v)}" for k, v in ranges.items()))
for b in bad:
    print("  " + b)
sys.exit(1 if bad else 0)
