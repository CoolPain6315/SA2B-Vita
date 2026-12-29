#!/bin/bash
# Host: make the renamed translated bodies that natives wrap (tsx_NNNNNN, same-length Mach-O string-table patch
# sub_ -> tsx_, as build_bootstage.sh does for bst_*). Usage: host_tsx.sh OUTDIR  -> prints the object paths.
# Add an address to TSX below when a native in runtime/Makefile's NATIVE list calls tsx_<addr>.
set -e
cd "$(dirname "$0")/../../.."
OUT=${1:?outdir}; mkdir -p "$OUT"
TSX="83f9e0 7a89d8 491be0 491bf0 491160 4911e0 41c070 41b1f0 491600 491830 41e650"   # + the particle natives (sa2v_partnat.c) + efx_nat (sa2v_efxnat.h)
TSX="$TSX 56ea30 56f180 780280"   # + the chao-fps gated natives (sa2v_native_chao.c: chao_nat2 / chao_nat3)
TSX="$TSX 5a57c0 5a5de0 5a5530 866e30 866e80 869070"   # + the chao-draw strip drawers (sa2v_chaomesh.c)
TSX="$TSX 53fcf0 56e1e0 56ddd0 56d7c0 56d9f0 56e0b0 56d470 56d660 56e3d0 540b60 56e240 56e550 41f4e0"   # + the chao-dwalk tree walker (sa2v_chaodw.c)
TSX="$TSX 56e4d0 56e470 42f2b0"   # + the chunk_fuse leaves (sa2v_chunkfuse.c)
TSX="$TSX 716520 42e6c0 42d340 421320 41c620 42c4d0 42ca20"   # + the drawwrap natives (sa2v_drawwrap.c); their verify copies dwt_* below
python3 -I - "$OUT" $TSX <<'PY'
import sys, glob
out = sys.argv[1]
for va in sys.argv[2:]:
    src = "build/x87sem/lift/boot_%s.sa2v.host.o" % va
    d = open(src, "rb").read()
    a, b = b"\0_sub_%s\0" % va.encode(), b"\0_tsx_%s\0" % va.encode()
    assert d.count(a) == 1, (va, d.count(a))
    open("%s/tsx_%s.o" % (out, va), "wb").write(d.replace(a, b))
    print("%s/tsx_%s.o" % (out, va))
PY
# chao_dw verify copy cdt_53fcf0 (sa2v_chaodw.c): sub_53fcf0 -> cdt_53fcf0, its callees -> cdc_X, the import call -> __remill_function_cdic, the jump-table body renamed (same lengths)
python3 -I - "$OUT" <<'PY'
import sys
out = sys.argv[1]
d = open("build/x87sem/lift/boot_53fcf0.sa2v.host.o", "rb").read()
ren = [(b"_sub_53fcf0", b"_cdt_53fcf0"), (b"_jt_body_53fcf0", b"_cd_body_53fcf0"), (b"___remill_function_call", b"___remill_function_cdic")]
for c in "56ef80 427470 427680 4275b0 4274e0 426e40 56e0b0 56df50 420440 429710 42d340 42e730 42eb30 534e10 56d470 56d540 56e1e0 56e210 77def0".split():
    ren.append((b"_sub_" + c.encode(), b"_cdc_" + c.encode()))
for a, b in ren:
    assert len(a) == len(b), (a, b)
    d = d.replace(b"\0" + a + b"\0", b"\0" + b + b"\0")
open("%s/cdt_53fcf0.o" % out, "wb").write(d)
print("%s/cdt_53fcf0.o" % out)
PY
# chao_dw=6 mesh verify copies: the set {56ddd0, 56d7c0, 56d9f0} and {56e0b0}; names outside the set -> cdc_X (all renames keep the length)
python3 -I - "$OUT" <<'PY'
import sys
out = sys.argv[1]
def mk(m, internal, ext):
    d = open("build/x87sem/lift/boot_%s.sa2v.host.o" % m, "rb").read()
    ren = [(b"___remill_function_call", b"___remill_function_cdic"), (b"___remill_missing_block", b"___remill_missing_cdblk")] + [(b"_sub_" + m.encode(), b"_cdt_" + m.encode())] + [(b"_sub_" + c.encode(), b"_cdt_" + c.encode()) for c in internal] + [(b"_sub_" + c.encode(), b"_cdc_" + c.encode()) for c in ext]
    for a, b in ren:
        assert len(a) == len(b)
        d = d.replace(b"\0" + a + b"\0", b"\0" + b + b"\0")
    open("%s/cdt_%s.o" % (out, m), "wb").write(d)
    print("%s/cdt_%s.o" % (out, m))
