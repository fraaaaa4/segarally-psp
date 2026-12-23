"""Data of our own making for the race test (tests/psp/race_test.c): a ring road with verges, banks, trees, boards, four box cars, a sky and a text layer.  No part of the game is in it.

    python tests/psp/make_data.py OUTDIR [big]        (big: more textures than the chip's memory holds, more polygons)
"""
import math
import os
import random
import struct
import sys

out = sys.argv[1]
big = "big" in sys.argv[2:]
os.makedirs(out + "/course", exist_ok=True)
random.seed(5)


def c555(r, g, b, a=1):
    return a << 15 | b << 10 | g << 5 | r


class Pack:
    def __init__(self, kind):
        self.kind, self.parts, self.tex, self.poly, self.vert, self.pix, self.clut = kind, [], [], [], [], b"", b""

    def texture(self, w, h, fn, pal):
        tw = 1 << max(3, math.ceil(math.log2(w)))
        th = 1 << math.ceil(math.log2(h))
        d = bytearray(tw * th // 2)
        for y in range(h):
            for x in range(w):
                v = fn(x, y)
                d[(y * tw + x) // 2] |= v << (4 * (x & 1))
        po, co = len(self.pix), len(self.clut)
        self.pix += bytes(d) + bytes(-len(d) % 16)
        self.clut += b"".join(struct.pack("<H", c) for c in (pal + [0] * 16)[:16])
        self.tex.append((w, h, tw, th, po, co))
        return len(self.tex) - 1

    def part(self, quads):
        """quads: (corners p0..p3, texture or -1, colour, key mode, one-sided, mesh)"""
        fv, fp, v = len(self.vert), len(self.poly), []
        for q in quads:
            i = len(v)
            v += q[0]
            fl = q[3] << 1 | (0x10 if q[4] else 0) | (8 << 5 if q[5] else 0)
            self.poly.append((fl, q[1] & 0xFFFF, q[2] | 0x8000, i, i + 1, i + 2, i + 3, i, i + 1, i + 2, i + 3, 0))
        self.vert += v
        self.parts.append((fv, fp, len(v), len(quads)))
        return len(self.parts) - 1

    def save(self, name, vis=b""):
        while self.kind == 0 and len(self.parts) < 128:
            self.parts.append((0, 0, 0, 0))
        po = 64
        to = po + 16 * len(self.parts)
        yo = to + 16 * len(self.tex)
        vo = yo + 24 * len(self.poly)
        so = vo + 12 * len(self.vert)
        xo = so + len(vis)
        xo += -xo % 16
        co = xo + len(self.pix)
        h = struct.pack("<4s10I", b"RCP1", len(self.parts), len(self.tex), len(self.poly), len(self.vert), po, to, yo, vo, so, len(vis)) + struct.pack("<I", self.kind)
        b = h + bytes(64 - len(h))
        b += b"".join(struct.pack("<IIHHI", *p, 0) for p in self.parts)
        b += b"".join(struct.pack("<4H2I", w, h2, tw, th, xo + p, co + c) for w, h2, tw, th, p, c in self.tex)
        b += b"".join(struct.pack("<12H", *p) for p in self.poly)
        b += b"".join(struct.pack("<3f", *p) for p in self.vert)
        b += vis
        b += bytes(xo - len(b)) + self.pix + self.clut
        open(f"{out}/course/{name}", "wb").write(b)
        print(name, len(self.parts), "parts", len(self.poly), "polygons", len(b), "bytes")


R, N = 420.0, 128


def at(a, r, y=0.0):
    a *= 2 * math.pi / N
    hill = 3.0 * math.sin(3 * a) + 1.5 * math.sin(7 * a)
    return (r * math.sin(a), hill + y, r * math.cos(a))


def ramp(a, b, n=15):
    return [0] + [c555(*(int(a[k] + (b[k] - a[k]) * i / (n - 1)) for k in range(3))) for i in range(n)]


course = Pack(0)
road = [course.texture(32, 32, lambda x, y, k=k: 1 + min(14, (random.randrange(5) + 5 + (6 if (x in (10, 11, 22, 23)) else 0) + k)), ramp((8, 6, 3), (27, 21, 13))) for k in range(3)]
grass = [course.texture(32, 32, lambda x, y: 1 + random.randrange(12), ramp(*c)) for c in (((3, 9, 2), (13, 22, 6)), ((9, 8, 3), (24, 20, 9)))]
rock = course.texture(48, 32, lambda x, y: 1 + min(14, abs((x * 7 + y * 5) % 23 - 11) + random.randrange(4)), ramp((7, 6, 6), (24, 21, 18)))
tree = course.texture(48, 64, lambda x, y: 0 if (abs(x - 24) > (y + 6) * 0.38 and y < 52) or (y >= 52 and abs(x - 24) > 3) else 1 + random.randrange(9), ramp((1, 5, 2), (9, 20, 6)))
board = course.texture(64, 24, lambda x, y: 2 if (x // 8 + y // 8) & 1 else 14, ramp((28, 3, 3), (31, 31, 31)))
for n in range(N):
    q = []
    for s in range(4):
        a0, a1 = n + s / 4, n + (s + 1) / 4
        for i in range(2):
            r0, r1 = R + 5 - 5 * i, R - 5 * i
            q.append(([at(a1, r0), at(a1, r1), at(a0, r1), at(a0, r0)], road[(n + s) % 3], 0, 3, 0, 0))
        for i in range(3):
            for side in (1, -1):
                r0, r1 = R + side * (5 + 9 * i), R + side * (14 + 9 * i)
                y0, y1 = 0.3 * i * i, 0.3 * (i + 1) ** 2
                q.append(([at(a1, r0, y0), at(a1, r1, y1), at(a0, r1, y1), at(a0, r0, y0)], grass[(n // 8 + i) % 2], 0, 3, 0, 0))
        q.append(([at(a1, R + 32, 9), at(a0, R + 32, 9), at(a0, R + 32, 2.5), at(a1, R + 32, 2.5)], rock, 0, 0, 0, 0))
    for s in range(3):
        for side in (1, -1):
            a, r = n + random.random(), R + side * (13 + 14 * random.random())
            h, w = 6 + 4 * random.random(), 5.0
            c = at(a, r, 1.0)
            da = w / R * N / (2 * math.pi)
            r1 = r + 0.1
            q.append(([at(a - da / 2, r, 1 + h), at(a + da / 2, r1, 1 + h), at(a + da / 2, r1, 0.4), at(a - da / 2, r, 0.4)], tree, 0, 1, 0, 0))
            t = [(c[0] - w / 2, c[1] + h, c[2]), (c[0] + w / 2, c[1] + h, c[2]), (c[0] + w / 2, c[1] - 1, c[2]), (c[0] - w / 2, c[1] - 1, c[2])]
            q.append((t, tree, 0, 1, 0, 0))
    if n % 4 == 0:
        q.append(([at(n, R + 12, 3), at(n + .8, R + 12, 3), at(n + .8, R + 12, 1), at(n, R + 12, 1)], board, 0, 1, 0, 0))
    if n % 16 == 0:   # a gate over the road, flat colours
        for a, b, y0, y1 in ((-7, -6, 6, 0), (6, 7, 6, 0), (-7, 7, 7, 6)):
            q.append(([at(n, R + a, y1 and y0 or y0), at(n, R + b, y0), at(n, R + b, y1), at(n, R + a, y1)], -1, c555(30, 24, 3), 1, 0, 0))
    course.part(q)
if big:
    many = [course.texture(64, 64, lambda x, y, k=k: 1 + (x * k + y * (k + 3)) // 16 % 14, ramp((k % 13, k % 7, k % 11), (31 - k % 9, 31 - k % 13, 31 - k % 5))) for k in range(260)]
    for i, (fl, t, *r) in enumerate(course.poly):
        if t in (grass[0], grass[1], rock):
            course.poly[i] = (fl, many[i % 260], *r)
lst = bytes([0]) + bytes((4 * k) & 0xFF for k in (0, 1, -1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12)) + b"\xff"
course.save("desert.rcp", b"".join(struct.pack("<I", 64) for _ in range(16)) + lst)

# ---- cars: a body of boxes, a brake light part, a shadow, a tyre
ob = Pack(1)


def box(x0, x1, y0, y1, z0, z1, col, dark):
    P = lambda x, y, z: (x, y, z)
    f = [([P(x0, y1, z1), P(x1, y1, z1), P(x1, y1, z0), P(x0, y1, z0)], col), ([P(x0, y1, z0), P(x1, y1, z0), P(x1, y0, z0), P(x0, y0, z0)], dark),
         ([P(x1, y1, z1), P(x0, y1, z1), P(x0, y0, z1), P(x1, y0, z1)], dark), ([P(x0, y1, z1), P(x0, y1, z0), P(x0, y0, z0), P(x0, y0, z1)], dark),
         ([P(x1, y1, z0), P(x1, y1, z1), P(x1, y0, z1), P(x1, y0, z0)], dark)]
    return [(p, -1, c, 0, 0, 0) for p, c in f]


livery = ob.texture(64, 32, lambda x, y: 2 if y < 10 else 6 if y < 13 else 14, [0] + [c555(*c) for c in ((2, 4, 20), (4, 6, 26), (31, 31, 31), (28, 28, 28), (31, 6, 4), (29, 8, 4), (3, 18, 6), (4, 20, 8), (31, 26, 4), (30, 25, 6), (31, 31, 31), (30, 30, 30), (31, 31, 31), (29, 29, 30))])
types = []
wheels = [(-0.75, 0.0, 1.25), (0.75, 0.0, 1.25), (-0.75, 0.0, -1.2), (0.75, 0.0, -1.2)]
tyre = ob.part([([(-.12, .3 * math.cos(a), .3 * math.sin(a)), (.12, .3 * math.cos(a), .3 * math.sin(a)), (.12, .3 * math.cos(b), .3 * math.sin(b)), (-.12, .3 * math.cos(b), .3 * math.sin(b))], -1, c555(5, 5, 5) if i & 1 else c555(9, 9, 9), 0, 0, 0)
                for i in range(8) for a, b in [(i * math.pi / 4, (i + 1) * math.pi / 4)]] + [([(-.12, .3, 0), (-.12, 0, .3), (-.12, -.3, 0), (-.12, 0, -.3)], -1, c555(24, 24, 24), 0, 0, 0), ([(.12, .3, 0), (.12, 0, .3), (.12, -.3, 0), (.12, 0, -.3)], -1, c555(24, 24, 24), 0, 0, 0)])
shadow = ob.part([([(-1, 0, 2.2), (1, 0, 2.2), (1, 0, -2.1), (-1, 0, -2.1)], -1, c555(0, 0, 0), 3, 0, 1)])
for col, dark in ((c555(28, 28, 28), c555(20, 20, 22)), (c555(29, 5, 5), c555(20, 3, 3)), (c555(5, 10, 28), c555(3, 6, 19)), (c555(28, 25, 4), c555(20, 17, 3))):
    b = box(-.85, .85, .05, .62, -2.0, 2.05, col, dark) + box(-.7, .7, .62, 1.15, -1.3, .7, dark, c555(4, 6, 9))
    b.append(([(-.86, .6, -1.9), (-.86, .6, 1.9), (-.86, .1, 1.9), (-.86, .1, -1.9)], livery, 0, 0, 0, 0))
    b.append(([(.86, .6, -1.9), (.86, .6, 1.9), (.86, .1, 1.9), (.86, .1, -1.9)], livery, 0, 0, 0, 0))
    body = ob.part(b)
    br = [ob.part([([(s * .75, .5, -2.02), (s * .45, .5, -2.02), (s * .45, .36, -2.02), (s * .75, .36, -2.02)], -1, c, 1, 0, 0) for s in (-1, 1)]) for c in (c555(14, 2, 2), c555(31, 6, 4))]
    types.append(struct.pack("<8h12f", body, shadow, br[0], br[1], tyre, tyre, tyre, tyre, *(v for w in wheels for v in w)) * 4)
needle = ob.part([([(-.06, 0, 0), (.06, 0, 0), (.02, 1.1, 0), (-.02, 1.1, 0)], -1, c555(31, 4, 2), 0, 0, 0)])
person = ob.texture(16, 32, lambda x, y: 0 if (y < 8 and abs(x - 8) > 3) or (y >= 8 and abs(x - 8) > 5) else (12 if y < 8 else 3 if y < 20 else 7), [0] + [c555(4 + k, 6 + k, 28 - k) for k in range(8)] + [c555(30, 22, 16)] * 7)
man = ob.part([([(-.4, 1.8, 0), (.4, 1.8, 0), (.4, 0, 0), (-.4, 0, 0)], person, 0, 1, 0, 0)])
if big:
    for k in range(900):
        ob.texture(64, 64, lambda x, y, k=k: (x ^ y ^ k) & 15, ramp((k % 13, 3, k % 11), (31, 31 - k % 13, 31)))
ob.save("object.rcp")
open(out + "/course/cars.dat", "wb").write((struct.pack("<4sI3f3f", b"CAR1", len(types), 112, 128, 200, 0.28, 0.2, 0.3) + bytes(64))[:64] + b"".join(types))
open(out + "/course/test_parts.txt", "w").write(f"{needle} {man}\n")

# ---- sky: hills and clouds, 1024 x 512
pal = [c555(*(int(a + (b - a) * i / 127) for a, b in ((6, 27), (12, 28), (27, 31)))) for i in range(128)] + [c555(*(int(a + (b - a) * i / 127) for a, b in ((4, 18), (7, 17), (4, 9)))) for i in range(128)]
img = [bytearray(512 * 512), bytearray(512 * 512)]
for y in range(512):
    for x in range(1024):
        w = 2 * math.pi * x / 1024
        ridge = 268 + 14 * math.sin(3 * w) + 8 * math.sin(8 * w + 1) + 4 * math.sin(21 * w)
        if y > ridge:
            v = 128 + min(127, int((y - ridge) * 1.5) + random.randrange(9))
        else:
            cl = math.sin(5 * w + y * .03) * math.sin(3 * w + 2) + .6 * math.sin(11 * w - y * .06)
            v = max(0, min(127, int(y * .30 + (45 * max(0, cl) if y < 240 else 0))))
        img[x >> 9][y * 512 + (x & 511)] = v
h = bytearray(64)
h[:4] = b"RBG1"
struct.pack_into("<4f", h, 0x10, 0.0, 156.0, 1024 / 65536.0, 1.0)
struct.pack_into("<I", h, 0x28, c555(10, 14, 28))
struct.pack_into("<3I", h, 0x2C, 64, 64 + 512, 64 + 512 + 512 * 512)
open(out + "/course/desert.rbg", "wb").write(bytes(h) + b"".join(struct.pack("<H", c) for c in pal) + bytes(img[0]) + bytes(img[1]))

# ---- the text layers: an atlas of 768 cells, letters from the pause menu's font at 8 x 8
hud = bytearray(256 * 192)
font = open("src/race_art.h").read()
rows = [tuple(float(v) for v in l.strip(" {},\n").replace("f", "").split(",")) for l in font.split("art_letter")[1].split("= {")[1].split("\n", 1)[1].split("};")[0].strip().split("\n")]
art = open("src/race_art.bin", "rb").read()
for g, (x, y, w, adv) in enumerate(rows, 1):
    for cy in range(8):
        for cx in range(8):
            c = art[4 * art[1024 + int(y + 2 + (cy + .5) * 12 / 8) * 512 + int(x + (cx + .5) * w / 8)]:][:4]
            hud[((g // 32) * 8 + cy) * 256 + (g % 32) * 8 + cx] = 0 if c[3] < 128 or c[1] < 120 else 1 + cy
clut = b""
for p in range(8):
    top, bot = ((31, 31, 31), (22, 24, 31)) if p == 0 else ((31, 30, 4), (31, 8, 2)) if p == 1 else ((31, 10, 8), (26, 2, 2))
    c = [0] + [c555(*(int(top[k] + (bot[k] - top[k]) * i / 7) for k in range(3))) for i in range(8)]
    clut += b"".join(struct.pack("<H", v) for v in c + [0] * (256 - len(c)))
open(out + "/course/hud.dat", "wb").write(b"HUD1" + bytes(8) + bytes(hud) + clut)
