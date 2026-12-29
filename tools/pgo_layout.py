#!/usr/bin/env python3
"""pgo_layout.py: hot-code placement (hfsort / C3 style) for the PGO eboots. Layout only: the same objects, only the order of input sections changes.

  tools/pgo_layout.py --map MAP --dump DIR --llvm-show SHOW.txt --tx-objs DIR --out script.ld [--cluster-max 8192] [--report]

Inputs (all from one `use` build linked with -ffunction-sections -fdump-ipa-cgraph -Wl,-Map):
  MAP        the linker map: gives every `.text.hot.*` input section of the GCC (ltrans) objects and the `.text.hot.` section of each translated member of
             libsa2v_hot.a, with sizes
  DIR        the *.cgraph dumps: GCC function entry counts ("count:N") and call-edge counts ("Called by: f/id (N (estimated locally),...)")
  SHOW.txt   `llvm-profdata show --all-functions --counts` of the host profile: translated function weights (max block count of sub_X*)
  TX-OBJS    the translated objects (boot_X.o): static call edges from their relocations, weight min(caller, callee)
Output: the toolchain's default linker script with the `.text.hot` line replaced by the ordered list (clusters by density, callees after the caller that
calls them most), followed by the generic `.text.hot` catch-all. Without --out only the report is printed.
Report: bytes of hot code that carry 50/90/99 % of the counted work, in the map's current order and in the new order."""
import argparse, collections, glob, os, re, subprocess, sys

LD = "/usr/local/vitasdk/bin/arm-vita-eabi-ld"
OBJDUMP = "/usr/local/vitasdk/bin/arm-vita-eabi-objdump"


def parse_map(path):
    global ADDR; ADDR = {}
    gcc, tr = {}, {}   # gcc: section -> size ; tr: member -> size (its .text.hot. section)
    intext, pend = False, None
    for l in open(path, errors="replace"):
        l = l.rstrip("\n")
        if re.match(r"^\.text\s", l): intext = True; continue
        if intext and re.match(r"^\.\w", l) and not l.startswith(".text"): intext = False
        if not intext: continue
        m = re.match(r"^ (\.text[.\w$-]*)\s*$", l)
        if m: pend = m.group(1); continue
        m = re.match(r"^ (\.text[.\w$-]*)\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S.*)$", l)
        if m: name, addr, size, f = m.group(1), int(m.group(2), 16), int(m.group(3), 16), m.group(4)
        else:
            m = re.match(r"^\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S.*)$", l)
            if m and pend: name, addr, size, f = pend, int(m.group(1), 16), int(m.group(2), 16), m.group(3)
            else: pend = None; continue
        pend = None
        if not name.startswith(".text.hot"): continue
        if "ltrans" in f and name != ".text.hot": gcc[name] = gcc.get(name, 0) + size; ADDR[("g", name)] = addr
        elif "libsa2v_hot.a(" in f and name == ".text.hot.":
            mm = re.search(r"\((sub_[0-9a-f]+\.o)\)", f).group(1); tr[mm] = size; ADDR[("t", mm)] = addr
    return gcc, tr


def parse_dumps(d):
    cnt, edges = {}, collections.defaultdict(int)
    for f in glob.glob(os.path.join(d, "*.cgraph")):
        cur = None; defn = False
        for l in open(f, errors="replace"):
            m = re.match(r"^(\S+)/\d+ \((\S+)\)", l)
            if m: cur = m.group(1); defn = False; continue
            if cur is None: continue
            if l.startswith("  Type: function definition"): defn = True
            m = re.match(r"^  Function flags:.*count:(\d+)", l)
            if m and defn and "in_other_partition" not in l: cnt[cur] = max(cnt.get(cur, 0), int(m.group(1)))
            if l.startswith("  Called by:"):
                for c, n in re.findall(r"(\S+)/\d+ \((\d+) \(", l): edges[(c, cur)] = max(edges[(c, cur)], int(n))
    return cnt, edges


def parse_llvm(path):
    w, cur = collections.Counter(), None
    for l in open(path):
        m = re.match(r"^  (\S.*):$", l)
        if m: cur = m.group(1); continue
        m = re.match(r"^    Block counts: \[(.*)\]", l)
        if m and cur:
            n = re.search(r"sub_([0-9a-f]+)", cur)
            if n:
                v = [int(x) for x in m.group(1).split(",") if x.strip()]
                w["sub_" + n.group(1) + ".o"] = max(w["sub_" + n.group(1) + ".o"], max(v) if v else 0)
    return w


