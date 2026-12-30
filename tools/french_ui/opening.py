from pathlib import Path
import struct


def dec(s):
    p = iter(s)
    o = bytearray()

    def bits():
        while True:
            b = next(p)
            for j in range(8):
                yield b >> j & 1

    r = bits()
    while True:
        if next(r):
            o.append(next(p))
            continue
        if next(r):
            v = next(p) + 256 * next(p)
            if not v:
                return o
            d = (v >> 3) - 8192
            l = (v & 7) + 2 if v & 7 else next(p) + 1
        else:
            l = next(r) * 2 + next(r) + 2
            d = next(p) - 256
        for i in range(l):
            o.append(o[d])


def compress(s):
    out = bytearray()
    bits = 0
    pos = 0

    def bit(v):
        nonlocal bits, pos
        if not bits:
            pos = len(out)
            out.append(0)
        if v:
            out[pos] |= 1 << bits
        bits = (bits + 1) % 8

    index = {}
    i = 0
    while i < len(s):
        key = s[i : i + 3]
        best = 2
        dist = 0
        for prev in reversed(index.get(key, ())):
            if i - prev > 8191:
                break
            n = 3
            while n < 120 and i + n < len(s) and s[i + n] == s[prev + n]:
                n += 1
            if n > best:
                best = n
                dist = i - prev
            if n >= 64:
                break
        if not dist:
            bit(1)
            out.append(s[i])
            best = 1
        else:
            bit(0)
            bit(1)
            v = ((8192 - dist) << 3) | (best - 2 if best <= 9 else 0)
            out.extend((v & 255, v >> 8))
            if best > 9:
                out.append(best - 1)
        for j in range(i, i + best):
            k = s[j : j + 3]
            a = index.setdefault(k, [])
            a.append(j)
            if len(a) > 12:
                del a[0]
        i += best
    bit(0)
    bit(1)
    out.extend((0, 0))
    return out


import argparse
from hashlib import sha256
from io import BytesIO
from PIL import Image
import cv2
import numpy as np
import shapely as sh

parser = argparse.ArgumentParser(
    description="Generate the optional 0.9 Definitive Edition opening from local data."
)
parser.add_argument("root", type=Path)
parser.add_argument("output", type=Path)
args = parser.parse_args()
if not __debug__:
    raise RuntimeError("Run with assertions enabled")


def verified(name, digest):
    data = (args.root / name).read_bytes()
    if sha256(data).hexdigest() != digest:
        raise ValueError(f"Unsupported input {name}")
    return data


s = dec(
    verified(
        "game/resource/gd_PC/event/e0361.prs",
        "46a2ac66de30713f0cdc3377ba88bf7be4f0b5fad39380d0d3d5b57077207a46",
    )
)
pak = verified(
    "mods/ui/sa2v_title_de.pak",
    "d4580b0732865e90c63923529174d48ef50eb0ec0241182ec4c788758fb7e689",
)
im = cv2.cvtColor(
    np.asarray(Image.open(BytesIO(pak[347:])).convert("RGBA")), cv2.COLOR_RGBA2BGRA
)


def ptr(offset):
    value = struct.unpack_from(">I", s, offset)[0]
    return value - 0x8125FE60 if value else 0


m = ptr(ptr(ptr(ptr(0) + 640)) + 4)
v = ptr(m)
p = ptr(m + 4)
first = struct.unpack_from(">H", s, v + 4)[0]
print(hex(m), hex(v), hex(p), first)
assert s[v - 4 : v] == bytes.fromhex("00ff0000")
assert s[m - 4 : m] == bytes.fromhex("000000ff")
vs = {}
ps = bytearray()


def vert(a, b, z):
    value = (round((a - 492) * 0.0296, 5), round((365 - b) * 0.030 - 2.94, 5), z)
    return vs.setdefault(value, first + len(vs))


