#!/usr/bin/env python3
"""Offline half of the GXM backend's shader cache (runtime/gxm/README.md describes the whole scheme).

  python3 runtime/gxm/make_shader_cache.py OUTDIR TOKENFILE... [--wanted FILE] [--gen-flags "<sm3_to_cg flags>"]

TOKENFILE = a raw SM3 token stream named <hash12>.<vs|ps>.bin (hash12 = first 12 hex digits of SHA-256 over the shader tokens, version
token .. end token; this is exactly what the backend computes at CreateVertexShader/CreatePixelShader). Sources: tools/shaders/extract*.py,
or the backend's own dump directory <cache>/new/ (it writes every shader it has no cache entry for).
Writes into OUTDIR (copy the whole directory to ux0:data/sa2v/shaders/ on the Vita; the Vita compiles .cg -> .gxp on first use and caches it):
  <hash12>.<stage>.cg / .map   base program, all draw state dynamic. Loops: also <name>.u.cg/.u.map (fully unrolled fallback).
  <hash12>.<stage>.var         optional: one line per specialised variant "<variant name> <bits0> <bits1> ..." where bitsN = float32 bits
                               (hex) of the N-th selector lane listed by the base map's "K reg lane" lines.
  <variant name>.cg / .map     a variant (name = <hash12>.<stage>.k<N>): selector lanes replaced by literals, unread constants dropped.
--wanted FILE = the backend's <cache>/wanted_variants.txt (it logs every selector tuple it met that had no variant):
  "<hash12>.<stage> <bits0> <bits1> ..." Variants for new tuples are generated and added to the .var files.
Map lines:  C n | R d3d_first count array_first | S sampler_reg | I usage index name | D array_index x y z w | K reg lane
  Linked specialisation (G1/G6, docs/GFX_PERF_LOG.md; runtime config ps_ivar / vs_prune):
  VS:  O usage index lane reg rlane   output lane = constant register lane, the same for every vertex
       Q usage index                  an output the program writes
  PS:  P usage index                  an input the program reads
       J usage index lane             an input lane that only selects code paths (a variant folds it when the VS makes it a constant)
--wanted-ivar FILE = the backend's <cache>/wanted_ivariants.txt: "<hash12>.ps <K bits...> <J bits...>" (J bits ffffffff = not a
  draw constant, left dynamic). Generates <name>.jN.cg/.map (K and J lanes folded, dead code and unread inputs/samplers dropped) and
  <name>.ivar ("<variant> <bits...>"). A J value is only accepted if the variant's code is the same for value +- 1e-3 (the GPU
  interpolates the constant; the variant must not depend on its exact bits), else the tuple is skipped (printed).
--wanted-vskeep FILE = <cache>/wanted_vskeep.txt: "<vertex program name> <mask hex>" (mask bit i = TEXCOORDi, 8+i = COLORi,
  10 = FOG: the outputs the paired pixel program reads). Generates <program>.o<mask>.cg/.map: the same program without the other
  outputs (POSITION and PSIZE are always kept).
Exact-specialisation options (gpu-variants, docs/GPU_PIXEL_STUDY.md P1/P2; all default off, the default output is unchanged):
--var-fold     pixel-shader K variants are built like the linked ones (--fold --dce: a selection with a known condition becomes a
               copy of the operand it picks, dead code and unread inputs/samplers dropped) instead of literal substitution only.
--key-lanes F  extra K lanes per program, lines "<hash12>.<stage> c70.x c70.y ...": constant lanes that select nothing but are an
               identity at one value (c70 = the final colour multiplier, 1.0 on every recorded draw). They join the base map's K
               lines (sorted with the selectors), so every .var / .ivar key of that program includes them and a variant folds
               them; the base .cg is unchanged (same GXP). Keys of .var/.ivar rows written for the old map no longer parse
               (fewer numbers than lanes): regenerate both together and deploy them together.
--ident        variants get sm3_to_cg --ident-mul: multiplies by folded ones are dropped (x * 1.0 == x in IEEE float).
--tag T        new variants are named <name>.k<T><n> / <name>.j<T><n> (n counts the rows with that prefix), so a new set can never
               overwrite a variant file already on the card.
Needs build-time only; the output is game-derived (git-ignored build/ area), nothing here is shipped.
"""
import argparse, hashlib, json, os, shlex, struct, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools", "shaders"))
import sm3_to_cg as G

