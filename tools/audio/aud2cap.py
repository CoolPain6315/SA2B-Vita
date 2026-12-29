#!/usr/bin/env python3
"""aud2cap.py: summarise / compare audio-trace captures (SA2V_AUD2_CAP files from tools/audio/capture_host.sh).

  python3 -I tools/audio/aud2cap.py A.cap                 summary of one capture
  python3 -I tools/audio/aud2cap.py A.cap B.cap           compare (A = reference, e.g. audio_native=0; B = candidate)
  python3 -I tools/audio/aud2cap.py --raw A.raw B.raw     sample-level per-block difference of two SA2V_AUD2_RAW dumps
options: --from-block N (ignore blocks / events before N, e.g. loading), --shift auto|K (block alignment of B vs A for
         the RMS comparison; auto = best envelope correlation within +-200 blocks), --strict (exit 1 on a FAIL line)

Capture lines (runtime/native/sa2v_aud2_trace.c):
  B blk t_us frames render_us voices rms0..rms5 peak      one rendered 512-frame 6-ch block
  S blk t_us thr fn ecx a0 a1 snd path                    voice start requested (snd = wave length/data pointer, the
                                                          run-stable identity; path c = direct call, p = posted)
  X blk t_us thr fn ecx a0 path                           voice stop (0x83CA30 stop-and-wait / 0x839590 stop)
  L blk lat_us fn a0 a1 snd path                              onset: the start reached the render of block blk
  V blk t_us server thr                                   a server pass 0x8355B0 completed
Host runs are not deterministic (sndqueue/RESULT.md): two separate runs differ in timing, so the comparison reports
order / count / distribution differences and an envelope comparison; only --raw on renders of the same state is exact.
"""
import sys, math, difflib, struct


def load(path, from_block=0):
    B, S, X, L, V = [], [], [], [], 0
    hdr = ""
    with open(path) as f:
        for line in f:
            p = line.split()
            if not p:
                continue
            k = p[0]
            if k == "H":
                hdr = line.strip()
                continue
            if k == "#":
                continue
            try:
                blk = int(p[1])
            except (IndexError, ValueError):
                continue
            if blk < from_block:
                continue
            if k == "B" and len(p) >= 13:
                rms = [float(x) for x in p[6:12]]
                B.append((blk, int(p[2]), int(p[3]), int(p[4]), int(p[5]), rms, float(p[12])))
            elif k == "S" and len(p) >= 10:
                S.append(dict(blk=blk, t=int(p[2]), thr=p[3], fn=p[4], ecx=p[5], a0=p[6], a1=p[7], snd=p[8], path=p[9]))
            elif k == "X" and len(p) >= 8:
                X.append(dict(blk=blk, t=int(p[2]), thr=p[3], fn=p[4], ecx=p[5], a0=p[6], path=p[7]))
            elif k == "L" and len(p) >= 8:
                L.append(dict(blk=blk, lat=int(p[2]), fn=p[3], a0=p[4], a1=p[5], snd=p[6], path=p[7]))
            elif k == "V":
                V += 1
    return dict(hdr=hdr, B=B, S=S, X=X, L=L, V=V, path=path)


def pct(v, q):
    if not v:
        return 0.0
    v = sorted(v)
    i = max(1, min(len(v), int(math.ceil(q * len(v)))))
    return v[i - 1]


def total_rms(b):
    return math.sqrt(sum(r * r for r in b[5]) / 6.0)


def db(x):
    return 20.0 * math.log10(x) if x > 3e-5 else -90.0   # floor -90 dBFS (silence)


