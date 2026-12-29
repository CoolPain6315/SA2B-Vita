#!/usr/bin/env python3 -I
"""make_trp.py: build the unencrypted Vita TROPHY.TRP of the SA2 trophy set (for NoTrpDrm), stdlib only.

  python3 -I tools/trophies/make_trp.py [--src DIR] [--out DIR] [--platinum] [--commid BASE9] [--selfcheck-only FILE]

Inputs (game-derived art, never in git): SRC/trophies.tsv (id, grade B/S/G, name, desc, uuid), SRC/t00..tNN.png (240x240),
SRC/icon0.png (320x176). Output: OUT/<COMMID>/TROPHY.TRP, ready to be copied to <app>/sce_sys/trophy/<COMMID>/TROPHY.TRP.
The comm id comes from runtime/native/sa2v_trophy_id.h (single source) and must be the app's TITLE ID (SAVP00011): the
system rejected the old made-up id SA2V00001 with C0-11133-9 (docs/features/TROPHIES.md 2b). --commid builds a pack for
another title id (a test install under a different TITLE_ID). PNGs are copied with their ancillary chunks removed (eXIf,
pHYs, ... from the art tools; only IHDR/PLTE/tRNS/IDAT/IEND are kept, pixels untouched). Format and sources: docs/features/TROPHIES.md
(layout verified against the working homebrew pack of DeltaruneVita and RPCS3's TRP loader).

TRP layout (big endian): header 0x40 = magic DC A2 4D 00, u32 version (2), u64 total file size, u32 file count, u32 entry
size (0x40), u32 dev flag (0), 20 bytes SHA-1 of the whole file computed with these 20 bytes zeroed, 16 zero bytes;
then count x 0x40 entries {char name[32], u64 offset, u64 size, u32 0, 12 zero}; then the files, each starting on a 16-byte
boundary (the last one is not padded). Files: TROPCONF.SFM, TROP.SFM, ICON0.PNG, TROPnnn.PNG.
"""
import argparse, hashlib, os, re, struct, sys, zlib
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
ID_HEADER = os.path.join(REPO, "runtime", "native", "sa2v_trophy_id.h")
MAGIC = 0xDCA24D00
TRP_VERSION = 2
TITLE_NAME = "Sonic Adventure 2"
TITLE_DETAIL = "Sonic Adventure 2 on PS Vita: the 15 trophies of the PS3 release."
SIG_LINE = "<!--Sce-Np-Trophy-Signature: " + "x" * 320 + "-->\n"   # placeholder; NoTrpDrm skips the signature check
TROPHY_PNG = (240, 240)
ICON_PNG = (320, 176)


def read_comm_id(path=ID_HEADER):
    t = open(path).read()
    base = re.search(r'#define\s+SA2V_TROPHY_COMM_BASE\s+"([A-Z0-9]{9})"', t)
    num = re.search(r'#define\s+SA2V_TROPHY_COMM_SET\s+(\d+)', t)
    if not base or not num:
        raise SystemExit("make_trp: comm id not found in " + path)
    return "%s_%02d" % (base.group(1), int(num.group(1)))


KEEP_CHUNKS = (b"IHDR", b"PLTE", b"tRNS", b"IDAT", b"IEND")


def png_chunks(data):
    """-> list of (type, body); raises ValueError on a damaged PNG"""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    out, p = [], 8
    while p < len(data):
        if p + 12 > len(data): raise ValueError("truncated chunk")
        ln = struct.unpack(">I", data[p:p + 4])[0]; t = data[p + 4:p + 8]; body = data[p + 8:p + 8 + ln]
        if len(body) != ln or struct.unpack(">I", data[p + 8 + ln:p + 12 + ln])[0] != (zlib.crc32(t + body) & 0xffffffff):
            raise ValueError("bad chunk %r" % t)
        out.append((t, body)); p += 12 + ln
        if t == b"IEND": break
    if not out or out[0][0] != b"IHDR" or out[-1][0] != b"IEND": raise ValueError("no IHDR/IEND")
    return out


def png_clean(data):
    """the same image with only the chunks the Vita needs (IHDR, PLTE, tRNS, IDAT, IEND); interlaced PNGs are refused"""
    ch = png_chunks(data)
    if ch[0][1][12] != 0: raise ValueError("interlaced PNG (re-save it without interlace)")
    out = b"\x89PNG\r\n\x1a\n"
    for t, body in ch:
        if t in KEEP_CHUNKS:
            out += struct.pack(">I", len(body)) + t + body + struct.pack(">I", zlib.crc32(t + body) & 0xffffffff)
    return out


def esc(s):
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace('"', "&quot;")


def png_size(data):
    if data[:8] != b"\x89PNG\r\n\x1a\n" or data[12:16] != b"IHDR":
        raise ValueError("not a PNG")
    return struct.unpack(">II", data[16:24])