mk("56ddd0", ["56d7c0"], "56d9f0 41fde0 41fe30 426e40 426ff0 427040 427090 42f640 56d6d0".split())
mk("56d7c0", [], "424480 56d660 56e240 56e470 56e4d0 56e550 5a4e20 5a5050 5a52a0 5a5530 5a57c0 5a5b10".split())
mk("56e0b0", [], "41f4e0 420480 42c0a0".split())
mk("56d9f0", [], "41fc00 41fca0 424480 56d660 56e240 56e470 56e550 5a4e20 5a5050 5a52a0 5a57c0 5a5de0".split())
mk("56d470", [], "56d1f0 56e3d0".split())
mk("56d660", [], "56e3d0".split())
mk("56e3d0", [], "41fa60".split())
mk("56e240", [], "41f4e0".split())
mk("56e550", [], "4241e0".split())
mk("41f4e0", [], "41ae60".split())
PY
# drawwrap verify copies (sa2v_drawwrap.c draw_wrap=2): same-length renames, tools/drawwrap/callees.sh
python3 -I - "$OUT" "$(bash tools/drawwrap/callees.sh set)" "$(bash tools/drawwrap/callees.sh ext)" <<'PY'
import sys
out, SET, EXT = sys.argv[1], sys.argv[2].split(), sys.argv[3].split()
for va in SET:
    d = open("build/x87sem/lift/boot_%s.sa2v.host.o" % va, "rb").read()
    ren = [(b"_sub_" + y.encode(), b"_dwt_" + y.encode()) for y in SET] + [(b"_sub_" + y.encode(), b"_dwc_" + y.encode()) for y in EXT]
    ren.append((b"___remill_function_call", b"___remill_function_dwic"))
    for a, b in ren: d = d.replace(b"\0" + a + b"\0", b"\0" + b + b"\0")
    open("%s/dwt_%s.o" % (out, va), "wb").write(d)
    print("%s/dwt_%s.o" % (out, va))
PY

# chunkglue verify copies cgt_X (tools/chunkglue/build_tree.sh): sub_X -> cgt_X in the set + tail targets, cgc_X for external callees
python3 -I - "$OUT" "$(bash tools/chunkglue/callees.sh copies)" "$(bash tools/chunkglue/callees.sh ext)" <<'PY'
import sys
out, SET, EXT = sys.argv[1], sys.argv[2].split(), sys.argv[3].split()
for va in SET:
    d = open("build/x87sem/lift/boot_%s.sa2v.host.o" % va, "rb").read()
    ren = [(b"_sub_" + y.encode(), b"_cgt_" + y.encode()) for y in SET] + [(b"_sub_" + y.encode(), b"_cgc_" + y.encode()) for y in EXT]
    ren.append((b"___remill_function_call", b"___remill_function_cgic"))
    ren.append((b"___remill_jump", b"___remill_cgjp"))
    for a, b in ren: d = d.replace(b"\0" + a + b"\0", b"\0" + b + b"\0")
    open("%s/cgt_%s.o" % (out, va), "wb").write(d)
    print("%s/cgt_%s.o" % (out, va))
PY

# chao-draw verify copies cmt_X (sa2v_chaomesh.c chao_mesh=2): the translated strip drawers with their callees renamed cmc_X and indirect calls to __remill_function_cmic
python3 -I - "$OUT" <<'PY'
import sys
out = sys.argv[1]
for va in ("5a57c0", "5a5de0", "5a5530"):
    d = open("build/x87sem/lift/boot_%s.sa2v.host.o" % va, "rb").read()
    ren = [(b"_sub_" + va.encode(), b"_cmt_" + va.encode())] + [(b"_sub_" + y.encode(), b"_cmc_" + y.encode()) for y in ("41bad0", "42c170", "42c0a0", "41c070")]
    ren.append((b"___remill_function_call", b"___remill_function_cmic"))
    for a, b in ren:
        assert len(a) == len(b)
        d = d.replace(b"\0" + a + b"\0", b"\0" + b + b"\0")
    open("%s/cmt_%s.o" % (out, va), "wb").write(d)
    print("%s/cmt_%s.o" % (out, va))
PY

# d3dw verify copies d3t_X (sa2v_d3dw.c ne_d3dw=2): the translated device wrapper methods with their indirect call / tail jump renamed (same lengths)
python3 -I - "$OUT" <<'PY'
import sys
out = sys.argv[1]
for va in ("866e30", "866e80", "869070"):
    d = open("build/x87sem/lift/boot_%s.sa2v.host.o" % va, "rb").read()
    ren = [(b"_sub_" + va.encode(), b"_d3t_" + va.encode()), (b"___remill_function_call", b"___remill_function_d3ic"), (b"___remill_jump", b"___remill_jd3i")]
    for a, b in ren:
        assert len(a) == len(b)   # (866e30 has no tail jump: its object does not name ___remill_jump)
        d = d.replace(b"\0" + a + b"\0", b"\0" + b + b"\0")
    assert b"\0_d3t_" + va.encode() + b"\0" in d, va
    open("%s/d3t_%s.o" % (out, va), "wb").write(d)
    print("%s/d3t_%s.o" % (out, va))
PY
