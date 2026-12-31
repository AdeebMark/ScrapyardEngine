# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Makes our vehicle Spectre from nothing but this file (and the building blocks in trapper.py): data/cars/spectre/body.obj, shot.obj and paint.dds. A white two-seat sports car of the sixties with two blue stripes from nose to tail, as the vehicle was in the old games,
and armed for the arena: the roof is off, the headlamps stand up, the guns sit in the front fenders, a steel lip and a ram bar in front, a roll hoop, pipes along the sills, a ghost on each door. The special weapon is that ghost.
x across, y ahead, z up, in the game's units, sized for the base esport (Kamikaze), whose guns and wheels it keeps.
  python tools/cars/spectre.py [OUTDIR]"""
import math, os, random, sys
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont
import trapper as K
from trapper import add, sub, mul, dot, normal, face, flat, box, tube, lathe, both, in_tile, new, ball, grain, laid, seam, rivets, noise, tint
HUB_F, HUB_R, HUB_Z, ARCH_F, ARCH_R = 4.635, -3.99, -1.03, 1.42, 1.5      # the base's wheels: radius 1.2, middle at x 2.82 in front, 3.31 behind
SIDE_Y, SIDE_Z, X_, LOW_Z = (-7.55, 7.75), (-1.9, 2.4), (-3.85, 3.85), (-1.9, 1.3)

# ---- places on the paint, 46 points to a unit
K.T = T = dict(side=(0, 0, 704, 198), top=(0, 198, 704, 354), front=(0, 552, 354, 148), rear=(354, 552, 354, 148), white=(708, 0, 316, 160), steel=(708, 160, 192, 192), dark=(900, 160, 124, 128), chrome=(900, 288, 124, 64), blue=(708, 352, 128, 96), trim=(836, 352, 188, 160), glass=(708, 448, 128, 104),
               dash=(708, 552, 260, 80), lamp=(836, 512, 40, 40), red=(880, 512, 40, 40), mesh=(924, 512, 100, 40), plate=(708, 632, 190, 68), rubber=(900, 632, 68, 68), sheet=(0, 700, 512, 324), face=(512, 700, 256, 256), bone=(768, 700, 128, 128), glow=(896, 700, 64, 64), tatter=(768, 828, 256, 196), pipe=(968, 552, 56, 148))

def curve(y, points):
    """a soft line through (y, value) points, without overshoot"""
    points = sorted(points)
    if y <= points[0][0]: return points[0][1]
    if y >= points[-1][0]: return points[-1][1]
    i = next(k for k in range(len(points) - 1) if points[k + 1][0] >= y); (a, va), (b, vb) = points[i], points[i + 1]; d = (vb - va) / (b - a)
    def slope(k):
        if k == 0 or k == len(points) - 1: return (d if k in (i, i + 1) else 0)
        l = (points[k][1] - points[k - 1][1]) / (points[k][0] - points[k - 1][0]); r = (points[k + 1][1] - points[k][1]) / (points[k + 1][0] - points[k][0]); return 0 if l * r <= 0 else 2 * l * r / (l + r)
    t = (y - a) / (b - a); h = b - a; return va * (1 + 2 * t) * (1 - t) ** 2 + slope(i) * h * t * (1 - t) ** 2 + vb * t * t * (3 - 2 * t) + slope(i + 1) * h * t * t * (t - 1)
WIDE = [(-7.35, 2.8), (-6.6, 3.28), (-5.5, 3.68), (-4, 3.84), (-2.6, 3.6), (-1.2, 3.22), (.6, 3.12), (2.4, 3.2), (4.6, 3.44), (5.9, 3.34), (6.9, 2.92), (7.6, 2.3)]
MIDDLE = [(-7.35, .66), (-6.6, .84), (-5, .96), (-2, 1.02), (1.8, 1.04), (4, .92), (5.8, .62), (7, .2), (7.6, -.08)]
FENDER = [(-7.35, .66), (-6.6, .92), (-5.4, 1.2), (-4.1, 1.32), (-2.8, 1.16), (-1.4, .94), (0, .86), (1.6, .88), (3, .98), (4.7, 1.02), (6, .7), (7, .24), (7.6, -.08)]
CREASE = [(-7.35, .2), (-5.6, .42), (-4, .6), (-2.2, .3), (0, .12), (2.6, .2), (4.6, .52), (6, .22), (7, -.08), (7.6, -.24)]
SILL = [(-7.35, -.7), (-6.6, -1.1), (-5.6, -1.4), (-3, -1.55), (3, -1.55), (6, -1.48), (7, -1.2), (7.6, -.86)]
def edge(y):
    z = curve(y, SILL)
    for hub, r in ((HUB_F, ARCH_F), (HUB_R, ARCH_R)):
        if abs(y - hub) < r: z = max(z, HUB_Z + math.sqrt(r * r - (y - hub) ** 2))
    return z
def section(y):
    w, m, f, c, l = (curve(y, p) for p in (WIDE, MIDDLE, FENDER, CREASE, SILL)); l = edge(y); c = max(c, l + .1); bulge = .13 * max(0, min(1, (y - 1.9) / 1.2)) * max(0, min(1, (7 - y) / 2))
    q = [(0, m + bulge), (.17 * w, m + bulge), (.25 * w, m + bulge * .75), (.32 * w, m), (.55 * w, m - .05 + (f - m) * .12), (.70 * w, m + (f - m) * .55), (.80 * w, f - .03), (.87 * w, f), (.935 * w, f - .09 - (f - c) * .1), (.985 * w, c + (f - c) * .38), (w, c), (w - .07, c - .1)]
    return [(x, y, z) for x, z in q + [(w - .09, c - .1 + (l - c + .1) * .38), (w - .13, c - .1 + (l - c + .1) * .75), (w - .24, l)]]
def shell(p, smooth=True):
    n = normal(p); pl = lambda name, a, b, A, B: [in_tile(name, (q[a] - A[0]) / (A[1] - A[0]), 1 - (q[b] - B[0]) / (B[1] - B[0]), 1) for q in p]
    if abs(n[0]) > .62: face(p, pl('side', 1, 2, SIDE_Y, SIDE_Z), smooth)
    elif n[2] > .42: face(p, [in_tile('top', (q[1] - SIDE_Y[0]) / (SIDE_Y[1] - SIDE_Y[0]), (q[0] - X_[0]) / (X_[1] - X_[0]), 1) for q in p], smooth)
    elif n[2] < -.7: flat(p, 'dark', smooth=smooth)
    elif n[1] > 0: face(p, pl('front', 0, 2, X_, LOW_Z), smooth)
    else: face(p, pl('rear', 0, 2, X_, LOW_Z), smooth)
IN_F, IN_R, FLOOR = 1.72, -1.78, -1.3      # the open cockpit
ARC = 9      # steps of a wheel arch. The whole body has to stay near 6000 triangles: with 7000 the title lost wheels and shadows of opponents
def stations():
    y = {-7.35, -7.1, -6.75, -6.35, -5.95, IN_R, -1.2, -.6, 0, .6, 1.2, IN_F, 2.2, 2.7, 6.25, 6.6, 6.95, 7.25, 7.45, 7.6}
    for hub, r in ((HUB_F, ARCH_F), (HUB_R, ARCH_R)):
        a0 = math.asin(.5 / r); y |= {round(hub + r * math.cos(-a0 + (math.pi + 2 * a0) * k / ARC), 3) for k in range(ARC + 1)}
    return sorted(y)
def body():
    new(); Y = stations(); rows = [section(y) for y in Y]
    for a, b in zip(rows, rows[1:]):
        mid = (a[0][1] + b[0][1]) / 2; first = 5 if IN_R < mid < IN_F else 0
        for k in range(first, len(a) - 1): p = [a[k], a[k + 1], b[k + 1], b[k]]; shell(p if normal(p)[2] + normal(p)[0] * (1 if k > 6 else 0) > 0 else p[::-1])
    n = len(K.faces) - sum(1 for f in K.faces if f[2] < K.group)      # its mirror picture, soft over the middle line
    for p, uv, g, s in K.faces[-n:]:
        q = [(-x, y, z) for x, y, z in p][::-1]; shell(q)
    for i, s in ((0, -1), (-1, 1)):      # nose and tail
        r = rows[i]; new(); p = [(x, y, z) for x, y, z in r] + [(-x, y, z) for x, y, z in r[:0:-1]]; c = (0, r[0][1] + s * .1, sum(q[2] for q in p) / len(p))
        for k in range(len(p)): t = [c, p[k], p[(k + 1) % len(p)]]; shell(t if normal(t)[1] * s > 0 else t[::-1], False)
    def well(hub, r):      # the arch: a lip outside, a dark inside
        new(); a0 = math.asin(.5 / r); A = [-a0 + (math.pi + 2 * a0) * k / ARC for k in range(ARC + 1)]; at = lambda a, x, e: (x, hub + (r + e) * math.cos(a), HUB_Z + (r + e) * math.sin(a)); X = lambda a: curve(hub + r * math.cos(a), WIDE)
        for a, b in zip(A, A[1:]):
            q = [at(a, 1.5, 0), at(a, X(a) - .2, 0), at(b, X(b) - .2, 0), at(b, 1.5, 0)]; m = (0, hub, HUB_Z); flat(q if dot(normal(q), sub(m, (0,) + q[0][1:])) > 0 else q[::-1], 'dark')
            q = [at(a, 1.5, 0), at(b, 1.5, 0), (1.5, hub, HUB_Z - .5)]; flat(q if normal(q)[0] > 0 else q[::-1], 'dark')
            l = [(X, .02, -.26), (X, .02, .05), (X, .15, .05), (X, .2, -.1)]; thin = lambda a: min(1, .12 + 1.5 * min(a - A[0], A[-1] - a)); ring = lambda a: [at(a, X(a) + o * thin(a), e * thin(a)) for _, e, o in l]; P, Q = ring(a), ring(b)
            for k in range(3): q = [P[k], P[k + 1], Q[k + 1], Q[k]]; n = normal(q); flat(q if n[0] > 0 or (k == 0 and dot(n, (0, math.cos(a), math.sin(a))) < 0) else q[::-1], 'white', smooth=True)
    both(lambda: (well(HUB_F, ARCH_F), well(HUB_R, ARCH_R)))
    flat([(-2.9, -6.6, -1.2), (-2.9, 6.9, -1.3), (2.9, 6.9, -1.3), (2.9, -6.6, -1.2)], 'dark')
def cockpit():
    top = lambda y: section(y)[5]; Y = [IN_R, -1.2, -.6, 0, .6, 1.2, IN_F]
    def side():
        new(); inn = 2.05
        for a, b in zip(Y, Y[1:]):
            A, B = top(a), top(b); q = [A, B, (inn, b, FLOOR), (inn, a, FLOOR)]; flat(q if normal(q)[0] < 0 else q[::-1], 'trim')
        tube([add(top(y), (.02, 0, .01)) for y in Y], .07, 'trim', 6)
        for y0, y1, x in ((-1.35, 0.35, 1.38),):      # the seat
            box((x - .68, y0, FLOOR), (x + .68, y1, FLOOR + .3), 'trim', .1)
        f = lambda p: (p[0], p[1] - (p[2] + 1) * .14, p[2]); box((.72, -1.5, -1.1), (2.02, -1.2, .75), 'trim', .12, frame=f); box((1.0, -1.52, .75), (1.76, -1.26, 1.12), 'trim', .1, frame=f)
        for x in (.9, 1.85): box((x - .06, -1.52, .2), (x + .06, -1.16, .72), 'blue', 0, frame=f)
    both(side); new(); flat([(-2.1, IN_R, FLOOR), (2.1, IN_R, FLOOR), (2.1, IN_F, FLOOR), (-2.1, IN_F, FLOOR)], 'dark'); w0, w1 = top(IN_R), top(IN_F)
    flat([(-w1[0], IN_F, 1.0), (w1[0], IN_F, 1.0), (2.05, IN_F, FLOOR), (-2.05, IN_F, FLOOR)][::1] if normal([(-1, 0, 1), (1, 0, 1), (1, 0, 0)])[1] < 0 else [(-2.05, IN_F, FLOOR), (2.05, IN_F, FLOOR), (w1[0], IN_F, 1.0), (-w1[0], IN_F, 1.0)], 'dark')
    box((-.3, IN_R, FLOOR), (.3, IN_F, -.55), 'trim', .1); tube([(0, .1, -.55), (0, .28, -.05)], .045, 'chrome', 6); ball((0, .3, .02), (.11, .11, .11), 'blue', 8, 6)
    new(); q = [(-2.2, 1.18, .28), (2.2, 1.18, .28), (2.2, 1.32, .92), (-2.2, 1.32, .92)]; face(q, [in_tile('dash', a, b) for a, b in ((0, 1), (1, 1), (1, 0), (0, 0))], False)      # the dials
    flat([(-2.24, 1.32, .92), (2.24, 1.32, .92), (2.24, IN_F + .06, 1.06), (-2.24, IN_F + .06, 1.06)], 'trim'); flat([(-2.2, IN_F, .2), (2.2, IN_F, .2), (2.2, 1.18, .28), (-2.2, 1.18, .28)], 'dark')
def screen():
    """the frame of the wind screen, without glass: driver and companion are seen from everywhere"""
    lo, hi = (2.18, 1.98, .98), (1.72, .72, 2.18); rail = [(x, .72 + .12 * (1 - (x / 1.72) ** 2), 2.18 + .07 * (1 - (x / 1.72) ** 2)) for x in (-1.72, -1.1, -.4, .4, 1.1, 1.72)]
    both(lambda: (tube([lo, tuple((a + b) / 2 + c for a, b, c in zip(lo, hi, (.03, .02, .05))), hi], [.12, .1, .09], 'white', 8), tube([(2.3, 1.55, .98), (1.95, 1.2, 1.55)], .045, 'chrome', 6)))
    tube(rail, .1, 'white', 6); tube([(-2.18, 1.98, 1.04), (-1.2, 2.3, 1.12), (0, 2.42, 1.16), (1.2, 2.3, 1.12), (2.18, 1.98, 1.04)], .07, 'chrome', 6)
    box((-.26, .74, 1.93), (.26, .8, 2.1), 'dark', 0); both(lambda: (tube([(2.62, 1.2, .95), (2.85, 1.15, 1.2)], .04, 'chrome', 5), lathe([(0, .1), (.2, .06), (.2, -.03), (0, -.04)], 10, lambda r, h, a: (2.95 + r * math.cos(a), 1.12 - h, 1.32 + .8 * r * math.sin(a)), lambda i, s, t: in_tile('chrome', t, (i + s) / 3))))
BACK = [(-1.78, 2.22, 2.24), (-2.3, 2.24, 2.27), (-2.9, 2.18, 2.2), (-3.5, 2.05, 2.03), (-4.1, 1.85, 1.82), (-4.7, 1.58, 1.6), (-5.3, 1.24, 1.38), (-5.9, .84, 1.17), (-6.45, .4, .95)]      # y, half width at the foot, height: the back slopes to a point, the window parted in the middle
def back():
    new(); rows = []
    for y, w, z in BACK:
        s = section(y); foot = next((a[2] + (b[2] - a[2]) * (w - a[0]) / (b[0] - a[0]) for a, b in zip(s, s[1:]) if a[0] <= w <= b[0]), .9) - .06; h = z - foot; rows.append([(0, y, z), (.035 * w, y, z + .02), (.4 * w, y, z - .04 * h), (.62 * w, y, z - .12 * h), (.76 * w, y, z - .28 * h), (.86 * w, y, z - .55 * h), (w, y, foot)])
    n0 = len(K.faces)
    for a, b in zip(rows, rows[1:]):
        for k in range(6): p = [a[k], a[k + 1], b[k + 1], b[k]]; shell(p if normal(p)[2] > 0 else p[::-1])
    for p, *_ in K.faces[n0:]: shell([(-x, y, z) for x, y, z in p][::-1])
    r = rows[0]; new(); ring = [r[-1]] + r[-2:0:-1] + [(-x, y, z) for x, y, z in r[1:]]; inner = [(x * .87, y, 1.0 + (z - 1.0) * .86 if z > 1.1 else z) for x, y, z in ring]
    for i in range(len(ring) - 1): p = [ring[i], ring[i + 1], inner[i + 1], inner[i]]; flat(p if normal(p)[1] > 0 else p[::-1], 'white')
    wall = [(x, y - .22, z) for x, y, z in inner]      # the bulkhead behind the seats, a step inside the hoop
    for i in range(len(inner) - 1): p = [inner[i], inner[i + 1], wall[i + 1], wall[i]]; c = (0, p[0][1], 1.2); flat(p if dot(normal(p), sub(c, p[0])) > 0 else p[::-1], 'dark')
    y = IN_R - .22; low = [(2.05, y, FLOOR), (-2.05, y, FLOOR)]; p = wall + low[::-1]; c = (0, y, .6)
    for i in range(len(p)): t = [c, p[i], p[(i + 1) % len(p)]]; flat(t if normal(t)[1] > 0 else t[::-1], 'dark')
    for z in (1.35, 1.7): tube([(-1.8 + (z - 1.35) * .5, y + .06, z), (1.8 - (z - 1.35) * .5, y + .06, z)], .05, 'steel', 6)      # a grid before it
    for x in (-1.2, -.4, .4, 1.2): tube([(x, y + .06, .9), (x, y + .06, 1.95)], .045, 'steel', 5)
def lamps():
    """the headlamps, turned up out of the nose as that car had them: two in each"""
    new(); m = 2.0; rows = []
    for y, w, hi in ((5.35, .5, .62), (5.85, .62, .74), (6.6, .7, .77), (7.12, .7, .72)):      # a pod that grows out of the wing, round at the shoulders
        lo = -.12 if y > 6 else .2; rows.append([(m + w * c, y, lo + (hi - lo) * h) for c, h in ((1, 0), (1, .62), (.93, .86), (.72, .98), (.3, 1.02), (-.3, 1.02), (-.72, .98), (-.93, .86), (-1, .62), (-1, 0))])
    for a, b in zip(rows, rows[1:]):
        for k in range(9): p = [a[k], a[k + 1], b[k + 1], b[k]]; c = mul(tuple(map(sum, zip(*p))), .25); flat(p if dot(normal(p), sub(c, (m, c[1], .1))) > 0 else p[::-1], 'white', smooth=True)
    r = rows[-1]; new(); flat(r if normal(r[:3])[1] > 0 else r[::-1], 'chrome')
    for x, y in ((1.7, 7.14), (2.3, 7.14)):
        c = (x, y, .37); lathe([(.29, 0), (.3, .1), (.25, .12)], 11, lambda r, h, a, c=c: (c[0] + r * math.cos(a), c[1] + h, c[2] + r * math.sin(a)), lambda i, s, t: in_tile('chrome', t, (i + s) / 2)); q = [.25, .15, 0]
        lathe([(.25, .1), (.15, .15), (0, .17)], 11, lambda r, h, a, c=c: (c[0] + r * math.cos(a), c[1] + h, c[2] + r * math.sin(a)), lambda i, s, t: in_tile('lamp', .5 + 1.9 * q[i + s] * math.cos(2 * math.pi * t), .5 + 1.9 * q[i + s] * math.sin(2 * math.pi * t)))
def tail():
    for x in (1.34, 2.14):
        c = (x, -7.42, .22); lathe([(.33, .06), (.34, -.06), (.28, -.1)], 11, lambda r, h, a, c=c: (c[0] + r * math.cos(a), c[1] + h, c[2] + r * math.sin(a)), lambda i, s, t: in_tile('chrome', t, (i + s) / 2)); q = [.28, .16, 0]
        lathe([(.28, -.08), (.16, -.13), (0, -.15)], 11, lambda r, h, a, c=c: (c[0] + r * math.cos(a), c[1] + h, c[2] + r * math.sin(a)), lambda i, s, t: in_tile('red', .5 + 1.7 * q[i + s] * math.cos(2 * math.pi * t), .5 + 1.7 * q[i + s] * math.sin(2 * math.pi * t)))
    tube([(.75, -7.5, -.42), (1.6, -7.58, -.42), (2.5, -7.5, -.38), (3.12, -7.05, -.28), (3.42, -6.5, -.18)], [.1, .13, .13, .12, .06], 'chrome', 8); box((1.15, -7.55, -.78), (1.32, -7.3, -.35), 'steel', 0)
    tube([(2.3, -5.9, -1.35), (2.38, -6.8, -1.06), (2.38, -7.58, -1.02)], [.2, .21, .23], 'pipe', 10, False); lathe([(.23, .04), (.23, 0), (.16, -.02), (0, .02)], 10, lambda r, h, a: (2.38 + r * math.cos(a), -7.62 + h, -1.02 + r * math.sin(a)), lambda i, s, t: in_tile('dark', t, (i + s) / 3))
def sides():
    """the pipe along the sill, the slits behind the front wheel, the housing out of which the gun looks"""
    tube([(3.0, 3.05, -1.0), (3.28, 2.6, -1.32), (3.34, 1.9, -1.42), (3.36, -1.2, -1.42), (3.42, -2.05, -1.4), (3.62, -2.35, -1.36)], [.13, .2, .23, .23, .19, .17], 'pipe', 7); [box((3.2, y - .07, -1.7), (3.62, y + .07, -1.14), 'steel', 0) for y in (1.6, -.95)]
    for k in range(3): y = 2.72 - .34 * k; x = curve(y, WIDE); box((x - .16, y - .1, -.86), (x + .02, y + .02, -.12), 'dark', 0, frame=lambda p: (p[0], p[1] + (p[2] + .5) * .2, p[2]))
    x = 3.17; Z = .84; new(); S = [(2.75, 2.72, 3.3, .8, .86), (3.1, 2.68, 3.62, .5, 1.3), (4.42, 2.72, 3.58, .5, 1.28), (5.0, 2.86, 3.45, .5, 1.12)]      # y, x from, to, z from, to
    A = [[(a, y, lo), (a, y, hi - .14), (a + .14, y, hi), (b - .14, y, hi), (b, y, hi - .14), (b, y, lo)] for y, a, b, lo, hi in S]
    for a, b in zip(A, A[1:]):
        for k in range(5): p = [a[k], a[k + 1], b[k + 1], b[k]]; m = mul(tuple(map(sum, zip(*p))), .25); p = p if dot(normal(p), sub(m, (x, m[1], .7))) > 0 else p[::-1]; flat(p, 'white')
    flat(A[-1] if normal(A[-1])[1] > 0 else A[-1][::-1], 'steel'); lathe([(.27, -.03), (.27, .16), (.17, .2)], 9, lambda r, h, a: (x + r * math.cos(a), 5.0 + h, Z + r * math.sin(a)), lambda i, s, t: in_tile('steel', t, (i + s) / 3)); tube([(x, 5.0, Z), (x, 6.2, Z)], .1, 'dark', 8, False)
    lathe([(.13, -.06), (.2, -.06), (.2, .06), (.13, .06)], 9, lambda r, h, a: (x + r * math.cos(a), 5.75 + h, Z + r * math.sin(a)), lambda i, s, t: in_tile('steel', t, (i + s) / 4)); box((x - .05, 5.69, .3), (x + .05, 5.81, .68), 'steel', 0)
def armour():
    """in front: a steel lip under the nose, teeth in the air intake, a ram bar"""
    P = [(0, 7.62, 0, 1), (.8, 7.61, .05, 1), (1.5, 7.56, .15, 1), (2.05, 7.42, .4, .92), (2.42, 7.16, .65, .76), (2.68, 6.85, .85, .53), (2.86, 6.5, .95, .31), (2.98, 6.12, .99, .1)]; new(); rows = []      # along the nose's lower edge, in one piece with it: a skirt, then a blade of steel
    for x, y, ox, oy in P: z = curve(y, SILL); low = -1.66 - .04 * oy; rows.append([(x + ox * o, y + oy * o, h) for o, h in ((-.03, z + .1), (.05, z + .3 * (low - z)), (.1, z + .72 * (low - z)), (.24, low + .07), (.24, low), (-.55, low + .03))])
    for s in (1, -1):
        for i, (a, b) in enumerate(zip(rows, rows[1:])):
            for k in range(5):
                q = [(s * c[0], c[1], c[2]) for c in (a[k], a[k + 1], b[k + 1], b[k])]; n = normal(q); o = (s * P[i][2], P[i][3], .6 if k == 2 else -5 if k == 4 else 0); flat(q if dot(n, o) > 0 else q[::-1], ('white', 'white', 'steel', 'steel', 'dark')[k], smooth=k < 2)
        q = [(s * c[0], c[1], c[2]) for c in rows[-1]]; flat(q if normal(q)[1] < 0 else q[::-1], 'dark')
    tube([(-2.5, 7.42, -.62), (-1.7, 7.84, -.6), (-.6, 8.0, -.6), (.6, 8.0, -.6), (1.7, 7.84, -.6), (2.5, 7.42, -.62)], .13, 'chrome', 6); both(lambda: (tube([(1.1, 7.95, -.6), (1.1, 7.8, -1.2)], .09, 'chrome', 6), tube([(1.1, 7.95, -.6), (1.1, 7.35, -.3)], .09, 'chrome', 6)))
    for k in range(-3, 4): x = k * .5; box((x - .06, 7.6, -.98), (x + .06, 7.76 - abs(k) * .02, -.42), 'chrome', 0)
    both(lambda: [box((x - .03, y, z), (x + .03, y + .5, z + .06), 'dark', 0, frame=lambda p: (p[0], p[1], p[2])) for x, y, z in ((.95, 3.0, 1.0), (1.1, 3.0, 1.0), (1.25, 3.0, 1.0))])
    ball((0, 7.02, .3), (.11, .3, .16), 'chrome', 8, 5); tube([(0, 6.9, .32), (0, 6.5, .52)], [.1, 0], 'chrome', 6)      # a small ghost of chrome on the nose
def ghost():
    """the special weapon: a ghost that flies head first, arms ahead, a tail and rags behind it; about 10 long"""
    new(); n = 16; rows = []; S = [(3.05, 0, 0), (2.95, .42, .1), (2.6, .82, .1), (2.05, 1.04, .08), (1.45, 1.0, .0), (.95, .86, -.06), (.5, 1.12, -.1), (-.2, 1.42, -.12), (-1.0, 1.5, -.05), (-1.9, 1.36, .08), (-2.8, 1.1, .26), (-3.7, .8, .3), (-4.6, .52, .12), (-5.5, .28, -.12), (-6.4, 0, -.1)]
    for i, (y, r, up) in enumerate(S):      # it narrows to a tail with a swing in it: closed, for it is seen from behind
        fold = .16 * max(0, min(1, (1 - y) / 4)); side = .5 * math.sin(max(0, -y - 1.5) * 1.15); rows.append([(side + r * (1 + fold * math.cos(8 * a + y)) * math.cos(a) * 1.02, y, up + r * .9 * (1 + fold * math.cos(8 * a + y)) * math.sin(a)) for k in range(n) for a in [2 * math.pi * k / n]])
    for i, (a, b) in enumerate(zip(rows, rows[1:])):
        mid = mul(tuple(map(sum, zip(*(a + b)))), 1 / (2 * n))
        for k in range(n):
            j = (k + 1) % n; q = [(a[k], k, i), (b[k], k, i + 1), (b[j], k + 1, i + 1), (a[j], k + 1, i)]; q = [x for x in q if not (S[x[2]][1] == 0 and x[1] == k + 1)]; p = [x[0] for x in q]; uv = [in_tile('sheet', k_ / n, i_ / (len(S) - 1)) for _, k_, i_ in q]
            m = mul(tuple(map(sum, zip(*p))), 1 / len(p)); ok = dot(normal(p), sub(m, (mid[0], m[1] - .3 if i < 2 else m[1], mid[2]))) > 0; face(p if ok else p[::-1], uv if ok else uv[::-1])
    for k in range(7):      # rags about the tail
        a = 2 * math.pi * k / 7 + .3; c, z = math.cos(a), math.sin(a); l = 1.5 + .9 * (k * 3 % 4) / 3; tube([(1.15 * c, -1.7, .05 + z), (1.42 * c, -2.9, .2 + 1.28 * z), (1.2 * c, -2.9 - l, .35 + 1.1 * z)], [.3, .2, 0], 'tatter', 5)
    both(lambda: (ball((.4, 2.66, .5), (.27, .22, .3), 'dark', 10, 6), ball((.42, 2.8, .56), (.12, .12, .13), 'glow', 8, 5))); ball((0, 2.82, -.28), (.3, .24, .42), 'dark', 10, 6)      # eyes that glow, a mouth that wails
    for s in (-1, 1): tube([(s * .2, 2.78, .82), (s * .62, 2.62, .98)], [.08, .05], 'bone', 5)
    def arm():
        tube([(.95, .2, .05), (1.5, .9, .1), (1.7, 1.9, .2), (1.45, 2.8, .3)], [.42, .4, .3, .2], 'tatter', 8); ball((1.4, 3.0, .32), (.2, .3, .13), 'bone', 8, 4)
        for a in (-.17, -.03, .11, .24): tube([(1.4 + a, 3.15, .34), (1.4 + a * 1.5, 3.55, .4), (1.4 + a * 1.6, 3.85, .22)], [.065, .055, .012], 'bone', 5)
    both(arm)
def build(): body(); cockpit(); screen(); back(); both(lamps); both(tail); both(sides); armour()

# ---- the paint: drawn twice as large (tools/dev/car_model.py makes the large one from that)
Z, S = K.Z, K.S; WHITE, BLUE = (208, 212, 216), (24, 58, 142)
def coat(w, h, base, seed, wear=.5):
    """enamel: nearly even, small chips down to the grey metal, fine scratches"""
    a = grain(w, h, seed, ((150, .6), (40, .4))); im = tint(a, tuple(int(c * .9) for c in base), tuple(min(255, int(c * 1.08)) for c in base)); shine = a.point(lambda v: 150 + v // 5); r = random.Random(seed); cut = int(255 * (1 - .2 * wear))
    m = grain(w, h, seed + 5, ((70, .4), (12, .35), (4, .25))).point(lambda v: max(0, min(255, (v - cut + 22) * 10))); laid(im, tuple(int(c * .55) for c in base), m.filter(ImageFilter.MaxFilter(5))); im.paste(tint(grain(w, h, seed + 9, ((8, .6), (3, .4))), (52, 52, 56), (128, 126, 124)), (0, 0), m); shine.paste(70, (0, 0), m)
    s = Image.new('L', (w, h)); d = ImageDraw.Draw(s)
    for _ in range(int(w * h / 9000)): x, y, t, l = r.randrange(w), r.randrange(h), r.gauss(0, .4), r.randrange(8, 60); d.line((x, y, x + l * math.cos(t), y + l * math.sin(t)), fill=r.randrange(30, 100), width=1)
    laid(im, tuple(int(c * .7) for c in base), s); return im, shine
def iron(w, h, seed, dark, light):
    """bare metal, brushed, with a breath of rust in the corners of the noise"""
    a = Image.blend(noise(w, h, 5, seed), grain(w, h, seed + 1), .85).filter(ImageFilter.GaussianBlur(1.2)); im = tint(a, dark, light); m = grain(w, h, seed + 3, ((44, .5), (12, .3), (4, .2))).point(lambda v: max(0, min(80, (v - 178) * 3))); laid(im, (98, 62, 42), m); s = Image.new('L', (w, h)); d = ImageDraw.Draw(s); r = random.Random(seed)
    for _ in range(int(w * h / 7000)): x, y, t, l = r.randrange(w), r.randrange(h), r.gauss(.3, .6), r.randrange(6, 60); d.line((x, y, x + l * math.cos(t), y + l * math.sin(t)), fill=r.randrange(30, 120), width=1)
    laid(im, tuple(min(255, c + 40) for c in light), s); return im, a.point(lambda v: 110 + v // 4)
def worn_mask(m, seed): w, h = m.size; return ImageChops.multiply(m, grain(w, h, seed, ((30, .6), (7, .4))).point(lambda v: 252 if v > 48 else 90))
def spook(size, turn=1):
    """the ghost of the doors, flying to the right: (drawing, its outline)"""
    w, h = size; a = Image.new('L', size); d = ImageDraw.Draw(a); P = lambda x, y: (w * x, h * y)
    d.polygon([P(*q) for q in ((.98, .36), (.95, .17), (.86, .06), (.74, .05), (.64, .13), (.52, .2), (.38, .2), (.2, .12), (.02, .02), (.12, .2), (.0, .3), (.15, .38), (.03, .55), (.2, .55), (.12, .78), (.3, .68), (.32, .92), (.46, .72), (.56, .9), (.62, .68), (.72, .66), (.84, .78), (.97, .82), (.9, .7), (.88, .62), (.95, .52))], fill=255); a = a.filter(ImageFilter.GaussianBlur(h * .025)).point(lambda v: 255 if v > 128 else 0)
    f = Image.new('L', size); d = ImageDraw.Draw(f); d.polygon([P(*q) for q in ((.72, .2), (.82, .3), (.74, .36), (.68, .3))], fill=255); d.polygon([P(*q) for q in ((.88, .22), (.95, .26), (.93, .36), (.86, .31))], fill=255); d.ellipse((*P(.79, .42), *P(.9, .62)), fill=255); return a, f
def words(text, w, h, seed):
    m = Image.new('L', (w, h)); d = ImageDraw.Draw(m); F = {'S': ((1, 0), (0, 0), (0, .5), (1, .5), (1, 1), (0, 1)), 'P': ((0, 1), (0, 0), (1, 0), (1, .5), (0, .5)), 'E': ((1, 0), (0, 0), (0, 1), (1, 1), None, (0, .5), (.8, .5)), 'C': ((1, 0), (0, 0), (0, 1), (1, 1)), 'T': ((0, 0), (1, 0), None, (.5, 0), (.5, 1)), 'R': ((0, 1), (0, 0), (1, 0), (1, .5), (0, .5), None, (.4, .5), (1, 1)), 'B': ((0, 0), (0, 1), (.9, 1), (1, .75), (.9, .5), (0, .5), None, (.9, .5), (1, .25), (.9, 0), (0, 0)), 'O': ((0, 0), (1, 0), (1, 1), (0, 1), (0, 0)), '1': ((.5, 0), (.5, 1)), '3': ((0, 0), (1, 0), (1, 1), (0, 1), None, (.2, .5), (1, .5)), ' ': ()}
    n = len(text); step = w / n; g = step * .62; t = max(3, int(h * .17))
    for i, c in enumerate(text):
        line = []
        for q in F[c] + (None,):
            if q is None:
                if len(line) > 1: d.line(line, fill=255, width=t, joint='curve')
                line = []
            else: line.append((i * step + step * .16 + q[0] * g + (1 - q[1]) * h * .1, t * .7 + q[1] * (h - 1.4 * t)))
    return m
def paint(path):
    im, sh = Image.new('RGB', (S, S), (90, 92, 96)), Image.new('L', (S, S), 60); size = lambda n: (T[n][2] * Z, T[n][3] * Z)
    def lay(name, a, b=60):
        x, y, w, h = (v * Z for v in T[name]); im.paste(a, (x, y)); sh.paste(b, (x, y, x + w, y + h) if isinstance(b, int) else (x, y))
    dirt = lambda a, up, k, seed: laid(a, (70, 62, 52), ImageChops.multiply(grain(*a.size, seed, ((50, .5), (12, .3), (4, .2))), up.resize(a.size).point(lambda v: int(max(0, v - 90) * k))).point(lambda v: min(255, v * 2)))
    down = Image.linear_gradient('L')
    # the sides: ahead is right
    w, h = size('side'); a, b = coat(w, h, WHITE, 101, .7); d = ImageDraw.Draw(a); X = lambda y: (y - SIDE_Y[0]) / (SIDE_Y[1] - SIDE_Y[0]) * w; Y = lambda z: (1 - (z - SIDE_Z[0]) / (SIDE_Z[1] - SIDE_Z[0])) * h; E = lambda x, y, r=5: ImageDraw.Draw(a)
    m = Image.new('L', (w, h)); q = ImageDraw.Draw(m); q.rectangle((0, Y(-1.28), w, Y(-1.36)), fill=255); q.rectangle((0, Y(-1.42), w, Y(-1.9)), fill=255); laid(a, BLUE, worn_mask(m, 3))
    seam(d, [(X(1.55), Y(.9)), (X(1.62), Y(-.2)), (X(1.4), Y(-1.24))], 4); seam(d, [(X(-1.72), Y(1.0)), (X(-1.66), Y(-.2)), (X(-1.3), Y(-1.24))], 4); seam(d, [(X(1.4), Y(-1.24)), (X(-1.3), Y(-1.24))], 4); d.rounded_rectangle((X(-1.35), Y(.42), X(-.95), Y(.33)), 5, fill=(150, 152, 156), outline=(60, 60, 64), width=2)
    m = Image.new('L', (w, h)); q = ImageDraw.Draw(m); q.polygon([(X(u), Y(v)) for u, v in ((3.05, .0), (2.2, .17), (.6, .22), (-1.0, .24), (-2.35, .33), (-1.6, .05), (-2.6, -.05), (-1.7, -.3), (-2.45, -.5), (-1.5, -.66), (-2.0, -.95), (-1.0, -.98), (.8, -1.0), (2.2, -.92), (3.05, -.7))], fill=255); laid(a, BLUE, worn_mask(m, 5))
    gw, gh = int(X(2.95) - X(0)), int(Y(0) - Y(1.06)); g, f = spook((gw, gh)); x0, y0 = int(X(-1.35)), int(Y(.13)); o = Image.new('L', (w, h)); o.paste(g, (x0, y0)); laid(a, (12, 28, 84), worn_mask(o.filter(ImageFilter.MaxFilter(9)), 7)); laid(a, (232, 242, 248), worn_mask(o, 7)); o = Image.new('L', (w, h)); o.paste(f, (x0, y0)); laid(a, (12, 24, 62), o)
    for y in (6.15, -6.3): d.rounded_rectangle((X(y) - 14, Y(.02), X(y) + 14, Y(-.12)), 4, fill=(196, 110, 26) if y > 0 else (150, 22, 18), outline=(110, 112, 116), width=3)
    m = Image.new('L', (w, h)); q = ImageDraw.Draw(m); q.polygon([(X(-2.15), Y(2.02)), (X(-3.0), Y(1.92)), (X(-3.75), Y(1.6)), (X(-3.3), Y(1.36)), (X(-2.15), Y(1.3))], fill=255); g_ = tint(noise(w, h, 60, 12), (10, 14, 22), (34, 46, 62)); a.paste(g_, (0, 0), m); b.paste(230, (0, 0), m); d.line([(X(-2.15), Y(2.02)), (X(-3.0), Y(1.92)), (X(-3.75), Y(1.6)), (X(-3.3), Y(1.36)), (X(-2.15), Y(1.3)), (X(-2.15), Y(2.02))], fill=(120, 122, 126), width=5, joint='curve')
    rivets(d, [(X(3.15 + k * 0), Y(-.1 - .3 * k)) for k in range(4)] + [(X(-1.95 - .28 * k), Y(-1.2 + .0 * k)) for k in range(2)], 4); dirt(a, down, 1.25, 41); lay('side', a, b)
    # from above: ahead is right
    w, h = size('top'); a, b = coat(w, h, WHITE, 102, .7); d = ImageDraw.Draw(a); X = lambda y: (y - SIDE_Y[0]) / (SIDE_Y[1] - SIDE_Y[0]) * w; Y = lambda x: (x - X_[0]) / (X_[1] - X_[0]) * h
    m = Image.new('L', (w, h)); q = ImageDraw.Draw(m)
    for s in (1, -1): y0, y1 = sorted((Y(s * .16), Y(s * .88))); q.rectangle((0, y0, w, y1), fill=255); y0, y1 = sorted((Y(s * .96), Y(s * 1.03))); q.rectangle((0, y0, w, y1), fill=255)
    laid(a, BLUE, worn_mask(m, 8))
    for s in (1, -1):
        seam(d, [(X(2.45), Y(s * 2.05)), (X(5.9), Y(s * 1.95)), (X(6.6), Y(s * 1.3))], 4); seam(d, [(X(-6.3), Y(s * 2.2)), (X(-4.2), Y(s * 2.55))], 3)
        for k in range(5): y = 3.1 + .22 * k; d.line((X(y), Y(s * 1.15), X(y + .1), Y(s * 1.75)), fill=(26, 28, 34), width=7); d.line((X(y) + 6, Y(s * 1.15), X(y + .1) + 6, Y(s * 1.75)), fill=(150, 154, 160), width=2)
        p = [(X(-2.62), Y(s * .1)), (X(-2.62), Y(s * 1.5)), (X(-3.2), Y(s * 1.56)), (X(-4.4), Y(s * 1.12)), (X(-5.05), Y(s * .72)), (X(-5.25), Y(s * .1))]; m = Image.new('L', (w, h)); ImageDraw.Draw(m).polygon(p, fill=255); a.paste(tint(noise(w, h, 70, 13), (8, 12, 20), (30, 42, 60)), (0, 0), m); b.paste(235, (0, 0), m); d.line(p + p[:2], fill=(122, 124, 130), width=6, joint='curve')      # the parted rear window
        [d.line((X(-2.75 - .5 * k), Y(s * .12), X(-2.75 - .5 * k), Y(s * (1.5 - .19 * k))), fill=(84, 86, 90), width=4) for k in range(1, 5)]      # bars over it
    seam(d, [(X(2.45), Y(-2.05)), (X(2.45), Y(2.05))], 4); seam(d, [(X(6.6), Y(-1.3)), (X(6.6), Y(1.3))], 4); rivets(d, [(X(2.3), Y(-1.9 + .54 * k)) for k in range(8)], 4); d.ellipse((X(-6.72), Y(-.2), X(-6.32), Y(.2)), fill=(150, 154, 158), outline=(60, 62, 66), width=4); lay('top', a, b)
    # front and rear
    w, h = size('front'); X = lambda x: (x - X_[0]) / (X_[1] - X_[0]) * w; Y = lambda z: (1 - (z - LOW_Z[0]) / (LOW_Z[1] - LOW_Z[0])) * h
    a, b = coat(w, h, WHITE, 103, .8); d = ImageDraw.Draw(a); m = Image.new('L', (w, h)); q = ImageDraw.Draw(m); [q.rectangle((*sorted((X(s * .16), X(s * .88))), 0)[:0] or (min(X(s * .16), X(s * .88)), 0, max(X(s * .16), X(s * .88)), h), fill=255) for s in (1, -1)]; laid(a, BLUE, worn_mask(m, 9)); d.rounded_rectangle((X(-1.95), Y(-.36), X(1.95), Y(-1.05)), 16, fill=(10, 11, 14)); b.paste(12, (int(X(-1.95)), int(Y(-.36)), int(X(1.95)), int(Y(-1.05)))); [d.line((X(-1.9), Y(-.42 - .09 * k), X(1.9), Y(-.42 - .09 * k)), fill=(40, 42, 48), width=3) for k in range(7)]; dirt(a, down, 1.1, 42); lay('front', a, b)
    a, b = coat(w, h, WHITE, 104, .8); d = ImageDraw.Draw(a); d.rounded_rectangle((X(-2.62), Y(.52), X(2.62), Y(-.2)), 14, fill=(24, 40, 92), outline=(130, 134, 140), width=4); t = words('SPECTRE', int(X(1.7) - X(0)), int(Y(0) - Y(.34)), 1); o = Image.new('L', (w, h)); o.paste(t, (int(X(-.85)), int(Y(.33)))); laid(a, (232, 238, 244), o); d.rounded_rectangle((X(-.7), Y(-.32), X(.7), Y(-.72)), 6, fill=(206, 210, 214), outline=(40, 42, 46), width=4); t = words('BOO 13', int(X(1.16) - X(0)), int(Y(0) - Y(.26)), 1); o = Image.new('L', (w, h)); o.paste(t, (int(X(-.58)), int(Y(-.39)))); laid(a, (20, 40, 110), o); dirt(a, down, 1.1, 43); lay('rear', a, b)
    lay('white', *coat(*size('white'), WHITE, 105, .8)); lay('blue', *coat(*size('blue'), BLUE, 106, .5)); lay('steel', *iron(*size('steel'), 107, (52, 54, 58), (140, 142, 146)))
    w, h = size('dark'); lay('dark', tint(grain(w, h, 108), (14, 15, 18), (38, 40, 46)), 30); w, h = size('rubber'); lay('rubber', tint(grain(w, h, 109), (16, 16, 17), (34, 34, 36)), 15)
    w, h = size('chrome'); a = Image.new('RGB', (w, h)); d = ImageDraw.Draw(a)
    for y in range(h): t = y / h; v = .5 + .5 * math.sin(t * 9.4 + .6); c = int(92 + 140 * v); d.line((0, y, w, y), fill=(c, min(255, c + 4), min(255, c + 10)))
    laid(a, (70, 62, 54), grain(w, h, 110, ((20, .6), (6, .4))).point(lambda v: max(0, v - 160) * 3)); lay('chrome', a, 235)
    w, h = size('pipe'); a, b = iron(w, h, 111, (104, 100, 98), (196, 192, 188)); d = ImageDraw.Draw(a); [d.line((0, y, w, y), fill=(60, 54, 52), width=4) for y in range(12, h, 36)]; laid(a, (96, 70, 110), grain(w, h, 112, ((40, .7), (9, .3))).point(lambda v: max(0, v - 110))); lay('pipe', a, 190)
    w, h = size('trim'); a = tint(grain(w, h, 113, ((40, .4), (9, .3), (3, .3))), (18, 34, 82), (44, 74, 146)); d = ImageDraw.Draw(a); [(d.line((x, 0, x, h), fill=(12, 22, 56), width=5), d.line((x + 5, 0, x + 5, h), fill=(66, 96, 164), width=2)) for x in range(14, w, 34)]; lay('trim', a, 90)
    w, h = size('glass'); lay('glass', K.glass(w, h, 114), 220)
    w, h = size('dash'); a = tint(grain(w, h, 115), (16, 18, 24), (40, 44, 54)); d = ImageDraw.Draw(a)
    for x, r in ((.13, .4), (.27, .4), (.38, .22), (.46, .22), (.38, -.22), (.46, -.22)):
        c = (w * x, h * (.5 if abs(r) > .3 else .28 if r > 0 else .72)); r = abs(r) * h; d.ellipse((c[0] - r, c[1] - r, c[0] + r, c[1] + r), fill=(170, 176, 182)); r *= .86; d.ellipse((c[0] - r, c[1] - r, c[0] + r, c[1] + r), fill=(8, 10, 14)); [d.line((c[0] + r * .72 * math.cos(t), c[1] + r * .72 * math.sin(t), c[0] + r * .95 * math.cos(t), c[1] + r * .95 * math.sin(t)), fill=(150, 220, 240), width=3) for t in [2.4 + .47 * k for k in range(11)]]; d.line((*c, c[0] + r * .7 * math.cos(4.1), c[1] + r * .7 * math.sin(4.1)), fill=(230, 60, 40), width=4)
    d.rectangle((w * .56, h * .2, w * .92, h * .8), outline=(110, 116, 124), width=4); lay('dash', a, 80)
    w, h = size('lamp'); a = Image.new('RGB', (w, h), (120, 128, 136)); d = ImageDraw.Draw(a); c = w / 2; [d.ellipse((c - r, c - r, c + r, c + r), fill=(int(150 + 100 * (1 - r / c)), int(160 + 92 * (1 - r / c)), int(170 + 84 * (1 - r / c)))) for r in range(int(c), 0, -1)]; [d.line((x, 0, x, h), fill=(150, 158, 166), width=1) for x in range(0, w, 9)]; lay('lamp', a, 240)
    w, h = size('red'); a = Image.new('RGB', (w, h), (90, 10, 8)); d = ImageDraw.Draw(a); [d.ellipse((c - r, c - r, c + r, c + r), fill=(int(110 + 120 * (1 - r / c)), int(12 + 40 * (1 - r / c)), int(10 + 30 * (1 - r / c)))) for r in range(int(c), 0, -1)]; lay('red', a, 235)
    w, h = size('mesh'); a = Image.new('RGB', (w, h), (10, 11, 14)); d = ImageDraw.Draw(a); [(d.line((x, 0, x + h, h), fill=(90, 92, 96), width=3), d.line((x + h, 0, x, h), fill=(90, 92, 96), width=3)) for x in range(-h, w, 14)]; lay('mesh', a, 60); lay('plate', *iron(*size('plate'), 116, (60, 62, 66), (150, 152, 156)))
    # the ghost: a pale sheet, darker folds along it, frayed and blue towards its end
    for name, seed in (('sheet', 120), ('tatter', 121)):
        w, h = size(name); f = Image.blend(noise(w, 32, 26, seed).resize((w, h)), grain(w, h, seed + 1, ((90, .5), (22, .3), (5, .2))), .4); a = tint(f, (128, 158, 186), (246, 252, 255)); t = down.resize((w, h)); laid(a, (54, 96, 158), ImageChops.multiply(t.point(lambda v: max(0, v - 70)), grain(w, h, seed + 2, ((60, .6), (14, .4))).point(lambda v: 110 + v // 2)));
        if name == 'tatter': laid(a, (30, 56, 110), Image.new('L', (w, h), 70))
        lay(name, a, 60)
    w, h = size('bone'); lay('bone', tint(grain(w, h, 124), (150, 176, 196), (238, 248, 252)), 90); w, h = size('glow'); lay('glow', Image.new('RGB', (w, h), (150, 236, 255)), 255); w, h = size('face'); lay('face', tint(grain(w, h, 125), (190, 208, 222), (250, 254, 255)), 60)
    K.save(im, sh, path)

if __name__ == '__main__':
    to = sys.argv[1] if len(sys.argv) > 1 else os.path.join(K.HERE, 'data', 'cars', 'spectre'); os.makedirs(to, exist_ok=True); from round import body as round_off, refine; build(); round_off('spectre', K.faces, .004); K.write(os.path.join(to, 'body.obj'), 'spectre.py'); K.faces.clear(); ghost(); K.faces[:] = refine(K.faces, .009); K.write(os.path.join(to, 'shot.obj'), 'spectre.py'); paint(os.path.join(to, 'paint.dds'))