def emit(col, faces):
    global ps
    r, g, b = col
    ps += bytes.fromhex("25130004") + bytes((g, b, 255, r)) * 2
    body = struct.pack(">H", len(faces))
    for face in faces:
        body += struct.pack(">H" + "H" * len(face), len(face), *face)
    if len(body) % 4:
        body += bytes(2)
    ps += struct.pack(">HH", 0x240, len(body) // 2) + body


def layer(shape, col, z):
    tris = []
    for poly in sh.get_parts(sh.constrained_delaunay_triangles(shape)):
        coords = list(poly.exterior.coords)[:3]
        if sh.is_ccw(poly.exterior):
            coords.reverse()
        tris.append([vert(x, y, z) for x, y in coords])
    if tris:
        emit(col, tris)


def glyphs(mask):
    cs, h = cv2.findContours(
        mask.astype(np.uint8), cv2.RETR_TREE, cv2.CHAIN_APPROX_SIMPLE
    )
    g = sh.Polygon()
    for c in cs:
        if abs(cv2.contourArea(c)) < 9:
            continue
        pts = cv2.approxPolyDP(c, 1.2, True)[:, 0, :]
        if len(pts) > 2:
            g = g.symmetric_difference(sh.Polygon(pts).buffer(0))
    return g


b, g, r, a = cv2.split(im)
yy, xx = np.indices(b.shape)
roi = (yy >= 377) & (yy < 444) & (xx > 99) & (xx < 860)
letters = glyphs((r > 75) & (g < 179) & (b < 95) & (a > 120) & roi)
plate = sh.Polygon(
    [
        (68, 370),
        (175, 370),
        (168, 356),
        (200, 370),
        (816, 370),
        (868, 353),
        (879, 369),
        (976, 373),
        (879, 378),
        (861, 452),
        (818, 452),
        (783, 482),
        (788, 452),
        (59, 452),
        (91, 431),
        (97, 395),
    ]
)
side = []
for p0, p1 in zip(plate.exterior.coords, list(plate.exterior.coords)[1:]):
    side.append([vert(*p0, 0.22), vert(*p1, 0.22), vert(*p0, 1.03), vert(*p1, 1.03)])
emit((42, 44, 52), side)
layer(plate, (245, 246, 255), 1.04)
layer(plate.buffer(-4, join_style=2), (5, 5, 8), 1.065)


# Raise the outlines, then bevel each red face into its own extrusion.
def walls(shape, base, top, lit, shade):
    groups = [[], []]
    for piece in sh.get_parts(shape):
        for ring in [piece.exterior, *piece.interiors]:
            for a0, a1 in zip(ring.coords, list(ring.coords)[1:]):
                groups[int(a1[0] < a0[0])].append(
                    [vert(*a0, base), vert(*a1, base), vert(*a0, top), vert(*a1, top)]
                )
    for color, faces in zip((lit, shade), groups):
        if faces:
            emit(color, faces)


rim = letters.buffer(3.6, join_style=2, mitre_limit=2).simplify(0.8)
walls(rim, 1.065, 1.22, (98, 98, 98), (174, 174, 174))
layer(rim, (255, 255, 255), 1.22)
walls(letters, 1.22, 1.355, (75, 0, 0), (124, 6, 0))
face = letters.buffer(-1.12, join_style=2, mitre_limit=2).simplify(0.18)
groups = [[], [], []]
for tri in sh.get_parts(sh.constrained_delaunay_triangles(letters.difference(face))):
    coords = list(tri.exterior.coords)[:3]
    if sh.is_ccw(tri.exterior):
        coords.reverse()
    z = [
        1.395 if face.boundary.distance(sh.Point(c)) < 0.001 else 1.355 for c in coords
    ]
    normal = np.cross(
        np.subtract((*coords[1], z[1]), (*coords[0], z[0])),
        np.subtract((*coords[2], z[2]), (*coords[0], z[0])),
    )
    light = (normal[0] - normal[1]) / max(np.linalg.norm(normal[:2]), 0.000001)
    groups[0 if light < -0.4 else 1 if light < 0.4 else 2].append(
        [vert(*c, h) for c, h in zip(coords, z)]
    )
for col, faces in zip(((255, 177, 39), (218, 30, 3), (97, 0, 0)), groups):
    emit(col, faces)
# Use the original Battle texture, sampler, tint and UV range.
ps += bytes.fromhex("25130004ffffffffffffffff3408402c")
tris = []
for tri in sh.get_parts(sh.constrained_delaunay_triangles(face)):
    coords = list(tri.exterior.coords)[:3]
    if sh.is_ccw(tri.exterior):
        coords.reverse()
    tris.append(
        b"".join(
            struct.pack(
                ">HHH",
                vert(x, y, 1.395),
                120,
                max(5, min(251, round(5 + 246 * (y - 387.12) / 44.76))),
            )
            for x, y in coords
        )
    )
body = struct.pack(">H", len(tris)) + b"".join(b"\x00\x03" + t for t in tris) + bytes(2)
ps += struct.pack(">HH", 0x241, len(body) // 2) + body
print(len(vs), len(ps))
# Only two pointers in the original event target these buffers. Keep the
# original model, skeleton, lights and motion. Extend its vertex array.
vb = bytearray(s[v : m - 4])
for x, y, z in vs:
    vb += struct.pack(">6f", x, y, z, 0.0, 0.0, 1.0)
struct.pack_into(">H", vb, 0, (len(vb) - 4) // 4)
struct.pack_into(">H", vb, 4, first + len(vs))
vb += bytes.fromhex("000000ff")
assert len(vb) <= m - p, (len(vb), m - p)
out = bytearray(s)
out[p : p + len(vb)] = vb
# e0361 also stores the alternate Japanese mesh, unreachable in this scene.
# Keep this event the exact stock size. Reuse only unreferenced space inside
# that alternate model. Its object is not referenced by any node or scene.

unused = 0x2A994
assert [i for i in range(0, len(s) - 4, 4) if unused <= ptr(i) < 0x3E0FC] == [
    0x3E0B0,
    0x3E0B4,
    0x3E0CC,
]
polys = s[p : v - 4] + ps + bytes.fromhex("00ff0000")
assert unused + len(polys) < 0x3E0B0
struct.pack_into(">II", out, m, p + 0x8125FE60, unused + 0x8125FE60)
out[unused : unused + len(polys)] = polys
assert len(out) == len(s)

encoded = compress(bytes(out))
assert dec(encoded) == out
with args.output.open("xb") as stream:
    stream.write(encoded)
