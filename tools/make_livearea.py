#!/usr/bin/env python3
"""Convert user-supplied LiveArea artwork to what the Vita requires: 8-bit indexed
(palette) PNGs at fixed sizes and names, plus template.xml.

Adapted from the SETPIECE (Mario Strikers) port's packaging script (hardware-proven there).
Inputs (build/livearea-art/final/, git-ignored game-derived art; 8-bit RGB/RGBA PNG):
  icon0.png   128x128  -> sce_sys/icon0.png
  pic0.png    960x544  -> sce_sys/pic0.png
  bg0.png     840x500  -> sce_sys/livearea/contents/bg.png
  start.png   320x181  -> sce_sys/livearea/contents/startup.png (transparent button image)
Output: <out>/sce_sys/... Standard library only: PNG decode, median-cut
quantisation to 256 colours, Floyd-Steinberg dithering, indexed PNG (+tRNS).

Usage: tools/make_livearea.py <src_dir> <out_dir> [--gate [--style=a1|psmobile] [--target=psla:-options]
       [--bg=<840x500 png>] [--startup=<280x158 gate png>] [--button=<options card png>] [--mock=<preview png>]
       [--bake-options (opaque options.png composited on the bg)] [--unify-bar (one hue per bar row)]
       | --options-split [--target=psla:options] | --poc]
--gate is the two-button page (Vita Start gate + OPTIONS in frame3); --options-split/--poc are the ad0 attempts
(frame2+ do not render under ad0: evidence/livearea_poc_v1.png).
"""
import struct
import sys
import zlib
from pathlib import Path

# The launch image (hardware test 94, as the Lighthouse and Card Wars ports do it):
# style ad0 draws no gate, so the Vita adds no frame or Start text; a frame image
# with the psla:eboot target starts the app when tapped, placed by x/y relative to
# frame1 and drawn at START_W x START_H. Lighthouse's numbers to begin with.
START_X, START_Y, START_W, START_H = 0, -140, 320, 181  # y grows upward; -140 puts the pill at the bottom (hw99)
# SA2 layout (2026-10-23): buttons stacked on the right (thumb side). Hardware result (Jast's screenshot, 15:18):
# with x=218, y=-58 the Start card's centre landed at bg (637,348), so x is relative to the bg centre (420) but
# y to bg row ~290, not 250 (frame1 is not the full background; HYPOTHESIS: it spans bg rows ~80..500).
# A second frame (frame2) did not render at all under style ad0, so Start and Options are now ONE 320x287
# image in frame1 (Start card at the top, Options 106 px below; both launch the game until settings exist).
# Image centre at bg (638,361): x=638-420=218, y=290-361=-71.
START_X, START_Y, START_W, START_H = 218, -71, 320, 287
OPT_X, OPT_Y = 218, -164  # legacy separate options.png frame (frame2): does not render under ad0, do not use
SPECS = {
    "icon0.png": ((128, 128), "sce_sys/icon0.png"),
    "pic0.png": ((960, 544), "sce_sys/pic0.png"),
    "bg0.png": ((840, 500), "sce_sys/livearea/contents/bg.png"),
    "start.png": ((START_W, START_H), "sce_sys/livearea/contents/startup.png"),
}
TEMPLATE = f"""<?xml version="1.0" encoding="utf-8"?>
<livearea style="ad0" format-ver="01.00" content-rev="5">
  <livearea-background>
    <image>bg.png</image>
  </livearea-background>
  <frame id="frame1" multi="o" autoflip="1">
    <liveitem>
      <target>psla:eboot</target>
      <image x="{START_X}" y="{START_Y}" width="{START_W}" height="{START_H}">startup.png</image>
    </liveitem>
  </frame>
{{options}}</livearea>
"""
OPTIONS_FRAME = f"""  <frame id="frame2" multi="o" autoflip="1">
    <liveitem>
      <target>psla:eboot</target>
      <image x="{OPT_X}" y="{OPT_Y}" width="{START_W}" height="{START_H}">options.png</image>
    </liveitem>
  </frame>
"""