def summary(c):
    B = c["B"]
    out = ["== %s  %s" % (c["path"], c["hdr"])]
    if not B:
        out.append("  no blocks")
        return out
    ren = [b[3] / 1000.0 for b in B]
    vo = [b[4] for b in B]
    silent = sum(1 for b in B if b[6] == 0.0)
    span = (B[-1][1] - B[0][1]) / 1e6 if len(B) > 1 else 0
    out.append("  blocks %d (%d..%d) over %.1f s; silent %d; render avg %.3f p99 %.2f max %.2f ms; voices avg %.1f max %d"
               % (len(B), B[0][0], B[-1][0], span, silent, sum(ren) / len(ren), pct(ren, .99), max(ren), sum(vo) / len(vo), max(vo)))
    lat = [l["lat"] / 1000.0 for l in c["L"]]
    lb = []
    smap = {(s["a0"], s["a1"]): s for s in c["S"]}
    for l in c["L"]:
        s = smap.get((l["a0"], l["a1"]))
        if s:
            lb.append(l["blk"] - s["blk"])
    out.append("  starts %d (direct %d posted %d) stops %d onsets %d server passes %d"
               % (len(c["S"]), sum(1 for s in c["S"] if s["path"] == "c"), sum(1 for s in c["S"] if s["path"] == "p"),
                  len(c["X"]), len(c["L"]), c["V"]))
    if lat:
        out.append("  onset ms avg %.2f p50 %.2f p95 %.2f max %.2f; blocks from start to onset block: avg %.2f max %d"
                   % (sum(lat) / len(lat), pct(lat, .5), pct(lat, .95), max(lat), sum(lb) / len(lb) if lb else 0, max(lb) if lb else 0))
    return out


def seq_compare(name, a, b, key):
    """align two event sequences by key; report missing / extra and block offsets of the matched pairs"""
    ka, kb = [key(e) for e in a], [key(e) for e in b]
    sm = difflib.SequenceMatcher(None, ka, kb, autojunk=False)
    matched, offs, miss, extra = 0, [], [], []
    for tag, i1, i2, j1, j2 in sm.get_opcodes():
        if tag == "equal":
            for i, j in zip(range(i1, i2), range(j1, j2)):
                matched += 1
                offs.append(b[j]["blk"] - a[i]["blk"])
        else:
            miss += a[i1:i2]
            extra += b[j1:j2]
    out = ["  %s: A %d B %d matched in order %d, missing in B %d, extra in B %d" % (name, len(a), len(b), matched, len(miss), len(extra))]
    if offs:
        d = [o - offs[0] for o in offs]   # drift of B's block index vs A's, relative to the first match
        out.append("    block offset B-A: first %d, drift since first: avg %.1f min %d max %d" % (offs[0], sum(d) / len(d), min(d), max(d)))
    for e in miss[:5]:
        out.append("    missing: blk %d %s" % (e["blk"], key(e)))
    for e in extra[:5]:
        out.append("    extra:   blk %d %s" % (e["blk"], key(e)))
    return out, len(miss) + len(extra)


def env_compare(A, B, shift):
    ea = {b[0]: total_rms(b) for b in A}
    eb = {b[0]: total_rms(b) for b in B}
    ka = sorted(ea)
    if not ka or not eb:
        return ["  envelope: no blocks"], 0

    def corr(k):
        xs = [(ea[i], eb[i + k]) for i in ka if i + k in eb]
        if len(xs) < 50:
            return -2.0, xs
        mx = sum(x for x, _ in xs) / len(xs)
        my = sum(y for _, y in xs) / len(xs)
        sxy = sum((x - mx) * (y - my) for x, y in xs)
        sxx = sum((x - mx) ** 2 for x, _ in xs)
        syy = sum((y - my) ** 2 for _, y in xs)
        return (sxy / math.sqrt(sxx * syy) if sxx > 0 and syy > 0 else (1.0 if sxx == syy == 0 else 0.0)), xs
    if shift == "auto":
        best = max(range(-200, 201), key=lambda k: corr(k)[0])
    else:
        best = int(shift)
    r, xs = corr(best)
    dd = [abs(db(x) - db(y)) for x, y in xs if x > 1e-5 or y > 1e-5]
    big = sum(1 for d in dd if d > 6.0)
    ident = sum(1 for x, y in xs if x == y)
    out = ["  envelope (total RMS per block, B shifted by %+d blocks): %d paired, identical %d, correlation %.3f; |dB diff| of "
           "non-silent: avg %.2f p95 %.2f max %.2f, > 6 dB in %d blocks"
           % (best, len(xs), ident, r, sum(dd) / len(dd) if dd else 0, pct(dd, .95), max(dd) if dd else 0, big)]
    la, lb = sum(x for x, _ in xs) / max(1, len(xs)), sum(y for _, y in xs) / max(1, len(xs))
    out.append("  mean level A %.2f dBFS B %.2f dBFS (difference %+.2f dB)" % (db(la), db(lb), db(lb) - db(la)))
    return out, big


