#!/usr/bin/env python3
"""Link-time side of in-function jump-table dispatch (tools/x87sem/jt_dispatch.py).

A function lifted with its jump-table labels inside (lift.sh LIFT_JT; sidecar build/x87sem/lift/boot_P.jt.json)
can be entered at any of its labels: its entry switches on the address it is called with. So the glue's table maps
each label to the owner (`{0xLABEL, sub_P}`) and the labels need no translated function of their own.

  jt_link.py table OUTDIR host|vita       rewrite OUTDIR/table.c (from link_table.py): add or redirect label entries
                                          to the owners present in the table (run after link_table.py)
  jt_link.py seed IN OUT host|vita        add the owner of every label in a seed list (SA2V_TABLE_SEED)
Only owners whose object for that target was built after their stub lift count (an object from before the re-lift
has no label entry switch). Each label keeps its own object if it has one: the static archive then leaves it out,
because nothing references it any more.
"""
import glob, json, os, re, sys


def natives():
    """guest functions replaced by native C (runtime/native): they have no label entry switch"""
    out = set()
    for f in glob.glob("runtime/native/*.c"):
        out |= {int(x, 16) for x in re.findall(r"\bvoid \*sub_([0-9a-f]+)\(", open(f).read())}
    return out


LIFT = "build/x87sem/lift"
OBJ = {"host": LIFT + "/boot_%x.sa2v.host.o", "vita": os.environ.get("SA2V_OBJ_DIR", "build/sa2v-vita/obj") + "/sub_%x.o"}


def owners(target, lift=LIFT):
    """label VA -> owner VA, for every owner lifted with its labels whose object for TARGET is current (not for owners
    replaced by native code)"""
    m = {}; nat = natives()
    for f in glob.glob(os.path.join(lift, "boot_*.jt.json")):
        j = json.load(open(f)); p = int(j["va"], 16)
        if p in nat: continue
        o = OBJ[target] % p
        if not os.path.exists(o) or os.path.getmtime(o) < os.path.getmtime(f): continue
        for l in j["labels"]: m.setdefault(int(l, 16), p)
    return m


def table(out, target):
    path = os.path.join(out, "table.c"); src = open(path).read()
    own = owners(target)
    ent = re.compile(r"^  \{0x([0-9a-f]+), (sub_[0-9a-f]+)\},$", re.M)
    rows = {int(a, 16): f for a, f in ent.findall(src)}
    present = {int(f[4:], 16) for f in rows.values()}
    n_add = n_redir = 0
    for l, p in own.items():
        if p not in present: continue                # owner not linked (a reached-set build): leave the label alone
        if rows.get(l) == "sub_%x" % p: continue
        if l in rows: n_redir += 1
        else: n_add += 1
        rows[l] = "sub_%x" % p
    body = "".join("  {0x%x, %s},\n" % (a, rows[a]) for a in sorted(rows))
    start = src.index("const sa2v_glue_fn sa2v_glue_table[] = {\n") + len("const sa2v_glue_fn sa2v_glue_table[] = {\n")
    end = src.index("};\n", start)
    src = src[:start] + body + src[end:]
    open(path, "w").write(src)
    print("jt_link: %d labels redirected to their owner, %d added" % (n_redir, n_add))


def seed(inp, outp, target):
    own = owners(target)
    out = set(); n = 0
    for x in open(inp).read().split():
        v = int(x, 16); out.add(v)
        if v in own: out.add(own[v]); n += 1
    open(outp, "w").write("\n".join("0x%x" % v for v in sorted(out)) + "\n")
    print("jt_link: %d seed labels covered by their owner" % n)


if __name__ == "__main__":
    a = sys.argv[1:]
    if a[0] == "table": table(a[1], a[2])
    elif a[0] == "seed": seed(a[1], a[2], a[3])
    else: raise SystemExit(__doc__)