def load_tsv(path):
    rows = []
    for ln, line in enumerate(open(path, encoding="utf-8").read().splitlines()):
        if ln == 0 or not line.strip():
            continue
        f = line.split("\t")
        if len(f) < 4 or f[1] not in ("B", "S", "G"):
            raise SystemExit("make_trp: bad tsv line %d: %r" % (ln + 1, line))
        rows.append(dict(id=int(f[0]), grade=f[1], name=f[2], desc=f[3]))
    return rows


def build_sfms(comm, rows, platinum):
    """returns (TROPCONF.SFM, TROP.SFM) as bytes; trophy ids = tsv id (+1 with a platinum at 000)"""
    base = 1 if platinum else 0
    ents = []
    if platinum:
        ents.append(("000", "P", "-1", TITLE_NAME, "Earn every other trophy."))
    for r in rows:
        ents.append(("%03d" % (r["id"] + base), r["grade"], "000" if platinum else "-1", r["name"], r["desc"]))
    head = SIG_LINE + '<trophyconf version="1.1" platform="psp2" policy="large">\n <npcommid>%s</npcommid>\n' \
        ' <trophyset-version>01.00</trophyset-version>\n <parental-level license-area="default">0</parental-level>\n' % comm
    conf = head + "".join(' <trophy id="%s" hidden="no" ttype="%s" pid="%s"/>\n' % (i, t, p) for i, t, p, _, _ in ents) + "</trophyconf>\n"
    trop = head + " <title-name>%s</title-name>\n <title-detail>%s</title-detail>\n" % (esc(TITLE_NAME), esc(TITLE_DETAIL))
    for i, t, p, n, d in ents:
        trop += ' <trophy id="%s" hidden="no" ttype="%s" pid="%s">\n  <name>%s</name>\n  <detail>%s</detail>\n </trophy>\n' % (i, t, p, esc(n), esc(d))
    trop += "</trophyconf>\n"
    return conf.encode("utf-8"), trop.encode("utf-8")


def pack_trp(files):
    """files: ordered list of (name, bytes) -> TRP bytes"""
    n = len(files)
    off = 0x40 + 0x40 * n
    entries, body = [], b""
    for i, (name, data) in enumerate(files):
        if len(name) > 31:
            raise ValueError("name too long: " + name)
        entries.append(struct.pack(">32sQQI12s", name.encode("ascii"), off, len(data), 0, b""))
        body += data
        off += len(data)
        if i != n - 1:
            pad = (-off) % 16
            body += b"\0" * pad
            off += pad
    head = struct.pack(">IIQIII", MAGIC, TRP_VERSION, off, n, 0x40, 0) + b"\0" * 20 + b"\0" * 16
    blob = head + b"".join(entries) + body
    sha = hashlib.sha1(blob).digest()                      # the 20 bytes are still zero here
    return blob[:28] + sha + blob[48:]


def parse_trp(blob):
    """-> list of (name, bytes); raises ValueError on any inconsistency"""
    if len(blob) < 0x40:
        raise ValueError("short file")
    magic, ver, size, cnt, esz, dev = struct.unpack(">IIQIII", blob[:28])
    if magic != MAGIC: raise ValueError("bad magic %#x" % magic)
    if ver != TRP_VERSION: raise ValueError("version %d" % ver)
    if size != len(blob): raise ValueError("size field %d != file %d" % (size, len(blob)))
    if esz != 0x40: raise ValueError("entry size %#x" % esz)
    if hashlib.sha1(blob[:28] + b"\0" * 20 + blob[48:]).digest() != blob[28:48]: raise ValueError("sha1 mismatch")
    out = []
    for i in range(cnt):
        e = blob[0x40 + 0x40 * i: 0x80 + 0x40 * i]
        name, off, sz, unk, _ = struct.unpack(">32sQQI12s", e)
        name = name.split(b"\0")[0].decode("ascii")
        if off % 16 or off + sz > len(blob) or off < 0x40 + 0x40 * cnt: raise ValueError("bad entry " + name)
        out.append((name, blob[off:off + sz]))
    return out