def raw_compare(pa, pb):
    fa, fb = open(pa, "rb").read(), open(pb, "rb").read()
    n = min(len(fa), len(fb)) // 4
    na, nb = len(fa) // 4, len(fb) // 4
    fl = struct.unpack("<%df" % n, fa[:4 * n]), struct.unpack("<%df" % n, fb[:4 * n])
    blk = 6 * 512
    worst, diffblocks, nblk = 0.0, 0, (n + blk - 1) // blk
    first = None
    for k in range(nblk):
        a, b = fl[0][k * blk:(k + 1) * blk], fl[1][k * blk:(k + 1) * blk]
        e = math.sqrt(sum((x - y) ** 2 for x, y in zip(a, b)) / len(a))
        if e > 0:
            diffblocks += 1
            first = k if first is None else first
        worst = max(worst, e)
    print("raw: floats A %d B %d compared %d (%d blocks of 512 x 6): blocks differing %d (first %s), worst block RMS diff %.3g (%.1f dBFS)"
          % (na, nb, n, nblk, diffblocks, first, worst, db(worst)))
    return 0 if diffblocks == 0 and na == nb else 1


def main(argv):
    from_block, shift, strict, files, raw = 0, "auto", False, [], False
    i = 0
    while i < len(argv):
        a = argv[i]
        if a == "--from-block":
            from_block = int(argv[i + 1]); i += 2; continue
        if a == "--shift":
            shift = argv[i + 1]; i += 2; continue
        if a == "--strict":
            strict = True
        elif a == "--raw":
            raw = True
        else:
            files.append(a)
        i += 1
    if raw:
        return raw_compare(files[0], files[1])
    if len(files) not in (1, 2):
        print(__doc__)
        return 2
    caps = [load(f, from_block) for f in files]
    for c in caps:
        print("\n".join(summary(c)))
    if len(caps) == 1:
        return 0
    A, B = caps
    print("== compare (A = %s, B = %s)" % (A["path"], B["path"]))
    bad = 0
    o, n1 = seq_compare("voice starts (wave)", A["S"], B["S"], lambda e: e["snd"])
    print("\n".join(o))
    o, n2 = seq_compare("voice stops (fn)", A["X"], B["X"], lambda e: e["fn"])
    print("\n".join(o))
    o, n3 = env_compare(A["B"], B["B"], shift)
    print("\n".join(o))
    la = [l["lat"] / 1000.0 for l in A["L"]]
    lb = [l["lat"] / 1000.0 for l in B["L"]]
    if la and lb:
        print("  onset ms A avg %.2f p50 %.2f p95 %.2f | B avg %.2f p50 %.2f p95 %.2f (B-A p95 %+.2f)"
              % (sum(la) / len(la), pct(la, .5), pct(la, .95), sum(lb) / len(lb), pct(lb, .5), pct(lb, .95), pct(lb, .95) - pct(la, .95)))
        if pct(lb, .95) - pct(la, .95) > 12.0:
            print("FAIL onset p95 grew by more than one block (12 ms)"); bad += 1
    na, nb = len(A["L"]), len(B["L"])
    if (n1 + n2) > max(2, 0.05 * (len(A["S"]) + len(A["X"]))):
        print("FAIL voice start/stop sequences differ by %d events (> 5 %%)" % (n1 + n2)); bad += 1
    if na != len(A["S"]) or nb != len(B["S"]):
        print("note: starts without an onset: A %d B %d (still pending at the end, or lost)" % (len(A["S"]) - na, len(B["S"]) - nb))
    print("verdict: %s" % ("FAIL" if bad else "no gross difference (listen too: this is an envelope / event check)"))
    return 1 if (bad and strict) else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