def read_png(path):
    data = Path(path).read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", path
    pos, idat, ihdr, plte, trns = 8, b"", None, None, None
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            ihdr = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat += body
        elif kind == b"PLTE":
            plte = body
        elif kind == b"tRNS":
            trns = body
        pos += 12 + n
    w, h, depth, ctype, _, _, interlace = ihdr
    if depth != 8 or interlace:
        sys.exit(f"{path}: only 8-bit non-interlaced PNGs are supported")
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype]
    raw = zlib.decompress(idat)
    stride = w * channels
    rows, prev, p = [], bytearray(stride), 0
    for _ in range(h):
        f = raw[p]
        line = bytearray(raw[p + 1:p + 1 + stride])
        p += 1 + stride
        for i in range(stride):
            a = line[i - channels] if i >= channels else 0
            b = prev[i]
            c = prev[i - channels] if i >= channels else 0
            if f == 1:
                line[i] = (line[i] + a) & 255
            elif f == 2:
                line[i] = (line[i] + b) & 255
            elif f == 3:
                line[i] = (line[i] + ((a + b) >> 1)) & 255
            elif f == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(line)
        prev = line
    px = []
    for line in rows:
        for x in range(w):
            q = line[x * channels:(x + 1) * channels]
            if ctype == 6:
                px.append(tuple(q))
            elif ctype == 2:
                px.append((q[0], q[1], q[2], 255))
            elif ctype == 4:
                px.append((q[0], q[0], q[0], q[1]))
            elif ctype == 0:
                px.append((q[0], q[0], q[0], 255))
            else:
                i = q[0]
                al = trns[i] if trns and i < len(trns) else 255
                px.append((plte[3 * i], plte[3 * i + 1], plte[3 * i + 2], al))
    return w, h, px


def median_cut(colors, n=256):
    """colors: dict color->count. Returns up to n RGBA palette entries."""
    boxes = [list(colors.items())]
    while len(boxes) < n:
        best, best_range, best_ch = None, -1, 0
        for bi, box in enumerate(boxes):
            if len(box) < 2:
                continue
            for ch in range(4):
                vals = [c[ch] for c, _ in box]
                r = max(vals) - min(vals)
                if r > best_range:
                    best, best_range, best_ch = bi, r, ch
        if best is None or best_range == 0:
            break
        box = sorted(boxes.pop(best), key=lambda e: e[0][best_ch])
        total = sum(k for _, k in box)
        acc, cut = 0, 1
        for i, (_, k) in enumerate(box):
            acc += k
            if acc >= total / 2:
                cut = max(1, min(len(box) - 1, i + 1))
                break
        boxes += [box[:cut], box[cut:]]
    pal = []
    for box in boxes:
        t = sum(k for _, k in box)
        pal.append(tuple(round(sum(c[ch] * k for c, k in box) / t) for ch in range(4)))
    return pal


def quantize(w, h, px):
    hist = {}
    for c in px:
        key = (c[0] & 0xF8, c[1] & 0xF8, c[2] & 0xF8, 255 if c[3] >= 248 else c[3] & 0xF0)  # keep opaque opaque
        hist[key] = hist.get(key, 0) + 1
    pal = median_cut(hist)
    cache = {}

    def nearest(r, g, b, a):
        key = (r >> 2, g >> 2, b >> 2, a >> 3)
        hit = cache.get(key)
        if hit is None:
            hit = min(range(len(pal)), key=lambda i: (pal[i][0] - r) ** 2 + (pal[i][1] - g) ** 2
                      + (pal[i][2] - b) ** 2 + 16 * (pal[i][3] - a) ** 2)
            cache[key] = hit
        return hit

    err = [[0.0] * 4 for _ in range(w * h)]
    out = bytearray(w * h)
    for y in range(h):
        for x in range(w):
            i = y * w + x
            # alpha is matched, never dithered: diffusing alpha error left near-opaque specks in a soft
            # glow (the Start image's red/pink pixels on the Vita, 2026-10-23); RGB error only where visible
            a = px[i][3] if px[i][3] >= 8 else 0
            c = [min(255, max(0, round(px[i][k] + err[i][k]))) for k in range(3)] + [a]
            idx = nearest(*c)
            out[i] = idx
            e = [(c[k] - pal[idx][k]) * a / 255 for k in range(3)] + [0]
            for dx, dy, f in ((1, 0, 7 / 16), (-1, 1, 3 / 16), (0, 1, 5 / 16), (1, 1, 1 / 16)):
                nx, ny = x + dx, y + dy
                if 0 <= nx < w and ny < h:
                    t = err[ny * w + nx]
                    for k in range(4):
                        t[k] += e[k] * f
    return pal, out


