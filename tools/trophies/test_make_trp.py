#!/usr/bin/env python3 -I
"""Host test of make_trp.py on synthetic input (no game data): build, self-check, parse, tamper detection, platinum, comm id."""
import os, struct, sys, tempfile, zlib, re
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import make_trp as m
fails = 0
def check(c, msg):
    global fails
    if not c: fails += 1; print("FAIL", msg)
def ch(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
def png(w, h, extra=b"", il=0):
    raw = b"".join(b"\0" + b"\x20\x40\x80\xff" * w for _ in range(h))
    return b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, il)) + extra + ch(b"IDAT", zlib.compress(raw)) + ch(b"IEND", b"")
d = tempfile.mkdtemp()
rows = [(i, "BSG"[i % 3], "Name %d & <co>" % i, "Detail %d \"quoted\"" % i) for i in range(15)]
open(os.path.join(d, "trophies.tsv"), "w").write("id\tgrade\tname\tdesc\tuuid\n" + "".join("%d\t%s\t%s\t%s\tu\n" % r for r in rows))
EXTRA = ch(b"eXIf", b"MM\0*" + b"\0" * 8) + ch(b"pHYs", struct.pack(">IIB", 2835, 2835, 1))   # what macOS tools add
for i in range(15): open(os.path.join(d, "t%02d.png" % i), "wb").write(png(240, 240, EXTRA if i % 2 else b""))
open(os.path.join(d, "icon0.png"), "wb").write(png(320, 176))
comm = m.read_comm_id()
check(re.fullmatch(r"[A-Z]{4}\d{5}_\d\d", comm), "comm id shape %s" % comm)
cm = open(os.path.join(HERE, "..", "..", "poc", "sa2v-vita", "CMakeLists.txt")).read()
tid = re.search(r'set\(VITA_TITLEID\s+"([A-Z0-9]{9})"\)', cm)
check(tid is not None and comm == tid.group(1) + "_00", "comm id %s must be the app TITLE_ID + _00 (CMake VITA_TITLEID %s)" % (comm, tid and tid.group(1)))
check("${VITA_TITLEID}_00/TROPHY.TRP" in cm, "VPK pack path follows VITA_TITLEID")
check(not comm.startswith("NPWR"), "must not look like a Sony set")
blob, parsed = m.build(d, comm, False)
ents = m.parse_trp(blob)
check([n for n, _ in ents][:3] == ["TROPCONF.SFM", "TROP.SFM", "ICON0.PNG"] and len(ents) == 3 + 15, "entries")
check(blob[:4] == b"\xdc\xa2\x4d\x00" and struct.unpack(">I", blob[4:8])[0] == 2, "magic/version")
check(m.pack_trp(ents) == blob, "re-pack identical")
off = [struct.unpack(">Q", blob[0x40 + 0x40 * i + 32:0x40 + 0x40 * i + 40])[0] for i in range(18)]
check(all(o % 16 == 0 for o in off) and off[0] == 0x40 + 18 * 0x40, "alignment/first offset")
conf = dict(ents)["TROPCONF.SFM"].decode()
check('ttype="P"' not in conf and conf.count("<trophy ") == 15 and 'pid="-1"' in conf, "no platinum")
check("&amp;" in dict(ents)["TROP.SFM"].decode() and "&lt;co&gt;" in dict(ents)["TROP.SFM"].decode(), "xml escaping")
check(m.selfcheck(blob, parsed, comm, False) == [], "selfcheck clean")
check(dict(ents)["TROP001.PNG"] == png(240, 240) and dict(ents)["TROP000.PNG"] == png(240, 240), "ancillary chunks stripped, pixels identical")
try: m.png_clean(png(8, 8, il=1)); check(False, "interlaced refused")
except ValueError: pass
bad = m.pack_trp([(n, b) if n != "TROP003.PNG" else (n, png(240, 240, EXTRA)) for n, b in ents])
check(any("extra chunks" in x for x in m.selfcheck(bad, parsed, comm, False)), "selfcheck flags extra chunks")
check("SAVP00011_00" in dict(ents)["TROPCONF.SFM"].decode() and "SA2V00001" not in dict(ents)["TROP.SFM"].decode(), "npcommid = title id")
ob, _ = m.build(d, "SAVP00012_00", False)
check("<npcommid>SAVP00012_00</npcommid>" in dict(m.parse_trp(ob))["TROPCONF.SFM"].decode(), "--commid style override")
for pos in (5, 30, 60, len(blob) // 2, len(blob) - 1):                      # any flipped byte must be caught
    t = bytearray(blob); t[pos] ^= 0x55
    try:
        bad = m.selfcheck(bytes(t), parsed, comm, False)
    except Exception as e:
        bad = [str(e)]
    check(bad != [], "tamper at %d detected" % pos)
check(m.selfcheck(blob, parsed, "SA2V99999_00", False) != [], "wrong comm id detected")
pb, _ = m.build(d, comm, True)
pe = dict(m.parse_trp(pb))
check(pe["TROPCONF.SFM"].decode().count('ttype="P"') == 1 and "TROP015.PNG" in pe and m.selfcheck(pb, parsed, comm, True) == [], "platinum variant")
open(os.path.join(d, "icon0.png"), "wb").write(png(100, 100))
try: m.build(d, comm, False); check(False, "wrong icon size refused")
except SystemExit: pass
# the C header and the python reader agree
hdr = open(os.path.join(HERE, "..", "..", "runtime", "native", "sa2v_trophy_id.h")).read()
check(re.search(r'SA2V_TROPHY_COMM_BASE\s+"%s"' % comm[:9], hdr) is not None, "header base")
print("test_make_trp: %s" % ("%d FAILED" % fails if fails else "all passed")); sys.exit(1 if fails else 0)