USAGE = {"position": 0, "blendweight": 1, "blendindices": 2, "normal": 3, "psize": 4, "texcoord": 5, "tangent": 6, "binormal": 7, "color": 10}

def f32(bits): return struct.unpack("<f", struct.pack("<I", bits))[0]
def bits(f): return struct.unpack("<I", struct.pack("<f", f))[0]

def map_text(meta, stage):
    m = ["C %d" % meta["const_count"]]
    for r in meta["ranges"]: m.append("R %d %d %d" % (r["d3d_first"], r["count"], r["array_first"]))
    for s in meta["samplers"]: m.append("S %s" % s["reg"][1:])
    if stage == "vs":
        for x in meta["inputs"]: m.append("I %d %d %s" % (USAGE[x["usage"]], x["index"], x["name"]))
    for k, v in meta["host_defaults"].items(): m.append("D %d %s" % (meta["map"][k], " ".join(repr(float(a)) for a in v)))
    m.append("L 1")
    if stage == "vs":
        for o in meta.get("outputs", []):
            if not o.get("pruned") and USAGE[o["usage"]] != 0: m.append("Q %d %d" % (USAGE[o["usage"]], o["index"]))
        for u, ix, lane, reg, rl in meta.get("const_outputs", []): m.append("O %d %d %d %d %d" % (u, ix, lane, reg, rl))
    else:
        rd = set(meta.get("inputs_read", []))
        for x in meta["inputs"]:
            if x["semantic"] in rd: m.append("P %d %d" % (USAGE[x["usage"]], x["index"]))
        for u, ix, lane in meta.get("input_selectors", []): m.append("J %d %d %d" % (u, ix, lane))
    return m

DYN = 0xFFFFFFFF          # J value bits: not a draw constant (left dynamic)
def mask_semantics(mask):
    out = {"PSIZE"}
    for i in range(8):
        if mask >> i & 1: out.add("TEXCOORD%d" % i)
    for i in range(2):
        if mask >> (8 + i) & 1: out.add("COLOR%d" % i)
    if mask >> 10 & 1: out.add("FOG")
    return out

def linked_ps_variant(blob, name, flags, ksel, kvals, jsel, jbits):
    """Pixel-shader variant with K lanes (constant registers) and J lanes (inputs the vertex shader makes draw constants) folded,
    then dead code, unread inputs and samplers dropped. Returns (cg, meta). Raises ValueError if a J value is not robust (the code
    differs for value +- 1e-3: the interpolated constant would not select the same paths)."""
    def gen(jv):
        opt = G.parse_opts(flags + ["--fold", "--dce", "x.bin"])
        opt.spec = {tuple(k): v for k, v in zip(ksel, kvals)}
        p = G.I.decode(blob)
        reg = {(u, ix): d.n for d, u, ix in p.dcls if d.t == 1}
        opt.ispec = {(reg[(u, ix)], lane): v for (u, ix, lane), v in zip(jsel, jv) if v is not None}
        (cg, meta), _ = G.convert(blob, name, opt)
        return cg, meta
    jv = [None if b == DYN else f32(b) for b in jbits]
    if any(v is not None and (v != v or abs(v) > 1e30) for v in jv) or any(v != v or abs(v) > 1e30 for v in kvals):
        raise ValueError("non-finite selector value")
    cg, meta = gen(jv)
    body = lambda t: t.split("\n", 2)[2]
    for sgn in (1, -1):
        jj = [None if v is None else v + sgn * max(1e-3, 1e-3 * abs(v)) for v in jv]
        if body(gen(jj)[0]) != body(cg): raise ValueError("J value not robust (the code depends on the exact interpolated value)")
    return cg, meta