def chunk(kind, body):
    return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)


def write_indexed(path, w, h, pal, idx):
    raw = b"".join(b"\x00" + bytes(idx[y * w:(y + 1) * w]) for y in range(h))
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0))
    png += chunk(b"PLTE", b"".join(bytes(c[:3]) for c in pal))
    if any(c[3] != 255 for c in pal):
        png += chunk(b"tRNS", bytes(c[3] for c in pal))
    png += chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_bytes(png)


# --options-split (2026-10-24, options screen): the combined 320x287 Start+Options image is cut into two liveitems so
# that Options can launch the app with a parameter (psla:options -> runtime/native/sa2v_optscreen.c). Start keeps
# psla:eboot in frame1; the Options half goes to a second frame (UNVERIFIED under style ad0: frame2 did not render
# in the 2026-10-23 test with y=-164). --poc writes a test page with Options in frames 2, 3 and 4 at different
# places and targets psla:options_f2/_f3/_f4 for the options PoC app (poc/optscreen-vita): the app's log
# (launch: ...) then shows which frame renders and what parameter string arrives.
SPLIT_ROW = 143                     # Start card rows 0..142, Options card rows 143..286 of the combined image
HALF_START = (218, 0)               # centre of rows 0..142: 71.5 px above the combined image's centre (y=-71)
HALF_OPT = (218, -143)              # centre of rows 143..286: 71.5 px below it (if frame2 shares frame1's origin)
SPLIT_TEMPLATE = """<?xml version="1.0" encoding="utf-8"?>
<livearea style="ad0" format-ver="01.00" content-rev="{rev}">
  <livearea-background>
    <image>bg.png</image>
  </livearea-background>
  <frame id="frame1" multi="o" autoflip="1">
    <liveitem>
      <target>psla:eboot</target>
      <image x="{sx}" y="{sy}" width="320" height="{sh}">startup.png</image>
    </liveitem>
  </frame>
{frames}</livearea>
"""
SPLIT_FRAME = """  <frame id="{fid}" multi="o" autoflip="1">
    <liveitem>
      <target>{target}</target>
      <image x="{x}" y="{y}" width="320" height="{h}">options.png</image>
    </liveitem>
  </frame>
"""


def split_main(src, out, target, poc):
    for name, ((ew, eh), dst) in SPECS.items():
        if name == "start.png":
            continue
        w, h, px = read_png(src / name)
        if (w, h) != (ew, eh):
            sys.exit(f"{name}: {w}x{h}, expected {ew}x{eh}")
        pal, idx = quantize(w, h, px)
        write_indexed(out / dst, w, h, pal, idx)
        print(f"{dst}: {w}x{h}, {len(pal)} colours")
    w, h, px = read_png(src / "start.png")
    if (w, h) != (START_W, START_H):
        sys.exit(f"start.png: {w}x{h}, expected the combined {START_W}x{START_H} Start+Options image")
    halves = {"startup.png": px[:SPLIT_ROW * w], "options.png": px[SPLIT_ROW * w:]}
    for name, part in halves.items():
        ph = len(part) // w
        pal, idx = quantize(w, ph, part)
        write_indexed(out / "sce_sys/livearea/contents" / name, w, ph, pal, idx)
        print(f"sce_sys/livearea/contents/{name}: {w}x{ph}, {len(pal)} colours")
    oh = h - SPLIT_ROW
    if poc:
        frames = "".join(SPLIT_FRAME.format(fid=f"frame{n}", target=f"{target}_f{n}", x=x, y=y, h=oh)
                         for n, (x, y) in ((2, HALF_OPT), (3, (0, 0)), (4, (0, 0))))
    else:
        frames = SPLIT_FRAME.format(fid="frame2", target=target, x=HALF_OPT[0], y=HALF_OPT[1], h=oh)
    xml = SPLIT_TEMPLATE.format(rev=6, sx=HALF_START[0], sy=HALF_START[1], sh=SPLIT_ROW, frames=frames)
    (out / "sce_sys/livearea/contents/template.xml").write_text(xml)
    print("sce_sys/livearea/contents/template.xml (split: Start psla:eboot, Options " + target + ("; PoC frames 2-4)" if poc else ")"))


