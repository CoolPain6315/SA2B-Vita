#!/usr/bin/env python3
"""Whole-program link helper: scan translated objects once (nm, in chunks), then write
  OUTDIR/objs.txt    the objects to link (one per line; objects defining an already-defined symbol are dropped)
  OUTDIR/table.c     sorted sa2v_glue_table[] + trapping stubs for every undefined sub_ callee
  OUTDIR/report.txt  duplicates, unreadable objects, counts
Usage: link_table.py NM OUTDIR OBJ...   (or OBJ list from @file)"""
import os, re, subprocess, sys

nm, out = sys.argv[1], sys.argv[2]
args = sys.argv[3:]
objs = []
for a in args:
    if a.startswith("@"): objs += [l.strip() for l in open(a[1:]) if l.strip()]
    else: objs.append(a)
objs = sorted(set(objs))

defs, undefs, bad, dups, keep = {}, set(), [], [], []
obj_undefs = {}   # object -> its undefined sub_ symbols (for the SA2V_TABLE_SEED closure)
SYM = re.compile(r"^(.*?):\s*([0-9a-fA-F]*)\s+([A-Za-z])\s+_?(\S+)$")
# nm results are cached per object (path, size, mtime) in OUTDIR/nm_cache.json: a relink after a few new objects then
# scans only those (the full scan of ~28k objects took ~70 s)
import json
cache_path = os.path.join(out, "nm_cache.json")
try: cache = json.load(open(cache_path))
except Exception: cache = {}
def key(o):
    st = os.stat(o); return f"{st.st_size}:{int(st.st_mtime)}"
per_all, todo = {}, []
for o in objs:
    c = cache.get(o)
    if c and c[0] == key(o): per_all[o] = [tuple(x) for x in c[1]]
    else: todo.append(o)
for i in range(0, len(todo), 400):
    chunk = todo[i:i + 400]
    # -A: each line is prefixed with the object path, so one nm call covers a whole chunk
    r = subprocess.run([nm, "-A", "-g"] + chunk, capture_output=True, text=True)
    per = {o: [] for o in chunk}
    for line in r.stdout.splitlines():
        m = SYM.match(line)
        if not m: continue
        path = m.group(1)
        if path.endswith("]"):   # archive member form: not expected
            continue
        if path in per: per[path].append((m.group(3), m.group(4)))
    for o in chunk:
        per_all[o] = per[o]; cache[o] = [key(o), per[o]]
if todo: json.dump(cache, open(cache_path, "w"))   # unchanged cache: skip the 3.4 s rewrite
for chunk in [objs]:
    per = per_all
    for o in chunk:
        syms = per[o]
        if not syms: bad.append(o); continue
        mine = [n for t, n in syms if t not in "Uu" and t != "w"]
        clash = [n for n in mine if n in defs]
        if clash:
            dups.append((o, clash, [defs[n] for n in clash])); continue
        for n in mine: defs[n] = o
        for t, n in syms:
            if t in "Uu": undefs.add(n)
        obj_undefs[o] = [n for t, n in syms if t in "Uu" and n.startswith("sub_")]
        keep.append(o)

# SA2V_TABLE_SEED=FILE (VAs, one per line): link only the functions a run reached indirectly plus everything they
# call directly (transitively), instead of all of them; the table lists exactly the linked functions. Anything else
# the game reaches traps by address ("no translated function there") and can be added to the seed.
seed_file = os.environ.get("SA2V_TABLE_SEED")
if seed_file:
    want = set()
    todo = ["sub_%x" % int(x, 16) for x in open(seed_file).read().split()]
    while todo:
        n = todo.pop()
        if n in want or n not in defs: continue
        want.add(n)
        todo += obj_undefs.get(defs[n], [])
    keep = sorted({defs[n] for n in want})
    ks = set(keep)   # built once: set(keep) inside the comprehension made this O(n^2) (17 s of a 22 s relink)
    defs = {n: o for n, o in defs.items() if o in ks}
    undefs = set()
    for o in keep: undefs |= set(obj_undefs.get(o, []))

subs = {}
for n in defs:
    m = re.fullmatch(r"sub_([0-9a-f]+)", n)
    if m: subs[int(m.group(1), 16)] = n
stubs = sorted(int(n[4:], 16) for n in undefs
               if re.fullmatch(r"sub_[0-9a-f]+", n) and n not in defs)

with open(os.path.join(out, "table.c"), "w") as f:
    f.write('#include "sa2v_glue.h"\nvoid sa2v_glue_fatal(const char *);\n')
    for va in sorted(subs): f.write("void *%s(void *, uint32_t, void *);\n" % subs[va])
    for va in stubs:
        f.write('void *sub_%x(void *s, uint32_t pc, void *m) { (void)s; (void)pc; '
                'sa2v_glue_fatal("call to 0x%x: no translated function there"); return m; }\n' % (va, va))
    f.write("const sa2v_glue_fn sa2v_glue_table[] = {\n")
    for va in sorted(subs): f.write("  {0x%x, %s},\n" % (va, subs[va]))
    f.write("};\nconst unsigned sa2v_glue_table_n = sizeof sa2v_glue_table / sizeof sa2v_glue_table[0];\n")
with open(os.path.join(out, "objs.txt"), "w") as f:
    f.write("\n".join(keep) + "\n")
other_undef = sorted(n for n in undefs if not n.startswith("sub_") and n not in defs)
with open(os.path.join(out, "report.txt"), "w") as f:
    f.write("objects scanned %d, linked %d, unreadable/empty %d, duplicate-definition objects dropped %d\n"
            % (len(objs), len(keep), len(bad), len(dups)))
    f.write("table entries %d, trapping stubs %d\n" % (len(subs), len(stubs)))
    for o in bad: f.write("UNREADABLE %s\n" % o)
    for o, c, w in dups: f.write("DUP %s redefines %s (first in %s)\n" % (o, ",".join(c[:3]), w[0]))
    f.write("non-sub undefined symbols: %s\n" % " ".join(other_undef))
print(open(os.path.join(out, "report.txt")).read().split("non-sub")[0], end="")