def tx_edges(d, members):
    e = {}
    for m in members:
        f = os.path.join(d, "boot_" + m[4:-2] + ".o")
        if not os.path.exists(f): continue
        out = subprocess.run([OBJDUMP, "-r", f], capture_output=True, text=True).stdout
        for t in set(re.findall(r"R_ARM_\w+\s+(sub_[0-9a-f]+)\s*$", out, re.M)):
            e[(m, t + ".o")] = 1
    return e


def default_script():
    out = subprocess.run([LD, "--verbose"], capture_output=True, text=True).stdout
    return re.split(r"^=+\n", out, flags=re.M)[1]


def c3(nodes, edges, cmax):
    """nodes: id -> (size, weight); edges: (caller, callee) -> weight. Returns the ordered id list."""
    cl = {n: [n] for n in nodes}; of = {n: n for n in nodes}; sz = {n: nodes[n][0] for n in nodes}; wt = {n: nodes[n][1] for n in nodes}
    best = {}
    for (a, b), w in edges.items():
        if a == b or a not in nodes or b not in nodes or w <= 0: continue
        if b not in best or w > best[b][1]: best[b] = (a, w)
    for n in sorted(nodes, key=lambda x: -(nodes[x][1] / max(nodes[x][0], 1))):
        if n not in best: continue
        a = best[n][0]; ca, cn = of[a], of[n]
        if ca == cn or sz[ca] + sz[cn] > cmax: continue
        cl[ca] += cl[cn]; sz[ca] += sz[cn]; wt[ca] += wt[cn]
        for x in cl[cn]: of[x] = ca
        del cl[cn]
    order = sorted(cl, key=lambda c: -(wt[c] / max(sz[c], 1)))
    return [x for c in order for x in cl[c]]


def spans(order, nodes):
    tot = sum(nodes[n][1] for n in order) or 1; acc = 0; by = 0; res = {}
    for n in order:
        acc += nodes[n][1]; by += nodes[n][0]
        for p in (50, 90, 99):
            if p not in res and acc * 100 >= p * tot: res[p] = by
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--map", required=True); ap.add_argument("--dump", required=True); ap.add_argument("--llvm-show", required=True)
    ap.add_argument("--tx-objs", required=True); ap.add_argument("--out"); ap.add_argument("--cluster-max", type=int, default=8192)
    a = ap.parse_args()
    gcc, tr = parse_map(a.map); cnt, ge = parse_dumps(a.dump); lw = parse_llvm(a.llvm_show)
    nodes, edges, name_of = {}, {}, {}
    for sec, size in gcc.items():
        fn = sec[len(".text.hot."):]; nodes[("g", sec)] = (size, cnt.get(fn, 0) * size); name_of[fn] = ("g", sec)
    for m, size in tr.items():
        nodes[("t", m)] = (size, lw.get(m, 0) * size); name_of[m[:-2]] = ("t", m)
    for (c, d), w in ge.items():
        if c in name_of and d in name_of: edges[(name_of[c], name_of[d])] = w
    for (c, d), _ in tx_edges(a.tx_objs, list(tr)).items():
        if ("t", c) in nodes and ("t", d) in nodes:
            edges[(("t", c), ("t", d))] = min(lw.get(c, 0), lw.get(d, 0))
    # cross edges translated -> GCC are not known (natives are entered through the dispatch table), so the clusters are per world
    cur = sorted(nodes, key=lambda n: ADDR.get(n, 0))   # the current order = the addresses in the map
    new = c3(nodes, edges, a.cluster_max)
    ns = sum(s for s, w in nodes.values())
    print("hot input sections: %d GCC (%d B), %d translated (%d B), total %d B; %d edges; nodes with weight %d" % (
        len(gcc), sum(gcc.values()), len(tr), sum(tr.values()), ns, len(edges), sum(1 for s, w in nodes.values() if w)))
    for label, o in (("current (as linked)", cur), ("new (C3 clusters)", new)):
        r = spans(o, nodes); print("%-20s bytes carrying 50%% / 90%% / 99%% of the work: %d / %d / %d" % (label, r.get(50, 0), r.get(90, 0), r.get(99, 0)))
    if a.out:
        lines = []
        for n in new:
            lines.append("    *(%s)" % n[1] if n[0] == "g" else "    *libsa2v_hot.a:%s(.text.hot.)" % n[1])
        scr = default_script()
        pat = re.compile(r"^(\s*)\*\(\.text\.hot \.text\.hot\.\*\)", re.M)
        if not pat.search(scr): sys.exit("default script has no *(.text.hot .text.hot.*) line")
        scr = pat.sub(lambda m: "\n".join(lines) + "\n" + m.group(0), scr, count=1)
        open(a.out, "w").write(scr)
        print("wrote", a.out, "(%d ordered sections)" % len(lines))


def gcc_nodes_first(nodes):
    return sorted(nodes, key=lambda n: (0 if n[0] == "g" else 1))


if __name__ == "__main__":
    main()