def main():
    ap = argparse.ArgumentParser(description=__doc__.split("Needs build-time")[0], formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("outdir"); ap.add_argument("tokens", nargs="+")
    ap.add_argument("--wanted"); ap.add_argument("--gen-flags", default="")
    ap.add_argument("--wanted-ivar"); ap.add_argument("--wanted-vskeep")
    ap.add_argument("--var-fold", action="store_true"); ap.add_argument("--key-lanes"); ap.add_argument("--tag", default="")
    ap.add_argument("--ident", action="store_true")
    a = ap.parse_args()
    extra_k = {}
    if a.key_lanes:
        for l in open(a.key_lanes):
            t = l.split("#")[0].split()
            if t: extra_k[t[0]] = [(int(x[1:].split(".")[0]), "xyzw".index(x.split(".")[1])) for x in t[1:]]
    os.makedirs(a.outdir, exist_ok=True)
    flags = shlex.split(a.gen_flags)
    vflags = flags + (["--ident-mul"] if a.ident else [])     # variants only: the base programs never see --ident-mul
    tok, sel = {}, {}
    nbase = nfail = 0
    for f in a.tokens:
        name = os.path.basename(f)[:-4]                       # <hash12>.<stage>
        h, stage = name.split(".")
        blob = open(f, "rb").read()
        if hashlib.sha256(blob).hexdigest()[:12] != h:
            print("WARNING %s: file name is not the SHA-256 prefix of its bytes (the backend will look for %s)" % (f, hashlib.sha256(blob).hexdigest()[:12]))
        opt = G.parse_opts(flags + ["x.bin"])
        has_loop = any(i.name == "loop" for i in G.I.decode(blob).insts)
        tok[name] = (blob, has_loop)
        for unroll in ((False, True) if has_loop else (False,)):
            try:
                (cg, meta), _ = G.convert(blob, name, opt, unroll=unroll)
            except (G.Unsupported, ValueError) as e:
                print("FAIL %s%s: %s" % (name, " (unrolled)" if unroll else "", e)); nfail += 1; continue
            base = name + (".u" if unroll else "")
            m = map_text(meta, stage)
            if not unroll:
                sel[name] = sorted(set(tuple(s) for s in meta["selectors"]) | set(extra_k.get(name, [])))
                for r, q in sel[name]: m.append("K %d %d" % (r, q))
            open(os.path.join(a.outdir, base + ".cg"), "w").write(cg)
            open(os.path.join(a.outdir, base + ".map"), "w").write("\n".join(m) + "\n")
            nbase += 1
    nvar = 0
    if a.wanted and os.path.exists(a.wanted):
        have = {}
        for name in tok:
            p = os.path.join(a.outdir, name + ".var")
            have[name] = [l.split() for l in open(p)] if os.path.exists(p) else []
        for line in open(a.wanted):
            t = line.split()
            if len(t) < 2 or t[0] not in tok: continue
            name, key = t[0], tuple(int(x, 16) for x in t[1:])
            stage = name.split(".")[1]
            if len(key) != len(sel[name]) or any(tuple(l[1:]) == tuple("%08x" % k for k in key) for l in have[name]): continue
            vals = [f32(k) for k in key]
            if any(v != v or abs(v) > 1e30 for v in vals): continue
            blob, has_loop = tok[name]
            opt = G.parse_opts(flags + ["x.bin"])
            spec = {s: v for s, v in zip(sel[name], vals)}
            if stage == "vs": opt.vspec = spec
            else: opt.spec = spec
            try:
                if a.var_fold and stage == "ps" and not has_loop: cg, meta = linked_ps_variant(blob, name, vflags, sel[name], vals, [], [])
                else: (cg, meta), _ = G.convert(blob, name, opt, unroll=has_loop)
            except (G.Unsupported, ValueError) as e: print("FAIL variant %s: %s" % (name, e)); nfail += 1; continue
            vname = "%s.k%s%d" % (name, a.tag, sum(1 for r in have[name] if r[0].startswith("%s.k%s" % (name, a.tag)) and r[0][len(name) + 2 + len(a.tag):].isdigit()))
            open(os.path.join(a.outdir, vname + ".cg"), "w").write(cg)
            open(os.path.join(a.outdir, vname + ".map"), "w").write("\n".join(map_text(meta, stage)) + "\n")
            have[name].append([vname] + ["%08x" % k for k in key]); nvar += 1
        for name, rows in have.items():
            if rows: open(os.path.join(a.outdir, name + ".var"), "w").write("\n".join(" ".join(r) for r in rows) + "\n")
    nivar, nkeep = linked(a, tok, sel, flags, vflags)
    print("cache: %d base programs, %d new variants, %d linked pixel variants, %d pruned vertex programs, %d failures -> %s" % (nbase, nvar, nivar, nkeep, nfail, a.outdir))
    return 1 if nfail else 0

def linked(a, tok, sel, flags, vflags=None):
    """--wanted-ivar / --wanted-vskeep (see the module doc)"""
    nivar = nkeep = 0
    if a.wanted_ivar and os.path.exists(a.wanted_ivar):
        have = {}
        for line in open(a.wanted_ivar):
            t = line.split()
            if len(t) < 2 or t[0] not in tok or not t[0].endswith(".ps"): continue
            name = t[0]; blob = tok[name][0]
            mp = open(os.path.join(a.outdir, name + ".map")).read().split("\n")
            ksel = [tuple(int(x) for x in l.split()[1:]) for l in mp if l.startswith("K ")]
            jsel = [tuple(int(x) for x in l.split()[1:]) for l in mp if l.startswith("J ")]
            key = tuple(int(x, 16) for x in t[1:])
            if len(key) != len(ksel) + len(jsel): print("SKIP ivar %s: %d values for %d K + %d J lanes" % (name, len(key), len(ksel), len(jsel))); continue
            if name not in have:
                pth = os.path.join(a.outdir, name + ".ivar")
                have[name] = [l.split() for l in open(pth)] if os.path.exists(pth) else []
            hexk = ["%08x" % k for k in key]
            if any(r[1:] == hexk for r in have[name]): continue
            try: cg, meta = linked_ps_variant(blob, name, vflags or flags, ksel, [f32(k) for k in key[:len(ksel)]], jsel, key[len(ksel):])
            except (G.Unsupported, ValueError) as e: print("SKIP ivar %s %s: %s" % (name, " ".join(hexk), e)); continue
            vname = "%s.j%s%d" % (name, a.tag, sum(1 for r in have[name] if r[0].startswith("%s.j%s" % (name, a.tag)) and r[0][len(name) + 2 + len(a.tag):].isdigit()))
            open(os.path.join(a.outdir, vname + ".cg"), "w").write(cg)
            open(os.path.join(a.outdir, vname + ".map"), "w").write("\n".join(map_text(meta, "ps")) + "\n")
            have[name].append([vname] + hexk); nivar += 1
        for name, rows in have.items():
            open(os.path.join(a.outdir, name + ".ivar"), "w").write("\n".join(" ".join(r) for r in rows) + "\n")
    if a.wanted_vskeep and os.path.exists(a.wanted_vskeep):
        for line in open(a.wanted_vskeep):
            t = line.split()
            if len(t) != 2: continue
            prog, mask = t[0], int(t[1], 16)
            parts = prog.split(".")
            name = ".".join(parts[:2])
            if name not in tok or parts[1] != "vs": continue
            unroll = "u" in parts[2:]
            kv = [x for x in parts[2:] if x.startswith("k")]
            opt = G.parse_opts(flags + ["x.bin"])
            if kv:
                rows = [l.split() for l in open(os.path.join(a.outdir, name + ".var"))]
                row = next((r for r in rows if r[0] == "%s.%s" % (name, kv[0])), None)
                if row is None: print("SKIP vskeep %s: variant not in %s.var" % (prog, name)); continue
                opt.vspec = {tuple(s): f32(int(b, 16)) for s, b in zip(sel[name], row[1:])}
                unroll = unroll or tok[name][1]
            opt.vs_keep = mask_semantics(mask)
            out = "%s.o%04x" % (prog, mask)
            try: (cg, meta), _ = G.convert(tok[name][0], name, opt, unroll=unroll)
            except (G.Unsupported, ValueError) as e: print("SKIP vskeep %s: %s" % (prog, e)); continue
            open(os.path.join(a.outdir, out + ".cg"), "w").write(cg)
            open(os.path.join(a.outdir, out + ".map"), "w").write("\n".join(map_text(meta, "vs")) + "\n")
            nkeep += 1
    return nivar, nkeep

if __name__ == "__main__": sys.exit(main())