# --gate (2026-10-24, after the PoC v1 on hardware, evidence/livearea_poc_v1.png): style ad0 renders frame1 only, so a
# second tappable item needs a style with more frames. The proven homebrew pattern for a second "Config" button is
# style a1 (or psmobile) + the Vita's own <gate> (startup.png 280x158, centred, the system draws the Start pill) +
# frame3 (bottom centre strip) holding one liveitem whose target is psla:-config: TheOfficialFloW's gtasa_vita
# (frame3 background 320x70), v-atamanenko's gof2-vita (a1, conf.png 175x45), deadspace/masseffect/backstab-vita
# (psmobile, conf.png 200x60). The app reads the text after "psla:" via sceAppUtilReceiveAppEvent (type 0x05) +
# sceAppUtilAppEventParseLiveArea (gtasa_vita loader/main.c).
# 2026-10-24 v2 (user: the logo-in-the-gate PoC page was "out of alignment" and the Start button "generic"): the gate
# now shows the user's START card (final/startup.png, 280x158, used as is), frame3 shows the user's OPTIONS card
# (final/options.png, yellow striped, option 9) and the background is re-laid-out for a1 (--bg=, made by
# build/livearea-art/scratch/bg_gate.py: logo moved out of the page peel, into the empty right column).
# a1 geometry (bg/card pixels, y down). Source: firmware RCO layout data (vs0:vsh/shell/livearea/*.rco) as published
# in robin994/LiveAreaDesigner data/livearea-layouts.json: a1 gate centre (0,+32), frames (-290,+34,260x260),
# (+290,+34,260x260), (0,-171,840x150); centre-relative, y up. The same file gives ad0 frame1 = rows 86..500 (centre
# row 293), which matches our own hardware measurement (ad0 y origin at bg row ~290, see START_X above).
GATE_BOX = (280, 139, 280, 158)     # x, y, w, h: the startup image
FRAME3_BOX = (0, 346, 840, 150)     # bottom strip; frame1 = (0, 86, 260, 260), frame2 = (580, 86, 260, 260) are unused
# From evidence/livearea_poc_v1.png (ad0 page, x1.5): system buttons (www/refresh/PS+) at ~x 273..565, y 0..61 and
# the page peel at ~x 772..840, y 0..69 cover the card's top; keep artwork out of both.
# VERIFIED on hardware (user screenshot evidence/user_shots/2026-10-24-120945.png, box-art rev 8 page): gate, frame3
# Options and the right-column logo land where these numbers put them. The Vita draws its blue "Start" pill over the
# gate image's bottom centre (x 75..205, y 117..149 of the 280x158 image): keep faces/text out of that area.
# (Was HYPOTHESIS:) a frame3 image without x/y is drawn centred in the strip (the PoC page and SETPIECE's 280x124
# settings.png rendered without x/y); so options.png is a 280x124 canvas (SETPIECE's proven size) with the button at
# its top, which puts the button ~62 px under the gate (y ~359..440) whether the Vita centres or top-aligns it.
GATE_W, GATE_H = 280, 158
OPT_CANVAS = (280, 124)
OPT_POS = (280, 359)                # where the Vita draws options.png on the bg: centred in frame3. VERIFIED pixel-exact:
                                    # screenshot 2026-10-24-120945.png vs mock_d_boxart.png, best offset (0,0), card at 60,44