def selfcheck(blob, rows, comm, platinum, pngs=None):
    """parse the TRP and compare with the inputs; returns a list of problems (empty = ok)"""
    bad = []
    try:
        ents = parse_trp(blob)
    except ValueError as e:
        return ["trp: %s" % e]
    d = dict(ents)
    base = 1 if platinum else 0
    want = ["TROPCONF.SFM", "TROP.SFM", "ICON0.PNG"] + ["TROP%03d.PNG" % i for i in range(len(rows) + base)]
    if [n for n, _ in ents] != want: bad.append("entry names/order %r" % [n for n, _ in ents])
    for n in want:
        if n.endswith(".PNG") and n in d:
            try:
                sz = png_size(d[n])
            except ValueError:
                bad.append(n + ": not a PNG"); continue
            if sz != (ICON_PNG if n == "ICON0.PNG" else TROPHY_PNG): bad.append("%s size %r" % (n, sz))
            try:
                extra = [t for t, _ in png_chunks(d[n]) if t not in KEEP_CHUNKS]
                if extra: bad.append("%s: extra chunks %r" % (n, extra))
            except ValueError as e:
                bad.append("%s: %s" % (n, e))
    for n in ("TROPCONF.SFM", "TROP.SFM"):
        try:
            root = ET.fromstring(d[n].decode("utf-8"))
        except Exception as e:
            bad.append("%s: xml %s" % (n, e)); continue
        if root.findtext("npcommid") != comm: bad.append(n + ": npcommid")
        trs = root.findall("trophy")
        if len(trs) != len(rows) + base: bad.append("%s: %d trophies" % (n, len(trs)))
        for t in trs:
            i = int(t.get("id")) - base
            if platinum and t.get("id") == "000":
                if t.get("ttype") != "P": bad.append(n + ": 000 not P")
                continue
            r = rows[i] if 0 <= i < len(rows) else None
            if not r or t.get("ttype") != r["grade"]: bad.append("%s: id %s grade" % (n, t.get("id")))
            if n == "TROP.SFM" and r and (t.findtext("name") != r["name"] or t.findtext("detail") != r["desc"]): bad.append("TROP.SFM: id %s text" % t.get("id"))
    if sum(1 for t in ET.fromstring(d["TROPCONF.SFM"].decode()).findall("trophy") if t.get("ttype") == "P") != (1 if platinum else 0):
        bad.append("platinum count")
    return bad


def build(src, comm, platinum):
    rows = load_tsv(os.path.join(src, "trophies.tsv"))
    if [r["id"] for r in rows] != list(range(len(rows))): raise SystemExit("make_trp: tsv ids must be 0..n-1")
    conf, trop = build_sfms(comm, rows, platinum)
    files = [("TROPCONF.SFM", conf), ("TROP.SFM", trop)]
    icon = open(os.path.join(src, "icon0.png"), "rb").read()
    if png_size(icon) != ICON_PNG: raise SystemExit("make_trp: icon0.png must be 320x176, is %r (resize it; the Vita needs this size)" % (png_size(icon),))
    files.append(("ICON0.PNG", png_clean(icon)))
    pngs = []
    if platinum:
        pngs.append(open(os.path.join(src, "t%02d.png" % (len(rows) - 1)), "rb").read())   # platinum art: reuse the last (gold) icon
    pngs += [open(os.path.join(src, "t%02d.png" % r["id"]), "rb").read() for r in rows]
    for i, p in enumerate(pngs):
        if png_size(p) != TROPHY_PNG: raise SystemExit("make_trp: t%02d.png must be 240x240, is %r" % (i, png_size(p)))
        files.append(("TROP%03d.PNG" % i, png_clean(p)))
    blob = pack_trp(files)
    bad = selfcheck(blob, rows, comm, platinum)
    if bad: raise SystemExit("make_trp: SELF-CHECK FAILED:\n  " + "\n  ".join(bad))
    return blob, rows


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[1])
    ap.add_argument("--src", default=None, help="folder with trophies.tsv, tNN.png, icon0.png")
    ap.add_argument("--out", default=os.path.join(REPO, "build", "trophies"))
    ap.add_argument("--platinum", action="store_true", help="add a Platinum (id 000) and shift the 15 trophies to 1..15; build the eboot with -DSA2V_TROPHY_ID_BASE=1")
    ap.add_argument("--selfcheck-only", metavar="TRP", help="parse an existing TROPHY.TRP and print its entries")
    ap.add_argument("--commid", metavar="BASE9", help="9-character comm id base (default: runtime/native/sa2v_trophy_id.h); must equal the TITLE_ID the pack is installed under")
    a = ap.parse_args(argv)
    comm = read_comm_id()
    if a.commid:
        if not re.fullmatch(r"[A-Z0-9]{9}", a.commid): raise SystemExit("make_trp: --commid must be 9 characters A-Z/0-9 (a title id)")
        comm = a.commid + comm[9:]
    if a.selfcheck_only:
        ents = parse_trp(open(a.selfcheck_only, "rb").read())
        for n, b in ents: print("%-14s %7d bytes" % (n, len(b)))
        print("OK (%d entries)" % len(ents)); return 0
    cands = [a.src] if a.src else [os.path.join(REPO, "game-files", "trophies-src"), "/Users/jamal/Sonic Adventure 2 PS Vita/game-files/trophies-src"]
    src = next((c for c in cands if c and os.path.exists(os.path.join(c, "trophies.tsv"))), None)
    if not src: raise SystemExit("make_trp: no source folder (trophies.tsv); tried %r" % cands)
    blob, rows = build(src, comm, a.platinum)
    d = os.path.join(a.out, comm)
    os.makedirs(d, exist_ok=True)
    p = os.path.join(d, "TROPHY.TRP")
    open(p, "wb").write(blob)
    print("wrote %s: %d bytes, %d trophies%s, comm id %s, sha1 %s, self-check OK" % (p, len(blob), len(rows), " + platinum" if a.platinum else "", comm, hashlib.sha1(blob).hexdigest()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
