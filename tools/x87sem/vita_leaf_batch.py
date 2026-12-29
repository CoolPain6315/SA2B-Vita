#!/usr/bin/env python3
"""Speculative x87 leaf functions on the Vita (SAVP00009). Subcommands (all work in build/vita385):
  filter  : drop cases where the native reference or the host translation faulted -> FUNC.cases.bin / FUNC.ref.bin
  chunks N: list compiled functions (compile.txt 'ok') in chunks of N -> chunkK.txt
  cmp CHUNK VITA_DIR : cases.py cmp (filtered ref) of the Vita outputs; prints one line per function
"""
import struct, sys, os
sys.path.insert(0, os.path.join(os.path.dirname(__file__), "difftest"))
import cases
D = "build/x87sem/difftest"; V = "build/vita385"

def spans(path):
    b = open(path, "rb").read(); n = struct.unpack_from("<I", b, 8)[0]; p = 12; out = []
    for _ in range(n):
        s = p; p += 36; nb = struct.unpack_from("<I", b, p)[0]; p += 4
        for _ in range(nb):
            l = struct.unpack_from("<I", b, p + 4)[0]; p += 8 + l
        no = struct.unpack_from("<I", b, p)[0]; p += 4 + 8 * no
        out.append((s, p))
    return b, out

def filt(f):
    cb, sp = spans(f"{D}/{f}.cases.bin"); cs = cases.parse_cases(f"{D}/{f}.cases.bin")
    ref = cases.parse_results(f"{D}/{f}.ref.bin", cs); got = cases.parse_results(f"{D}/{f}.sa2v.got.bin", cs)
    rb = open(f"{D}/{f}.ref.bin", "rb").read(); rp = 4; rsp = []
    for _, _, outs in cs:
        e = rp + 4 + 32 + 108 + sum(l for _, l in outs); rsp.append((rp, e)); rp = e
    keep = [k for k in range(len(cs)) if ref[k][0] == 0 and got[k][0] == 0]
    open(f"{V}/{f}.cases.bin", "wb").write(cb[:8] + struct.pack("<I", len(keep)) + b"".join(cb[sp[k][0]:sp[k][1]] for k in keep))
    open(f"{V}/{f}.ref.bin", "wb").write(struct.pack("<I", len(keep)) + b"".join(rb[rsp[k][0]:rsp[k][1]] for k in keep))
    return len(cs), len(keep)

def okfuncs():
    ok = sorted(l.split()[0] for l in open(f"{V}/compile.txt") if l.split()[1] == "ok")
    kept = {l.split()[0]: int(l.split()[2]) for l in open(f"{V}/filter.txt") if l.startswith("leaf_")}
    return [f for f in ok if kept.get(f, 0) > 0]   # functions with no fault-free case have nothing to run

if __name__ == "__main__":
    op = sys.argv[1]
    if op == "filter":
        tot = kept = 0
        for f in okfuncs():
            a, k = filt(f); tot += a; kept += k
            print(f, a, k)
        print("total", tot, "kept", kept)
    elif op == "chunks":
        n = int(sys.argv[2]); fs = okfuncs()
        for i in range(0, len(fs), n):
            open(f"{V}/chunk{i // n}.txt", "w").write("\n".join(fs[i:i + n]) + "\n")
        print((len(fs) + n - 1) // n, "chunks")
    elif op == "cmp":
        for f in open(sys.argv[2]).read().split():
            g = f"{sys.argv[3]}/{f}.sa2v.vita.bin"
            if not os.path.exists(g): print(f, "NO OUTPUT"); continue
            try:
                import io, contextlib
                buf = io.StringIO()
                with contextlib.redirect_stdout(buf):
                    cases.cmp(f, f"{V}/{f}.cases.bin", f"{V}/{f}.ref.bin", g)
                print(f, "|", " ".join(l.strip() for l in buf.getvalue().split("\n")[1:] if l.strip() and "e.g." not in l))
            except Exception as e:
                print(f, "ERR", e)

def parse_diffs(lines):
    """{(cw, field)} excluding NaN-payload-only lines, from cmp output lines '  cw=0x007f eax: 3 cases differ'."""
    import re
    return set(re.findall(r"(cw=0x[0-9a-f]+) (\w+):", " ".join(lines))) - {(c, "nanbits") for c, _ in re.findall(r"(cw=0x[0-9a-f]+) (\w+):", " ".join(lines))}

def classify(cmp_files, host_dir):
    import re
    res = {}
    for cf in cmp_files:
        for l in open(cf):
            f, sep, rest = l.partition(" | ")
            if not f.startswith("leaf_") or not sep: continue
            vita = {(c, k) for c, k in re.findall(r"(cw=0x[0-9a-f]+) (\w+):", rest) if k != "nanbits"}
            hl = [x for x in open(f"{host_dir}/{f}.log") if x.startswith("  cw=")]
            host = {(c, k) for c, k in re.findall(r"(cw=0x[0-9a-f]+) (\w+):", " ".join(hl)) if k != "nanbits"}
            res[f] = (host, vita)
    return res

if __name__ == "__main__" and sys.argv[1] == "classify":
    r = classify(sys.argv[3:], sys.argv[2])
    same = [f for f, (h, v) in r.items() if h == v]
    print(len(r), "functions;", len(same), "same non-NaN difference set as the host plain run")
    for f, (h, v) in sorted(r.items()):
        if h != v:
            print(f, "host-only", sorted(h - v), "vita-only", sorted(v - h))