OPT_BTN_MAX = (234, 86)             # the OPTIONS card at 1:1 = same letter size as START in the gate
GATE_TEMPLATE = """<?xml version="1.0" encoding="utf-8"?>
<livearea style="{style}" format-ver="01.00" content-rev="{rev}">
  <livearea-background>
    <image>bg.png</image>
  </livearea-background>
  <gate>
    <startup-image>startup.png</startup-image>
  </gate>
  <frame id="frame3">
    <liveitem>
      <target>{target}</target>
      <image>options.png</image>
    </liveitem>
  </frame>
</livearea>
"""
GATE_REV = 15                       # 8 = first a1 pages; 9 = box-art v2; 10 = baked Options; 11 = transparent Options; 12 = stage-map startup; 13 = full-width map crop; 14 = correct map tile order; 15 = city-side map view


def resize(w, h, px, nw, nh):
    """Area-average resample with premultiplied alpha (downscaling)."""
    out = []
    for oy in range(nh):
        y0, y1 = oy * h / nh, (oy + 1) * h / nh
        for ox in range(nw):
            x0, x1 = ox * w / nw, (ox + 1) * w / nw
            acc = [0.0] * 4
            tot = 0.0
            for sy in range(int(y0), min(h, int(y1) + 1)):
                fy = min(y1, sy + 1) - max(y0, sy)
                if fy <= 0:
                    continue
                for sx in range(int(x0), min(w, int(x1) + 1)):
                    f = (min(x1, sx + 1) - max(x0, sx)) * fy
                    if f <= 0:
                        continue
                    r, g, b, a = px[sy * w + sx]
                    acc[0] += r * a * f; acc[1] += g * a * f; acc[2] += b * a * f; acc[3] += a * f
                    tot += f
            a = acc[3] / tot if tot else 0
            out.append(tuple(round(acc[k] / acc[3]) if acc[3] else 0 for k in range(3)) + (round(a),))
    return out


def crop(w, px, x, y, cw, ch):
    return [px[(y + j) * w + x + i] for j in range(ch) for i in range(cw)]


def write_rgb(path, w, h, px):
    """Truecolour PNG (for the preview mock only; the Vita assets stay indexed)."""
    raw = b"".join(b"\x00" + bytes(v for c in px[y * w:(y + 1) * w] for v in c[:3]) for y in range(h))
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_bytes(png)


def blend(dst, w, h, src, sw, sh, x0, y0, alpha=1.0):
    for j in range(sh):
        y = y0 + j
        if not 0 <= y < h:
            continue
        for i in range(sw):
            x = x0 + i
            if not 0 <= x < w:
                continue
            s = src[j * sw + i]
            a = s[3] / 255 * alpha
            if a <= 0:
                continue
            d = dst[y * w + x]
            dst[y * w + x] = tuple(round(d[k] * (1 - a) + s[k] * a) for k in range(3)) + (255,)


def rrect(w, h, r, col, soft=1.5):
    """Rounded rectangle w x h, corner radius r, colour col (RGBA list)."""
    out = []
    for y in range(h):
        for x in range(w):
            dx = max(r - x - 0.5, x + 0.5 - (w - r), 0)
            dy = max(r - y - 0.5, y + 0.5 - (h - r), 0)
            d = (dx * dx + dy * dy) ** 0.5 - r
            a = min(1.0, max(0.0, (-d) / soft + 0.5))
            out.append(col[:3] + (round(col[3] * a),))
    return out


def unify_bar_hue(w, h, px):
    """Give every saturated bar pixel its row's hue at the bar's left end (keeps S and V, so the stripes and the
    left-to-right darkening stay): the red bar's right end drifted to brown and dithered raggedly on the Vita
    (user screenshot evidence/user_shots/crop_opt.png, 2026-10-24). Lettering (grey/white) and alpha are untouched."""
    import colorsys
    out = list(px)
    for y in range(h):
        row = [px[y * w + x] for x in range(w)]
        ref = next((c for c in row[w // 25: w // 4] if c[3] == 255 and max(c[:3]) - min(c[:3]) > 90), None)  # skip the end cap
        if ref is None:
            continue
        rh = colorsys.rgb_to_hsv(*(v / 255 for v in ref[:3]))[0]
        for x, c in enumerate(row):
            hh, ss, vv = colorsys.rgb_to_hsv(*(v / 255 for v in c[:3]))
            if c[3] < 255 or ss < .45 or vv < .12:
                continue
            r, g, b = colorsys.hsv_to_rgb(rh, ss, vv)
            out[y * w + x] = (round(r * 255), round(g * 255), round(b * 255), c[3])
    return out


def options_image(path, bake_bg=None, unify=False):
    """The OPTIONS card cropped to its visible pixels, scaled to fit OPT_BTN_MAX, at the top of OPT_CANVAS.
    bake_bg (840x500 pixels): composite the card onto the background pixels it covers (OPT_POS) and return a fully
    opaque image, so no semi-transparent glow goes through the 8-bit palette + tRNS (it showed as a faint rectangle
    around the button on the Vita, crop_opt.png)."""
    w, h, px = read_png(path)
    vis = [(i % w, i // w) for i, c in enumerate(px) if c[3] > 24]
    x0, x1 = min(v[0] for v in vis), max(v[0] for v in vis) + 1
    y0, y1 = min(v[1] for v in vis), max(v[1] for v in vis) + 1
    cw, ch = x1 - x0, y1 - y0
    s = min(OPT_BTN_MAX[0] / cw, OPT_BTN_MAX[1] / ch, 1.0)
    nw, nh = max(1, round(cw * s)), max(1, round(ch * s))
    btn = crop(w, px, x0, y0, cw, ch) if s == 1.0 else resize(cw, ch, crop(w, px, x0, y0, cw, ch), nw, nh)
    if unify:
        btn = unify_bar_hue(nw, nh, btn)
    W, H = OPT_CANVAS
    canvas = [(0, 0, 0, 0)] * (W * H)
    ox = (W - nw) // 2
    for j in range(nh):
        canvas[j * W + ox:j * W + ox + nw] = btn[j * nw:(j + 1) * nw]
    if bake_bg is not None:
        bx, by = OPT_POS
        under = [bake_bg[(by + j) * 840 + bx + i] for j in range(H) for i in range(W)]
        # drop the card's soft outer glow (a faint uniform-alpha rectangle in the source art): bar pixels only
        canvas = [c[:3] + (255,) if c[3] >= 128 else (0, 0, 0, 0) for c in canvas]
        blend(under, W, H, canvas, W, H, 0, 0)
        canvas = [c[:3] + (255,) for c in under]
    print(f"options button {cw}x{ch} at {x0},{y0} of {path.name} -> {nw}x{nh} at the top of a {W}x{H} canvas"
          + (", glow dropped, baked onto the bg (opaque)" if bake_bg is not None else "") + (", bar hue unified" if unify else ""))
    return W, H, canvas


def mock(bg, gate, opt, path):
    """Preview of the a1 page: bg + approximate system overlays + gate frame + Options (drawn, not Vita-rendered)."""
    W, H = 840, 500
    img = list(bg)
    for bx in (276, 388, 500):                                     # www / refresh / PS+ system buttons
        blend(img, W, H, rrect(64, 56, 10, (236, 238, 242, 235)), 64, 56, bx, 4)
    for y in range(70):                                            # page peel (folded top-right corner)
        for x in range(772, W):
            if (x - 772) * 70 > y * 68 + 1:
                img[y * W + x] = (226, 228, 234, 255) if (x - 772) * 70 - y * 68 > 140 else (150, 152, 160, 255)
    gx, gy, gw, gh = GATE_BOX
    blend(img, W, H, rrect(gw + 20, gh + 20, 14, (0, 0, 0, 120), 6), gw + 20, gh + 20, gx - 10, gy - 4)   # shadow
    blend(img, W, H, rrect(gw + 12, gh + 12, 10, (240, 242, 246, 255)), gw + 12, gh + 12, gx - 6, gy - 6)  # frame
    blend(img, W, H, gate, gw, gh, gx, gy)
    # the Vita's own blue "Start" pill over the bottom of the gate image: gate px x 75..205, y 117..149 (VERIFIED,
    # user screenshot evidence/user_shots/2026-10-24-120945.png: pill at screen x 415..545, y 300..332; card at 60,44)
    blend(img, W, H, rrect(130, 32, 14, (40, 140, 230, 255)), 130, 32, gx + 75, gy + 117)
    blend(img, W, H, rrect(126, 14, 7, (255, 255, 255, 60)), 126, 14, gx + 77, gy + 119)
    ow, oh, op = opt
    fx, fy, fw, fh = FRAME3_BOX
    blend(img, W, H, op, ow, oh, fx + (fw - ow) // 2, fy + (fh - oh) // 2)
    write_rgb(path, W, H, img)
    print(f"{path} (preview only)")


def gate_main(src, out, target, style, bg_path, btn_path, mock_path, gate_path, bake=False, unify=False):
    def need(path, size):
        w, h, px = read_png(path)
        if (w, h) != size:
            sys.exit(f"{path}: {w}x{h}, expected {size[0]}x{size[1]}")
        return px

    def put(dst, w, h, px):
        pal, idx = quantize(w, h, px)
        write_indexed(out / dst, w, h, pal, idx)
        print(f"{dst}: {w}x{h}, {len(pal)} colours, {(out / dst).stat().st_size} bytes")

    put("sce_sys/icon0.png", 128, 128, need(src / "icon0.png", (128, 128)))
    put("sce_sys/pic0.png", 960, 544, need(src / "pic0.png", (960, 544)))
    bg = need(bg_path, (840, 500))
    put("sce_sys/livearea/contents/bg.png", 840, 500, bg)
    gate = need(gate_path, (GATE_W, GATE_H))
    put("sce_sys/livearea/contents/startup.png", GATE_W, GATE_H, gate)
    opt = options_image(btn_path, bg if bake else None, unify)
    put("sce_sys/livearea/contents/options.png", opt[0], opt[1], opt[2])
    xml = GATE_TEMPLATE.format(style=style, rev=GATE_REV, target=target)
    (out / "sce_sys/livearea/contents/template.xml").write_text(xml)
    print(f"sce_sys/livearea/contents/template.xml (style {style} rev {GATE_REV}: gate + frame3 {target})")
    if mock_path:
        # preview from the quantised assets, i.e. what the Vita will actually get
        d = out / "sce_sys/livearea/contents"
        mock(read_png(d / "bg.png")[2], read_png(d / "startup.png")[2], read_png(d / "options.png"), mock_path)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    flags = [a for a in sys.argv[1:] if a.startswith("--")]
    src, out = Path(args[0]), Path(args[1])
    if "--gate" in flags:
        target = next((f.split("=", 1)[1] for f in flags if f.startswith("--target=")), "psla:-options")
        style = next((f.split("=", 1)[1] for f in flags if f.startswith("--style=")), "a1")
        opt = lambda k, d: next((Path(f.split("=", 1)[1]) for f in flags if f.startswith(k + "=")), d)
        return gate_main(src, out, target, style, opt("--bg", src / "bg0.png"), opt("--button", src / "options.png"),
                         opt("--mock", None), opt("--startup", src / "startup.png"),
                         "--bake-options" in flags, "--unify-bar" in flags)
    if "--options-split" in flags or "--poc" in flags:
        target = next((f.split("=", 1)[1] for f in flags if f.startswith("--target=")), "psla:options")
        return split_main(src, out, target, "--poc" in flags)
    for name, ((ew, eh), dst) in SPECS.items():
        w, h, px = read_png(src / name)
        if (w, h) != (ew, eh):
            sys.exit(f"{name}: {w}x{h}, expected {ew}x{eh}")
        pal, idx = quantize(w, h, px)
        write_indexed(out / dst, w, h, pal, idx)
        print(f"{dst}: {w}x{h}, {len(pal)} colours")
    opts = ""
    if (src / "options.png").exists():
        w, h, px = read_png(src / "options.png")
        if (w, h) != (START_W, START_H):
            sys.exit(f"options.png: {w}x{h}, expected {START_W}x{START_H}")
        pal, idx = quantize(w, h, px)
        write_indexed(out / "sce_sys/livearea/contents/options.png", w, h, pal, idx)
        print(f"sce_sys/livearea/contents/options.png: {w}x{h}, {len(pal)} colours")
        opts = OPTIONS_FRAME
    (out / "sce_sys/livearea/contents/template.xml").write_text(TEMPLATE.replace("{options}", opts))
    print("sce_sys/livearea/contents/template.xml")


if __name__ == "__main__":
    main()
