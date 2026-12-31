# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Makes our vehicle Trapper from nothing but this file: data/cars/trapper/body.obj and paint.dds (1024 x 1024, DXT5 with all smaller sizes; its clear layer is the shine). A safari truck with six wheels, a wooden bed under bare hoops, a cage and
barrels in it, crossed stakes and tusks in front, a jaw trap on the tailgate. x across, y ahead, z up, in the game's units, sized for the base commvan (Vermin), whose guns and four wheels it keeps.
  python tools/cars/trapper.py [OUTDIR]"""
import io, math, os, random, struct, sys
from PIL import Image, ImageChops, ImageDraw, ImageEnhance, ImageFilter
HERE = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
WHEEL_Z, AXLE3 = -3.45, -1.75      # the base's wheels stand at y -5.7 and 7.1; those of the third axle are its rear ones once more (car.json: axles), so that they turn
R = random.Random(12)

# ---- places on the paint: x, y, width, height in points of 1024
T = dict(side=(0, 0, 448, 336), top=(0, 336, 448, 398), front=(448, 0, 400, 336), planks=(448, 336, 576, 176), fender=(848, 0, 176, 336), step=(768, 512, 256, 80), brown=(768, 592, 256, 176), plate=(640, 640, 128, 128), steel=(448, 512, 192, 192), rust=(640, 512, 128, 128),
         shield=(0, 734, 112, 290), bone=(112, 734, 96, 160), rope=(112, 894, 96, 130), barrel=(208, 734, 240, 176), lid=(208, 910, 114, 114), lamp=(322, 910, 114, 114),
         log=(448, 704, 128, 320), wood=(576, 768, 224, 256), glass=(800, 768, 112, 128), red=(912, 768, 112, 128), dark=(800, 896, 224, 128))
SIDE_Y, SIDE_Z, TOP_X, TOP_Y, FRONT_X, FRONT_Z = (0.7, 9.5), (-1.9, 4.0), (-3.95, 3.95), (0.7, 9.5), (-3.95, 3.95), (-1.9, 4.0)
faces = []      # (points, uv, group, smooth)
def sub(a, b): return tuple(x - y for x, y in zip(a, b))
def add(a, b): return tuple(x + y for x, y in zip(a, b))
def mul(a, k): return tuple(x * k for x in a)
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def dot(a, b): return sum(x * y for x, y in zip(a, b))
def unit(a): l = math.sqrt(dot(a, a)) or 1; return mul(a, 1 / l)
def normal(p):
    n = (0, 0, 0)
    for i in range(1, len(p) - 1): n = add(n, cross(sub(p[i], p[0]), sub(p[i + 1], p[0])))
    return unit(n)
group = 0
calm = set()      # groups whose light is evened out from point to point: large soft surfaces
def new():
    global group; group += 1
def face(p, uv, smooth=True): faces.append((list(p), list(uv), group, smooth))
def in_tile(name, a, b, pad=2): x, y, w, h = T[name]; return (x + pad + a * (w - 2 * pad), y + pad + b * (h - 2 * pad))      # a, b 0..1 from the upper left
def flat(p, name, scale=46, turn=False, smooth=False):
    """a flat face on a piece of a general picture, as large as it is"""
    n = normal(p); k = max(range(3), key=lambda i: abs(n[i])); u, v = [(1, 2), (0, 2), (0, 1)][k]; q = [(a[u], -a[v]) for a in p]
    if turn: q = [(b, a) for a, b in q]
    x0, y0 = min(a for a, _ in q), min(b for _, b in q); w, h = max(a for a, _ in q) - x0, max(b for _, b in q) - y0; tx, ty, tw, th = T[name]; sx, sy = min(scale, (tw - 6) / (w or 1)), min(scale, (th - 6) / (h or 1))
    ox, oy = tx + 3 + R.random() * (tw - 6 - w * sx), ty + 3 + R.random() * (th - 6 - h * sy); face(p, [(ox + (a - x0) * sx, oy + (b - y0) * sy) for a, b in q], smooth)
def shell(p, smooth=True):
    """a face of cab or hood: its place on the pictures of the side, the top and the front"""
    n = normal(p)
    def pl(name, a, b, A, B): return [in_tile(name, (q[a] - A[0]) / (A[1] - A[0]), 1 - (q[b] - B[0]) / (B[1] - B[0])) for q in p]
    if n[1] < -.7 or n[2] < -.7: flat(p, 'brown', smooth=smooth)
    elif abs(n[0]) > .6: face(p, pl('side', 1, 2, SIDE_Y, SIDE_Z), smooth)
    elif n[2] > .7: face(p, [in_tile('top', (q[1] - TOP_Y[0]) / (TOP_Y[1] - TOP_Y[0]), (q[0] - TOP_X[0]) / (TOP_X[1] - TOP_X[0])) for q in p], smooth)
    else: face(p, pl('front', 0, 2, FRONT_X, FRONT_Z), smooth)
def box(lo, hi, name, bevel=.04, turn=False, frame=None, scale=46):
    """a box with its edges broken; frame: a function that puts its points into place"""
    new(); b = min(bevel, *(.45 * (hi[i] - lo[i]) for i in range(3))); f = frame or (lambda p: p)
    def corner(s, k): return tuple((hi[i] - (0 if i == k else b)) if s[i] > 0 else (lo[i] + (0 if i == k else b)) for i in range(3))
    for k in range(3):
        u, v = (k + 1) % 3, (k + 2) % 3
        for d in (-1, 1):
            q = []
            for a, c in ((-1, -1), (1, -1), (1, 1), (-1, 1)): s = [0, 0, 0]; s[k], s[u], s[v] = d, a, c; q.append(f(corner(s, k)))
            flat(q if d > 0 else q[::-1], name, scale, turn)
    if b <= 0: return
    for k in range(3):      # the broken edges
        u, v = (k + 1) % 3, (k + 2) % 3
        for a in (-1, 1):
            for c in (-1, 1):
                s0, s1 = [0, 0, 0], [0, 0, 0]; s0[k], s1[k] = -1, 1; s0[u] = s1[u] = a; s0[v] = s1[v] = c; q = [f(corner(s0, u)), f(corner(s1, u)), f(corner(s1, v)), f(corner(s0, v))]; mid = f(tuple((lo[i] + hi[i]) / 2 for i in range(3)))
                if dot(normal(q), sub(q[0], mid)) < 0: q = q[::-1]
                flat(q, name, scale, turn)
def tube(path, r, name, sides=6, caps=True, long=None):
    """a round bar along points; r: one number or one for each point"""
    new(); r = r if isinstance(r, (list, tuple)) else [r] * len(path); rings = []; up = None; at = [0]
    for i in range(1, len(path)): at.append(at[-1] + math.dist(path[i], path[i - 1]))
    for i, p in enumerate(path):
        d = unit(sub(path[min(i + 1, len(path) - 1)], path[max(i - 1, 0)])); up = up or ((0, 0, 1) if abs(d[2]) < .9 else (0, 1, 0)); a = unit(cross(d, up)); b = cross(a, d); up = b
        rings.append([add(p, add(mul(a, r[i] * math.cos(2 * math.pi * k / sides)), mul(b, r[i] * math.sin(2 * math.pi * k / sides)))) for k in range(sides)])
    L = at[-1]; tw = (T[name][3] / 46) if long is None else long; k_ = 1 / max(L, tw)
    for i in range(len(path) - 1):
        for k in range(sides):
            j = (k + 1) % sides; q = [rings[i][k], rings[i][j], rings[i + 1][j], rings[i + 1][k]]; uv = [in_tile(name, k / sides, at[i] * k_), in_tile(name, (k + 1) / sides, at[i] * k_), in_tile(name, (k + 1) / sides, at[i + 1] * k_), in_tile(name, k / sides, at[i + 1] * k_)]
            if r[i + 1] < .001: q, uv = q[:3], uv[:3]
            face(q[::-1], uv[::-1])
    if caps:
        if r[0] > .001: flat(rings[0], name)
        if r[-1] > .001: flat(rings[-1][::-1], name)
def curve(path, r, n=3):
    """n pieces for each piece of a bent bar: a soft line through its points; (points, radii)"""
    r = r if isinstance(r, (list, tuple)) else [r] * len(path); P, Q = [], []
    for i in range(len(path) - 1):
        a, b, c, d = path[max(0, i - 1)], path[i], path[i + 1], path[min(len(path) - 1, i + 2)]
        for k in range(n):
            t = k / n; P.append(tuple(.5 * (2 * b[j] + (c[j] - a[j]) * t + (2 * a[j] - 5 * b[j] + 4 * c[j] - d[j]) * t * t + (3 * b[j] - a[j] - 3 * c[j] + d[j]) * t ** 3) for j in range(3))); Q.append(r[i] + (r[i + 1] - r[i]) * t)
    return P + [path[-1]], Q + [r[-1]]
def lathe(profile, sides, place, uvs):
    """profile: (radius, along) ; place(radius, along, angle) -> point; uvs(piece, t, angle 0..1) -> place on the paint"""
    new(); n0 = len(faces)
    for i in range(len(profile) - 1):
        (r0, h0), (r1, h1) = profile[i], profile[i + 1]
        for k in range(sides):
            a, b = k / sides, (k + 1) / sides; q = [(r0, h0, a, 0), (r0, h0, b, 0), (r1, h1, b, 1), (r1, h1, a, 1)]
            if r1 < 1e-6: q = q[:3]
            elif r0 < 1e-6: q = [q[0], q[2], q[3]]
            face([place(r, h, 2 * math.pi * t) for r, h, t, _ in q], [uvs(i, s, t) for _, _, t, s in q])
    m = [mul(add(p[0], p[len(p) // 2]), .5) for p, *_ in faces[n0:]]; c = mul(tuple(map(sum, zip(*m))), 1 / len(m))
    if sum(dot(cross(sub(p[1], p[0]), sub(p[2], p[0])), sub(q, c)) for (p, *_), q in zip(faces[n0:], m)) < 0: faces[n0:] = [(p[::-1], uv[::-1], g, s) for p, uv, g, s in faces[n0:]]      # the outside to the outside
def both(f):
    """what f makes for the right side (+x), and its mirror picture"""
    n = len(faces); f(); new()
    for p, uv, g, s in faces[n:]: faces.append(([(-x, y, z) for x, y, z in p][::-1], uv[::-1], g + 100000, s))

# ---- the shape
def hood():
    new(); rows = []
    for y, w, top in ((9.15, 1.95, .8), (8.9, 2.02, 1.0), (8.0, 2.3, 1.2), (6.6, 2.75, 1.45), (4.9, 3.3, 1.72)):
        h = [(w, -1.75), (w, .1), (w + .02, top - .5), (w - .12, top - .16), (w - .5, top), (w * .4, top + .07)]; rows.append([(x, y, z) for x, z in h] + [(-x, y, z) for x, z in h[::-1]])
    for a, b in zip(rows, rows[1:]):
        for k in range(len(a) - 1): shell([a[k], a[k + 1], b[k + 1], b[k]])
    shell(rows[0][::-1] if normal(rows[0])[1] < 0 else rows[0], False)
    box((-1.75, 9.1, -1.6), (1.75, 9.3, -1.35), 'steel'); box((-1.75, 9.1, .35), (1.75, 9.3, .6), 'steel')
    for k in range(9): x = -1.6 + .4 * k; box((x - .08, 9.12, -1.4), (x + .08, 9.34, .4), 'steel', 0)
    box((-.12, 5.2, 1.7), (.12, 8.8, 1.8), 'steel', .04, frame=lambda p: (p[0], p[1], p[2] - (p[1] - 5.2) * .135 + (.02 if p[1] < 6 else .06)))
def cab():
    new(); X = lambda z: 3.85 if z <= 1.75 else 3.85 - (z - 1.75) * .24
    SILL, RX, top = 1.4, 2.05, lambda y: 3.72 + (3.85 - y) * .1 / 2.75      # open to the sides from the sill to the middle strip of the roof: driver and companion are seen, and with half of the weapons the companion stands up or leans out there
    low = [(4.95, -1.75), (4.95, SILL), (.8, SILL), (.8, -1.75)]; posts = [[(4.95, SILL), (4.95, 1.75), (4.15, 3.45), (3.85, 3.72), (3.55, top(3.55)), (4.3, SILL)], [(1.3, SILL), (1.45, top(1.45)), (1.1, 3.82), (.8, 3.6), (.8, SILL)]]
    for s in (1, -1):
        for ring in [low] + posts: p = [(s * X(z), y, z) for y, z in ring]; shell(p if normal(p)[0] * s > 0 else p[::-1], False); p = [(s * (X(z) - .12), y, z) for y, z in ring]; flat(p if normal(p)[0] * s < 0 else p[::-1], 'dark')      # and its inner side
        for (y0, z0), (y1, z1), to in ((posts[0][5], posts[0][4], -1), (posts[1][0], posts[1][1], 1)): p = [(s * X(z0), y0, z0), (s * X(z1), y1, z1), (s * (X(z1) - .12), y1, z1), (s * (X(z0) - .12), y0, z0)]; flat(p if normal(p)[1] * to > 0 else p[::-1], 'steel')
    both(lambda: (box((3.58, 1.3, SILL - .12), (3.93, 4.32, SILL + .05), 'steel', .05), tube([(X(3.8) - .03, 3.55, top(3.55)), (RX, 3.55, top(3.55)), (RX, 1.45, top(1.45)), (X(3.8) - .03, 1.45, top(1.45))], .08, 'steel', 6)))
    roof = [((4.95, 1.75), (4.15, 3.45), 0), ((4.15, 3.45), (3.85, 3.72), X(3.6)), ((3.85, 3.72), (3.55, top(3.55)), X(3.72)), ((3.55, top(3.55)), (1.45, top(1.45)), RX), ((1.45, top(1.45)), (1.1, 3.82), X(3.8)), ((1.1, 3.82), (.8, 3.6), X(3.8)), ((.8, 3.6), (.8, -1.75), X(1.75))][1:]
    for (y0, z0), (y1, z1), w in roof:
        a, b = (w, w) if w == RX else (X(z0), X(z1)); p = [(-a, y0, z0), (a, y0, z0), (b, y1, z1), (-b, y1, z1)]; p = p if dot(normal(p), (0, (y0 + y1) / 2 - 2.8, (z0 + z1) / 2 - 1)) > 0 else p[::-1]; shell(p, False)
        if z1 > 3: n_ = mul(normal(p), -.11); flat([add(q, n_) for q in p[::-1]], 'dark')
    n = unit((0, 1.7, .8)); d = unit((0, -.8, 1.7)); at = lambda p: add((p[0], 4.95, 1.75), add(mul(d, p[1]), mul(n, p[2])))      # on the wind screen: x, up along it, out of it
    H = math.hypot(.8, 1.7); W = lambda t: 3.85 - .41 * t / H; O = lambda t: 3.42 - t * .1      # half as wide as the cab there, as the opening
    for a, b, c, e in ([(-W(0), 0), (W(0), 0), (W(.15), .15), (-W(.15), .15)], [(-W(1.7), 1.7), (W(1.7), 1.7), (W(H), H), (-W(H), H)], [(O(.15), .15), (W(.15), .15), (W(1.7), 1.7), (O(1.7), 1.7)], [(-W(.15), .15), (-O(.15), .15), (-O(1.7), 1.7), (-W(1.7), 1.7)]):
        p = [at((x, t, 0)) for x, t in (a, b, c, e)]; shell(p if dot(normal(p), n) > 0 else p[::-1], False); p = [at((x, t, -.08)) for x, t in (a, b, c, e)]; flat(p if dot(normal(p), n) < 0 else p[::-1], 'dark')
    room = [((-3.7, .92, -1.7), (3.7, .92, -1.7), (3.6, .92, 3.6), (-3.6, .92, 3.6)), ((-3.75, .9, -1.65), (3.75, .9, -1.65), (3.75, 4.9, -1.65), (-3.75, 4.9, -1.65)), ((-3.75, 4.85, -1.65), (3.75, 4.85, -1.65), (3.75, 4.85, 1.7), (-3.75, 4.85, 1.7))]
    for p in room: m = tuple(sum(q[k] for q in p) / 4 for k in range(3)); flat(list(p) if dot(normal(p), sub((0, 2.8, 1), m)) > 0 else list(p)[::-1], 'dark')      # what is seen through the openings
    box((-3.7, 4.35, .9), (3.7, 4.95, 1.68), 'dark', 0); both(lambda: (box((1.1, 1.0, -.3), (3.0, 1.5, 2.3), 'rust', 0), box((1.1, 1.3, -.75), (3.0, 3.4, -.3), 'rust', 0)))      # dashboard, seats
    for lo, hi in (((-3.7, .0, 0), (3.7, .2, .12)), ((-3.45, 1.68, 0), (3.45, 1.9, .12)), ((-.14, .1, 0), (.14, 1.75, .14))): box(lo, hi, 'steel', .03, frame=at)
    both(lambda: box((3.3, .05, 0), (3.62, 1.8, .12), 'steel', .03, frame=lambda p: at((p[0] - p[1] * .1, p[1], p[2]))))
    box((-3.35, 4.0, 3.62), (3.35, 5.25, 3.74), 'brown', .03, frame=lambda p: (p[0], p[1], p[2] + (p[1] - 4.0) * .22))      # the armour flap, up
    both(lambda: (tube([(3.0, 4.45, 2.75), (2.95, 5.0, 3.83)], .05, 'steel', 4), box((3.84, 1.15, .75), (3.95, 1.75, .88), 'steel', 0), box((3.86, 4.55, 1.3), (4.7, 4.62, 1.36), 'steel', 0), box((4.45, 4.45, 1.1), (4.95, 4.6, 1.95), 'steel')))
def fender():
    line = [(4.15, -2.42), (4.6, -2.28), (4.95, -2.02), (5.25, -1.7), (5.6, -1.36), (6.0, -1.1), (6.5, -.93), (7.1, -.87), (7.7, -.92), (8.25, -1.07), (8.75, -1.32), (9.2, -1.68), (9.5, -2.05), (9.66, -2.4)]; new(); x0, x1, at = 2.0, 5.0, [0]
    for a, b in zip(line, line[1:]): at.append(at[-1] + math.dist(a, b))
    edge = [(x0, 0, 0), (x1 - .3, 0, .78), (x1 - .08, -.05, .85), (x1, -.17, .91), (x1, -.36, 1)]; P = lambda i, k: (edge[k][0], line[i][0], line[i][1] + edge[k][1]); W = lambda i, k: in_tile('fender', edge[k][2], at[i] / at[-1])      # in many short pieces: with a few long ones light and rust run over it as streaks
    for i in range(len(line) - 1):
        for k in range(4): face([P(i, k), P(i, k + 1), P(i + 1, k + 1), P(i + 1, k)], [W(i, k), W(i, k + 1), W(i + 1, k + 1), W(i + 1, k)])
        a, b = (in_tile('dark', .1 + .8 * at[j] / at[-1], .1) for j in (i, i + 1)); c, d = (in_tile('dark', .1 + .8 * at[j] / at[-1], .9) for j in (i, i + 1)); (y0, z0), (y1, z1) = line[i], line[i + 1]
        face([(x0, y1, z1 - .1), (x1 - .04, y1, z1 - .16), (x1 - .04, y0, z0 - .16), (x0, y0, z0 - .1)], [b, d, c, a]); face([(x1 - .04, y1, z1 - .16), (x1 - .02, y1, z1 - .36), (x1 - .02, y0, z0 - .36), (x1 - .04, y0, z0 - .16)], [d, in_tile('dark', .5, .95), in_tile('dark', .4, .95), c])
    y, z = line[-1]; flat([(x1, y, z - .36), (x1, y, z - .17), (x1 - .08, y, z - .05), (x1 - .3, y, z), (x0, y, z), (x0, y, z - .1), (x1 - .04, y, z - .16)][::-1], 'brown')
    new(); y0, y1, z, xb = .3, 4.2, -2.4, 4.95; f = lambda x, y: in_tile('step', (y - y0) / (y1 - y0), 1 - (x - 3.6) / (xb - 3.6)); face([(3.6, y0, z), (xb, y0, z), (xb, y1, z), (3.6, y1, z)], [f(3.6, y0), f(xb, y0), f(xb, y1), f(3.6, y1)], False)      # the step
    box((2.0, y0, -2.52), (xb + .04, y1, -2.402), 'steel', 0); box((xb - .02, y0 - .02, -2.62), (xb + .07, y1, -2.36), 'steel', .03); both_y = (.7, 3.6); [box((3.0, y, -2.75), (4.7, y + .2, -2.5), 'dark', 0) for y in both_y]
    gun()
    c = (2.95, 8.55, -.2); tube([(2.95, 8.4, -1.1), (2.95, 8.4, -.3)], .07, 'steel', 5)
    lathe([(0, -.45), (.3, -.38), (.44, -.1), (.46, .1), (.4, .14)], 22, lambda r, h, a: (c[0] + r * math.cos(a), c[1] + h, c[2] + r * math.sin(a)), lambda i, s, t: in_tile('steel', t, .1 + .2 * i + .2 * s))
    lathe([(.4, .1), (.25, .19), (0, .23)], 22, lambda r, h, a: (c[0] + r * math.cos(a), c[1] + h, c[2] + r * math.sin(a)), lambda i, s, t: in_tile('lamp', .5 + .48 * [1, .62, 0][i + s] * math.cos(2 * math.pi * t), .5 + .48 * [1, .62, 0][i + s] * math.sin(2 * math.pi * t)))
def gun():
    """where the base's gun sits (receiver y 4.74 to 6.43 about x 4.75, z -.07; barrels to 8.87): an armoured housing that grows out of the cab's corner and stands on the fender, a collar, a brace about the barrels. In rcars the gun is its barrels only: the core is seen there"""
    cx, cz = 4.75, -.07; S = [(4.25, 3.7, 3.9, -1.2, .45), (4.74, 3.0, 5.72, -2.15, .64), (5.7, 2.65, 5.72, -1.36, .64)]
    ring = lambda y, a, b, lo, hi: [(a, y, lo), (b - .1, y, lo), (b, y, lo + .25 * (b - a)), (b, y, hi - .12 * (b - a)), (b - .12 * (b - a), y, hi), (a, y, hi)]; A = [ring(*q) for q in S]
    def lay(p):
        n = normal(p); a, b = (1, 2) if abs(n[0]) > .6 else (1, 0) if abs(n[2]) > .75 else (0, 2); L = ((2.6, 5.75), (4.2, 5.75), (-2.15, .68)); face(p, [in_tile('plate', (q[a] - L[a][0]) / (L[a][1] - L[a][0]), 1 - (q[b] - L[b][0]) / (L[b][1] - L[b][0])) for q in p], False)
    new()
    for a, b in zip(A, A[1:]):
        for k in range(5):
            p = [a[k], a[k + 1], b[k + 1], b[k]]; m = mul(tuple(map(sum, zip(*p))), .25); lay(p if dot(normal(p), sub(m, (3.4, m[1], -.5))) > 0 else p[::-1])
    lay(A[-1] if normal(A[-1])[1] > 0 else A[-1][::-1]); at = lambda y: lambda r, h, a: (cx + r * math.cos(a), y + h, cz + r * math.sin(a)); st = lambda i, s, t: in_tile('steel', t, .1 + .25 * (i + s) / 2)
    lathe([(.7, -.02), (.7, .1), (.5, .16)], 14, at(5.7), st); tube([(cx, 5.7, cz), (cx, 6.86, cz)], .36, 'dark', 8, False)
    lathe([(.4, -.09), (.54, -.09), (.54, .09), (.4, .09)], 14, at(7.15), st); box((cx - .16, 7.03, -1.0), (cx + .16, 7.27, -.55), 'steel', 0); box((cx - .32, 6.95, -.98), (cx + .24, 7.35, -.86), 'steel', .03); tube([(4.3, 7.15, -.12), (2.45, 7.15, .05)], .08, 'steel', 6, False)
def rack():
    """beside the bed: here the title shows the rockets of the side (car.json: mounts)"""
    for y in (-.45, -3.15): box((4.0, y - .1, 1.96), (5.1, y + .1, 2.08), 'steel', 0); tube([(4.45, y, 1.35), (4.98, y, 1.98)], .07, 'steel', 8, False)
    box((4.82, -3.5, 2.08), (5.08, -.1, 2.18), 'rust', .03)
    for y in (-1.0, -2.6): box((4.7, y - .12, 2.17), (5.2, y + .12, 2.32), 'steel', 0)      # they rest on these
def tusk(): tube(*curve([(2.0, 9.0, -.3), (2.45, 9.55, -.25), (2.95, 9.95, .2), (3.2, 10.1, .95), (3.1, 10.0, 1.7), (2.85, 9.85, 2.25)], [.34, .32, .27, .2, .11, 0], 3), 'bone', 12, False); tube([(1.95, 8.95, -.32), (2.2, 9.28, -.3)], .4, 'steel', 16)
def stakes():
    for s in (1, -1):
        y = 9.95 + .14 * s; tube([(-1.95 * s, y, -3.05), (-1.75 * s, y, -2.6), (1.35 * s, y, 1.55), (1.75 * s, y, 2.1)], [.0, .19, .17, 0][::1] if s > 0 else [.0, .18, .18, 0], 'log', 10, False)
    for k in range(4): a = k * .15; tube([(-.42, 9.72, -.62 + a), (-.2, 10.3, -.62 + a), (.2, 10.3, -.68 + a), (.42, 9.72, -.68 + a)], .06, 'rope', 5)
    box((-4.7, 9.45, -3.0), (4.7, 9.8, -2.35), 'steel', .08); both(lambda: box((1.2, 8.6, -2.9), (1.55, 9.5, -2.45), 'rust'))
    both(lambda: (box((4.15, 9.75, -2.95), (4.45, 9.95, -2.4), 'rust'), tube([(3.4, 9.8, -2.68), (3.4, 10.05, -2.68)], .16, 'red', 14)))
def frame():
    both(lambda: box((1.2, -9.8, -2.55), (1.65, 8.8, -1.85), 'dark', 0)); box((-1.3, 4.2, -3.1), (1.3, 7.6, -1.8), 'dark', 0)
    for y in (-9.3, -3.8, 0.4): box((-1.3, y, -2.5), (1.3, y + .4, -2.0), 'dark', 0)
    for y in (AXLE3, -5.7, 7.1):
        tube([(-3.2, y, WHEEL_Z), (3.2, y, WHEEL_Z)], .2, 'dark', 7); lathe([(0, -.6), (.45, -.4), (.6, 0), (.45, .4), (0, .6)], 8, lambda r, h, a, y=y: (r * math.cos(a), y - h, WHEEL_Z + r * math.sin(a)), lambda i, s, t: in_tile('dark', t, (i + s) / 4))
    tube([(0, 4.2, -2.6), (0, -5.2, WHEEL_Z)], .13, 'steel', 9); both(lambda: (box((1.8, -8.6, -2.5), (3.6, -7.7, -1.35), 'rust', .1), tube([(1.9, 3.6, -2.75), (2.1, 0, -2.75), (2.4, -.2, -2.75), (2.4, -9.9, -2.2), (2.4, -10.2, -2.2)], .13, 'rust', 6)))
def bed():
    y0, y1, x1 = -10.0, .55, 4.35; box((-x1 + .1, y0 + .1, -1.0), (x1 - .1, y1, -.72), 'wood', scale=30); box((-x1, y0, -1.2), (x1, y0 + .2, -.7), 'steel')
    def plank(lo, hi, k):      # its long faces lie on one of the four painted planks
        new(); tx, ty, tw, th = T['planks']; h = th / 4; b = .03
        for s, f in ((1, hi), (-1, lo)):
            i = 0 if hi[0] - lo[0] < hi[1] - lo[1] else 1; j = 1 - i; q = []
            for a, c in ((lo[j], lo[2]), (hi[j], lo[2]), (hi[j], hi[2]), (lo[j], hi[2])): p = [0, 0, c]; p[i], p[j] = f[i], a; q.append(tuple(p))
            w = min(1, (hi[j] - lo[j]) / 10.6); uv = [(tx + 3 + (tw - 6) * w * e, ty + h * k + 2 + (h - 4) * g) for e, g in ((0, 1), (1, 1), (1, 0), (0, 0))]; n = normal(q)[i] * s; face(q if n > 0 else q[::-1], uv if n > 0 else uv[::-1], False)
        for q in ([(lo[0], lo[1], hi[2]), (hi[0], lo[1], hi[2]), (hi[0], hi[1], hi[2]), (lo[0], hi[1], hi[2])], [(lo[0], hi[1], lo[2]), (hi[0], hi[1], lo[2]), (hi[0], lo[1], lo[2]), (lo[0], lo[1], lo[2])], [(lo[0], lo[1], lo[2]), (hi[0], lo[1], lo[2]), (hi[0], lo[1], hi[2]), (lo[0], lo[1], hi[2])], [(hi[0], hi[1], lo[2]), (lo[0], hi[1], lo[2]), (lo[0], hi[1], hi[2]), (hi[0], hi[1], hi[2])]): flat(q, 'wood')
    for k in range(4):
        z = -.75 + .64 * k; plank((-x1, y0, z), (-x1 + .16, y1 - .03 * (k % 2), z + .58), k); plank((x1 - .16, y0 + .04 * (k % 2), z), (x1, y1, z + .58), 3 - k); plank((-x1 + .2, y0, z), (x1 - .2, y0 + .16, z + .58), (k + 1) % 4)
        if k > 1: plank((-x1 + .2, y1 - .16, z), (x1 - .2, y1, z + .58), k)
    both(lambda: [box((x1 - .02, y, -1.0), (x1 + .14, y + .3, 1.95), 'rust', 0) for y in (-9.98, -7.35, -4.7, -2.05, .22)] + [box((x1 - .2, y0, 1.82), (x1 + .06, y1, 1.95), 'steel')])
    both(lambda: (box((3.55, y0 - .14, -.95), (3.85, y0, 1.7), 'rust'), box((3.0, y0 - .2, -1.85), (4.1, y0 - .02, -1.35), 'red'), box((2.6, -7.6, -2.9), (4.8, -7.52, -1.0), 'dark', 0)))
    for y in (-9.8, -6.6, -3.4, -.1): tube(*curve([(4.22, y, 1.9), (4.1, y, 3.3), (3.2, y, 4.35), (1.4, y, 4.75), (-1.4, y, 4.75), (-3.2, y, 4.35), (-4.1, y, 3.3), (-4.22, y, 1.9)], .1, 3), 'rust', 7)
    for x, z in ((0, 4.83), (3.2, 4.43), (-3.2, 4.43)): tube([(x, -10.0, z), (x, .1, z)], .08, 'rust', 6)
    both(lambda: [shield(y, z) for y, z in ((-.95, .5), (-3.15, .35))])
def shield(y, z):
    new(); L = [(0, -1.5), (.3, -1.05), (.46, -.35), (.5, .35), (.36, 1.05), (0, 1.5)]; ring = L + [(-a, b) for a, b in L[-2:0:-1]]; x = 4.62; P = lambda d, k: (x + d * (1 - .0 * k), y + ring[k][0] * 1.05, z + ring[k][1])
    c = in_tile('shield', .5, .5); uv = [in_tile('shield', .5 + a * .95, .5 - b / 3.05) for a, b in ring]; n = len(ring); q0 = (x + .3, y, z)
    for k in range(n):
        j = (k + 1) % n; face([q0, P(0, k), P(0, j)], [c, uv[k], uv[j]]); face([(x - .02, y, z), P(-.06, j), P(-.06, k)], [in_tile('dark', .5, .5), in_tile('dark', .2, .2), in_tile('dark', .6, .2)])
        face([P(0, k), P(-.06, k), P(-.06, j), P(0, j)], [in_tile('rope', .1, .1), in_tile('rope', .2, .1), in_tile('rope', .2, .3), in_tile('rope', .1, .3)], False)
def load():
    for x, y in ((2.6, -8.3), (.35, -8.6), (2.45, -6.0)):
        W = [(0, 0), (.86, 0), (1.02, .5), (1.06, 1.05), (1.02, 1.6), (.86, 2.1), (.8, 2.02), (0, 2.02)]; turn = R.random()
        def uv(i, s, t):
            if 1 <= i <= 4: return in_tile('barrel', t, 1 - (W[i][1] + (W[i + 1][1] - W[i][1]) * s) / 2.1)
            q = (W[i][0] + (W[i + 1][0] - W[i][0]) * s) / .87; return in_tile('lid', .5 + .47 * q * math.cos(2 * math.pi * t), .5 + .47 * q * math.sin(2 * math.pi * t))
        lathe(W, 20, lambda r, h, a, x=x, y=y, turn=turn: (x + r * math.cos(a + turn), y + r * math.sin(a + turn), -.72 + h), uv)
    lo, hi = (-3.6, -8.9, -.72), (-1.2, -5.2, 2.3)      # the cage
    box((lo[0], lo[1], lo[2]), (hi[0], hi[1], lo[2] + .16), 'steel'); box((lo[0], lo[1], hi[2] - .14), (hi[0], hi[1], hi[2]), 'steel')
    for k in range(6): y = lo[1] + .1 + (hi[1] - lo[1] - .2) * k / 5; [tube([(x, y, lo[2] + .1), (x, y, hi[2] - .1)], .065, 'steel', 4, False) for x in (lo[0] + .1, hi[0] - .1)]
    for k in range(1, 4): x = lo[0] + (hi[0] - lo[0]) * k / 4; [tube([(x, y, lo[2] + .1), (x, y, hi[2] - .1)], .065, 'steel', 4, False) for y in (lo[1] + .1, hi[1] - .1)]
    box((-3.3, -4.2, -.72), (-1.1, -1.4, .9), 'wood', .06); box((-3.4, -3.95, -.72), (-1.0, -3.75, .98), 'rust', .03); box((-3.4, -1.85, -.72), (-1.0, -1.65, .98), 'rust', .03); box((.6, -3.6, -.72), (2.9, -1.2, .5), 'wood', .06)
    tube([(-3.4, 1.4, 3.7), (-3.45, 1.3, 5.4), (-3.55, .9, 7.3)], [.05, .035, .02], 'steel', 4)
def trap():
    y, c = -10.22, (0, .55); new()      # the jaws, open, on the tailgate
    for s in (1, -1):
        B = [math.pi * k / 16 for k in range(17)]; A = [math.pi * k / 10 for k in range(11)]; tube([(1.45 * math.cos(a), y - .05, c[1] + s * (.1 + 1.25 * math.sin(a))) for a in B], .1, 'steel', 6)
        for a in A[1:-1]: p = (1.42 * math.cos(a), y - .05, c[1] + s * (.1 + 1.22 * math.sin(a))); q = (.95 * math.cos(a), y - .22, c[1] + s * (.08 + .8 * math.sin(a))); tube([p, q], [.17, 0], 'bone', 5, False)
    box((-1.8, y - .08, c[1] - .12), (1.8, y + .08, c[1] + .12), 'rust'); lathe([(0, .16), (.42, .12), (.45, 0)], 22, lambda r, h, a: (r * math.cos(a), y - .02 - h, c[1] + r * math.sin(a)), lambda i, s, t: in_tile('red', .5 + .45 * [0, .9, 1][i + s] * math.cos(6.2832 * t), .5 + .45 * [0, .9, 1][i + s] * math.sin(6.2832 * t)))
def ball(c, r, name, sides=12, rows=8, uv=(0, 0, 1, 1)):
    lathe([(math.sin(math.pi * k / rows), -math.cos(math.pi * k / rows)) for k in range(rows + 1)], sides, lambda q, h, a: (c[0] + r[0] * q * math.cos(a), c[1] + r[1] * h, c[2] + r[2] * q * math.sin(a)), lambda i, s, t: in_tile(name, uv[0] + (uv[2] - uv[0]) * t, uv[1] + (uv[3] - uv[1]) * (i + s) / rows))
def monkey(frame=lambda p: p):
    """what the special weapon throws: a red monkey in a leap, arms ahead; about 7.7 long"""
    n0 = len(faces); skin = dict(uv=(0, 0, 1, .55))
    ball((0, -.6, 0), (.88, 1.55, .82), 'red', 12, 8); ball((0, -.45, -.27), (.66, 1.2, .64), 'bone', 10, 6, **skin); ball((0, 1.55, .35), (1.05, 1.0, 1.02), 'red', 14, 8); ball((0, 2.3, 0), (.68, .62, .5), 'bone', 12, 6, **skin)
    both(lambda: (ball((.38, 2.12, .66), (.44, .36, .46), 'bone', 10, 6, **skin), ball((.35, 2.45, .7), (.15, .1, .19), 'dark', 8, 4), ball((1.14, 1.45, .6), (.42, .17, .48), 'red', 10, 4), ball((1.17, 1.55, .6), (.27, .14, .32), 'bone', 8, 4, **skin), ball((.13, 2.88, .22), (.07, .06, .05), 'dark', 6, 4)))
    tube([(-.86, 2.25, 1.14), (-.4, 2.48, 1.02), (0, 2.5, .8), (.4, 2.48, 1.02), (.86, 2.25, 1.14)], [.08, .15, .13, .15, .08], 'dark', 6)      # it frowns
    ball((0, 2.72, -.2), (.47, .27, .19), 'dark', 10, 4); both(lambda: [tube([(x, 2.93 - x * x * .5, -.06), (x, 2.99 - x * x * .5, -.2 - (.09 if x > .25 else 0))], [.07, .01], 'bone', 4, False) for x in (.08, .2, .33)])
    def limbs():
        tube([(.6, .55, .1), (1.15, 1.0, -.05), (1.5, 1.75, -.12), (1.2, 2.6, .05), (1.05, 3.15, .15)], [.34, .36, .3, .25, .22], 'red', 7); ball((1.05, 3.35, .16), (.32, .36, .22), 'bone', 8, 4, **skin); [tube([(1.05 + a, 3.55, .2), (1.05 + a * 1.7, 3.9, .16), (1.05 + a * 1.8, 4.05, -.06)], [.1, .085, .02], 'bone', 4) for a in (-.2, 0, .2)]
        tube([(.45, -1.5, -.1), (1.05, -1.95, -.3), (1.3, -2.6, .0), (.95, -3.3, .25), (.85, -3.75, .1)], [.42, .42, .32, .24, .2], 'red', 7); ball((.85, -3.95, .0), (.26, .42, .2), 'bone', 8, 4, **skin)
    both(limbs); tube([(0, -1.9, .3), (0, -2.7, .75), (0, -3.25, 1.5), (0, -3.1, 2.3), (0, -2.55, 2.55), (0, -2.15, 2.2), (0, -2.35, 1.85)], [.2, .17, .15, .14, .13, .12, .08], 'red', 6)
    faces[n0:] = [([frame(q) for q in p], uv, g, s) for p, uv, g, s in faces[n0:]]
def build(): hood(); cab(); both(fender); both(rack); both(tusk); stakes(); frame(); bed(); load(); trap()

def write(path, by='trapper.py', apart=None):
    """normals over soft edges, how much light comes to each point (counted in small cubes), the file. apart: faces from this one on are not always there and take no light from those before"""
    N = [normal(p) for p, _, _, _ in faces]; near = {}
    for (p, _, g, s), n in zip(faces, N):
        for q in p: near.setdefault((g, tuple(round(c, 3) for c in q)), []).append(n)
    full, D = set(), .3; always = None; cell = lambda p: tuple(math.floor(c / D) for c in p)
    for no, (p, _, _, _) in enumerate(faces):
        if no == apart: always = set(full)
        for i in range(1, len(p) - 1):
            a, b, c = p[0], p[i], p[i + 1]; m = min(60, int(max(math.dist(a, b), math.dist(a, c), math.dist(b, c)) / (D * .6)) + 1)
            for u in range(m + 1):
                for v in range(m + 1 - u): full.add(cell(tuple(a[k] + (b[k] - a[k]) * u / m + (c[k] - a[k]) * v / m for k in range(3))))
    dirs = []
    for k in range(32): z = 1 - (k + .5) / 16; r = math.sqrt(max(0, 1 - z * z)); dirs.append((r * math.cos(k * 2.39996), r * math.sin(k * 2.39996), z))
    memo = {}
    def light(p, n, full=full):
        key = (tuple(round(c, 1) for c in p), tuple(round(c) for c in n), full is always)
        if key not in memo:
            s = w = 0
            for d in dirs:
                f = dot(d, n)
                if f < .15: continue
                f *= 1.25 if d[2] > 0 else .5; hit = any(cell(tuple(p[k] + n[k] * .35 + d[k] * (.35 + .32 * j) for k in range(3))) in full for j in range(11)); w += f; s += 0 if hit else f
            memo[key] = .22 + .78 * s / (w or 1)
        return memo[key]
    V, VT, VN, out = {}, {}, {}, []; r3 = lambda q: tuple(round(c, 3) for c in q); even, by = {}, {}
    for (p, _, g, s), n in zip(faces, N):
        if g % 100000 not in calm: continue
        for i, q in enumerate(p):
            m = (0, 0, 0)
            for o in near[g, r3(q)]: m = add(m, o)
            even.setdefault((g, r3(q)), light(q, unit(m))); by.setdefault((g, r3(q)), set()).update((g, r3(p[i - 1])) for i in (i, (i + 1) % len(p) + 1))
    for _ in range(6): even = {k: v * .4 + .6 * sum(even[o] for o in by[k]) / len(by[k]) for k, v in even.items()}
    for no, ((p, uv, g, s), n) in enumerate(zip(faces, N)):
        c = []
        for q, t in zip(p, uv):
            m = n
            if s:
                m = (0, 0, 0)
                for o in near[(g, tuple(round(c_, 3) for c_ in q))]:
                    if dot(o, n) > .62: m = add(m, o)
                m = unit(m)
            v = tuple(round(x, 4) for x in q) + (round(even[g, r3(q)] if g % 100000 in calm else light(q, m, always if always and no < apart else full), 2),); c.append((V.setdefault(v, len(V) + 1), VT.setdefault((round(t[0] / 1024, 5), round(1 - t[1] / 1024, 5)), len(VT) + 1), VN.setdefault(tuple(round(x, 3) for x in m), len(VN) + 1)))
        out.append(c)
    with open(path, 'w', newline='\n') as f:
        f.write(f'# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved, see LICENSE-SCRAPYARD.md. Made by tools/cars/{by}; the grey behind a point: how much light comes to it\n')
        for x, y, z, l in V: f.write(f'v {x:g} {y:g} {z:g} {l:g} {l:g} {l:g}\n')
        for a, b in VT: f.write(f'vt {a:g} {b:g}\n')
        for n in VN: f.write('vn %g %g %g\n' % n)
        for c in out: f.write('f ' + ' '.join('%d/%d/%d' % k for k in c) + '\n')
    b = [[f(q[k] for p, *_ in faces for q in p) for f in (min, max)] for k in range(3)]; print(sum(len(p) - 2 for p, *_ in faces), 'triangles,', len({k for c in out for k in c}), 'points, box', [[round(v, 2) for v in q] for q in b])

# ---- the paint: drawn twice as large, then made smaller
Z = 2; S = 1024 * Z
def noise(w, h, step, seed):
    r = random.Random(seed); a = Image.new('L', (max(2, w // step + 2), max(2, h // step + 2))); a.putdata([r.randrange(256) for _ in range(a.width * a.height)]); return a.resize((w, h), Image.BICUBIC)
def grain(w, h, seed, steps=((64, .5), (16, .3), (4, .2))):
    out = Image.new('L', (w, h), 0)
    for i, (s, k) in enumerate(steps): out = ImageChops.add(out, noise(w, h, s, seed + 77 * i).point(lambda v, k=k: int(v * k)))
    return out
def tint(a, dark, light): return Image.merge('RGB', [a.point([int(dark[c] + (light[c] - dark[c]) * v / 255) for v in range(256)]) for c in range(3)])
def laid(im, color, mask): im.paste(Image.new('RGB', im.size, color), (0, 0), mask)
def worn(w, h, base, seed, wear=.5):
    """painted metal: light and dark clouds, rust where the noise is high, scratches, dust"""
    a = grain(w, h, seed); im = tint(a, tuple(int(c * .72) for c in base), tuple(min(255, int(c * 1.22)) for c in base)); shine = a.point(lambda v: 95 + v // 4); r = random.Random(seed); cut = int(255 * (1 - .32 * wear))
    m = grain(w, h, seed + 5, ((90, .45), (22, .33), (6, .22))).point(lambda v: max(0, min(255, (v - cut + 40) * 9))); laid(im, (62, 38, 24), m.filter(ImageFilter.MaxFilter(5))); im.paste(tint(grain(w, h, seed + 9, ((8, .6), (3, .4))), (58, 34, 22), (122, 74, 44)), (0, 0), m); shine.paste(26, (0, 0), m)
    s = Image.new('L', (w, h)); d = ImageDraw.Draw(s)
    for _ in range(int(w * h / 5200)): x, y, t, l = r.randrange(w), r.randrange(h), r.gauss(0, .5), r.randrange(8, 70); d.line((x, y, x + l * math.cos(t), y + l * math.sin(t)), fill=r.randrange(40, 130), width=r.choice((1, 1, 2)))
    laid(im, tuple(min(255, c + 62) for c in base), s); return im, shine
def metal(w, h, seed, dark=(38, 38, 40), light=(112, 110, 106)): im, s = worn(w, h, tuple((a + b) // 2 for a, b in zip(dark, light)), seed, .75); return im, s
def planks(w, h, n, seed, dark=(58, 38, 24), light=(142, 102, 66), upright=False):
    if upright: a, b = planks(h, w, n, seed, dark, light); return a.transpose(Image.ROTATE_90), b.transpose(Image.ROTATE_90)
    im = Image.new('RGB', (w, h)); t = h / n; r = random.Random(seed)
    for k in range(n):
        g = Image.blend(noise(w, 64, 3, seed + k).resize((w * 6, 64)).crop((0, 0, w, 64)).resize((w, math.ceil(t))), grain(w, math.ceil(t), seed + 40 + k, ((120, .6), (30, .4))), .45); m = r.uniform(.8, 1.12); p = tint(g, tuple(int(c * m) for c in dark), tuple(int(c * m) for c in light)); d = ImageDraw.Draw(p)
        for _ in range(7): y = r.uniform(4, t - 4); x = r.randrange(w); d.line([(x + i * 24, y + r.uniform(-1.5, 1.5)) for i in range(r.randrange(3, 14))], fill=tuple(int(c * .55) for c in dark), width=2)
        for _ in range(3): x, y = r.randrange(w), r.uniform(8, t - 8); d.ellipse((x - 9, y - 5, x + 9, y + 5), fill=tuple(int(c * .6) for c in dark), outline=dark)
        d.rectangle((0, 0, w, 3), fill=tuple(min(255, int(c * 1.15)) for c in light)); d.rectangle((0, t - 5, w, t), fill=(24, 16, 11)); im.paste(p, (0, int(k * t)))
    return im, Image.new('L', (w, h), 30)
def rivets(d, pts, r=5):
    for x, y in pts: d.ellipse((x - r, y - r + 2, x + r, y + r + 2), fill=(36, 26, 18)); d.ellipse((x - r, y - r, x + r, y + r), fill=(146, 122, 92)); d.ellipse((x - r * .5, y - r * .7, x + r * .3, y + r * .1), fill=(186, 164, 134))
def seam(d, pts, w=4): d.line([(x + 2, y + 3) for x, y in pts], fill=(150, 122, 88), width=w - 1); d.line(pts, fill=(34, 23, 15), width=w, joint='curve')
def paw(d, x, y, r, c, turn=0):
    def e(a, b, w, h): t = turn; X, Y = x + a * r * math.cos(t) - b * r * math.sin(t), y + a * r * math.sin(t) + b * r * math.cos(t); d.ellipse((X - w * r, Y - h * r, X + w * r, Y + h * r), fill=c)
    e(0, .28, .5, .4); e(-.28, .45, .28, .26); e(.28, .45, .28, .26)
    for a, b in ((-.68, -.12), (-.27, -.52), (.27, -.52), (.68, -.12)):
        e(a, b, .2, .28); L = math.hypot(a, b); p, q = a * (1 + .75 / L * .75), b * (1 + .75 / L * .75) - .1; rot = lambda s, t_: (x + r * (s * math.cos(turn) - t_ * math.sin(turn)), y + r * (s * math.sin(turn) + t_ * math.cos(turn))); d.polygon([rot(a - .1, b - .22), rot(a + .1, b - .22), rot(p, q)], fill=c)
def glass(w, h, seed):
    im = Image.new('RGB', (w, h)); d = ImageDraw.Draw(im)
    for y in range(h): k = y / h; d.line((0, y, w, y), fill=(int(74 - 46 * k), int(98 - 58 * k), int(116 - 66 * k)))
    m = Image.new('L', (w, h)); q = ImageDraw.Draw(m); q.polygon([(w * .1, h), (w * .42, 0), (w * .6, 0), (w * .28, h)], fill=70); q.polygon([(w * .66, h), (w * .92, 0), (w * .97, 0), (w * .72, h)], fill=45); laid(im, (190, 210, 220), m); laid(im, (96, 78, 54), grain(w, h, seed).point(lambda v: max(0, (v - 120)) // 2)); return im
def paint(path):
    im, sh = Image.new('RGB', (S, S), (60, 44, 30)), Image.new('L', (S, S), 40); BROWN = (122, 88, 56)
    def lay(name, a, b=None):
        x, y, w, h = (v * Z for v in T[name]); im.paste(a, (x, y)); sh.paste(b if b is not None else 40, (x, y, x + w, y + h) if b is None or isinstance(b, int) else (x, y))
    size = lambda n: (T[n][2] * Z, T[n][3] * Z)
    # side of cab and hood
    w, h = size('side'); a, b = worn(w, h, BROWN, 11); d = ImageDraw.Draw(a); X = lambda y: (y - SIDE_Y[0]) / (SIDE_Y[1] - SIDE_Y[0]) * w; Y = lambda z: (1 - (z - SIDE_Z[0]) / (SIDE_Z[1] - SIDE_Z[0])) * h
    seam(d, [(X(1.05), Y(1.35)), (X(1.05), Y(-1.5)), (X(4.5), Y(-1.5)), (X(4.5), Y(1.35))], 5); laid(a, (58, 36, 22), ImageChops.multiply(grain(w, h, 6, ((12, .6), (4, .4))).point(lambda v: 255 if v > 118 else 0), (lambda m: (ImageDraw.Draw(m).line([(X(1.3), Y(1.4)), (X(1.45), Y(3.8)), (X(3.55), Y(3.73)), (X(4.3), Y(1.4)), (X(1.3), Y(1.4))], fill=255, width=16), m)[1])(Image.new('L', (w, h)))))      # rust along the opening
    d = ImageDraw.Draw(a)
    rivets(d, [(X(1.15), Y(-1.3 + .42 * k)) for k in range(7)] + [(X(4.75), Y(-1.3 + .42 * k)) for k in range(7)] + [(X(5.1 + .42 * k), Y(-1.55)) for k in range(10)])
    paw(d, X(2.8), Y(.05), 118, (30, 22, 16), .12); m = Image.new('L', (w, h)); paw(ImageDraw.Draw(m), X(2.8), Y(.05), 104, 255, .12); m = ImageChops.multiply(m, grain(w, h, 71, ((20, .6), (5, .4))).point(lambda v: 255 if v > 62 else 60)); laid(a, (222, 206, 170), m)
    for k in range(9): x = X(5.75 + .27 * k); d.line((x, Y(.65 - .02 * k), x + 6, Y(-.75)), fill=(24, 16, 11), width=11); d.line((x + 8, Y(.65 - .02 * k), x + 14, Y(-.75)), fill=(158, 128, 92), width=3)
    seam(d, [(X(5.4), Y(.95)), (X(8.7), Y(.6)), (X(8.7), Y(-1.1)), (X(5.4), Y(-1.1)), (X(5.4), Y(.95))], 4); m = grain(w, h, 31).point(lambda v: v); f = Image.linear_gradient('L').resize((w, h)).point(lambda v: max(0, v - 120)); laid(a, (110, 86, 58), ImageChops.multiply(m, f.point(lambda v: min(255, v * 2)))); lay('side', a, b)
    # hood and roof from above: ahead is right
    w, h = size('top'); a, b = worn(w, h, BROWN, 12); d = ImageDraw.Draw(a); X = lambda y: (y - TOP_Y[0]) / (TOP_Y[1] - TOP_Y[0]) * w; Y = lambda x: (x - TOP_X[0]) / (TOP_X[1] - TOP_X[0]) * h
    for s in (1, -1): seam(d, [(X(5.0), Y(s * 2.6)), (X(8.9), Y(s * 1.45))]); rivets(d, [(X(5.2 + .6 * k), Y(s * (2.72 - .175 * k))) for k in range(7)]); seam(d, [(X(1.4), Y(s * 2.6)), (X(3.6), Y(s * 2.6))])
    seam(d, [(X(1.4), Y(-2.6)), (X(1.4), Y(2.6))]); seam(d, [(X(3.6), Y(-2.6)), (X(3.6), Y(2.6))]); rivets(d, [(X(1.2), Y(-3 + k * .6)) for k in range(11)])
    m = Image.new('L', (w, h)); q = [ImageDraw.Draw(Image.new('L', (1, 1)))]
    for color, o in (((168, 44, 28), 0), ((226, 206, 164), .36), ((44, 84, 122), .72)):      # war paint: arrows over the hood
        m = Image.new('L', (w, h)); q = ImageDraw.Draw(m)
        for k in (0, 1): t = 6.6 - o - k * 1.15; q.polygon([(X(t + 1.25), Y(0)), (X(t), Y(1.75)), (X(t - .24), Y(1.75)), (X(t + .95), Y(0)), (X(t - .24), Y(-1.75)), (X(t), Y(-1.75))], fill=255)
        laid(a, color, ImageChops.multiply(m, grain(w, h, 51 + int(o * 9), ((26, .6), (6, .4))).point(lambda v: 235 if v > 84 else 40)))
    lay('top', a, b)
    # front: wind screen, grille
    w, h = size('front'); a, b = worn(w, h, BROWN, 13); d = ImageDraw.Draw(a); X = lambda x: (x - FRONT_X[0]) / (FRONT_X[1] - FRONT_X[0]) * w; Y = lambda z: (1 - (z - FRONT_Z[0]) / (FRONT_Z[1] - FRONT_Z[0])) * h; g = glass(w // 2, int(Y(1.9) - Y(3.35)), 6)
    for s in (1, -1): q = [(X(s * .2), Y(1.9)), (X(s * .2), Y(3.35)), (X(s * 3.1), Y(3.35)), (X(s * 3.4), Y(1.9))]; m = Image.new('L', (w, h)); ImageDraw.Draw(m).polygon(q, fill=255); o = Image.new('RGB', (w, h)); o.paste(g, (w // 2 if s > 0 else 0, int(Y(3.35)))); a.paste(o, (0, 0), m); b.paste(215, (0, 0), m); d.line(q + q[:2], fill=(36, 26, 18), width=10, joint='curve')
    d.rectangle((X(-1.7), Y(.45), X(1.7), Y(-1.5)), fill=(12, 10, 9)); b.paste(8, (int(X(-1.7)), int(Y(.45)), int(X(1.7)), int(Y(-1.5)))); [d.line((X(-1.7), Y(z / 10), X(1.7), Y(z / 10)), fill=(34, 30, 27), width=4) for z in range(-14, 5, 2)]; lay('front', a, b)
    for n, f in (('planks', lambda w, h: planks(w, h, 4, 21)), ('wood', lambda w, h: planks(w, h, 5, 22, (64, 44, 28), (150, 112, 74), True)), ('brown', lambda w, h: worn(w, h, BROWN, 14)), ('steel', lambda w, h: metal(w, h, 16)),
                 ('rust', lambda w, h: worn(w, h, (92, 58, 38), 17, 1.4)), ('red', lambda w, h: worn(w, h, (150, 30, 22), 18, .7)), ('dark', lambda w, h: metal(w, h, 19, (16, 15, 15), (52, 48, 44))), ('glass', lambda w, h: (glass(w, h, 7), 210))): lay(n, *f(*size(n)))
    x, y, w, h = (v * Z for v in T['planks']); d = ImageDraw.Draw(im); [rivets(d, [(x + (e + .16) / 10.6 * w, y + (k + .3) * h / 4), (x + (e + .16) / 10.6 * w, y + (k + .7) * h / 4)], 5) for e in (.35, 2.95, 5.6, 8.2, 10.1) for k in range(4)]
    # fender, seen from above, its front end below: the hood's paint and its arrows
    w, h = size('fender'); a, b = worn(w, h, BROWN, 15, .8); d = ImageDraw.Draw(a)
    for color, o in (((168, 44, 28), 0), ((226, 206, 164), .045), ((44, 84, 122), .09)):
        m = Image.new('L', (w, h)); q = ImageDraw.Draw(m); t = h * (.80 - o); q.polygon([(w * .42, t), (w * .06, t - h * .11), (w * .06, t - h * .145), (w * .42, t - h * .035), (w * .74, t - h * .145), (w * .74, t - h * .11)], fill=255)
        laid(a, color, ImageChops.multiply(m, grain(w, h, 61 + int(o * 99), ((26, .6), (6, .4))).point(lambda v: 235 if v > 84 else 40)))
    d = ImageDraw.Draw(a); seam(d, [(w * .79, 0), (w * .79, h)], 4); rivets(d, [(w * .745, h * (k + .5) / 15) for k in range(15)] + [(w * (k + .5) / 9, 14) for k in range(7)]); seam(d, [(0, h * .1), (w * .79, h * .1)], 4)
    laid(a, (96, 74, 50), ImageChops.multiply(grain(w, h, 35), Image.linear_gradient('L').resize((w, h)).point(lambda v: max(0, abs(v - 120) - 60) * 2))); lay('fender', a, b)
    w, h = size('step'); a, b = metal(w, h, 36, (44, 42, 40), (104, 98, 90)); d = ImageDraw.Draw(a)      # tread plate
    for i in range(-1, w // 26 + 1):
        for j in range(h // 26 + 1): x, y = i * 26 + 13, j * 26 + 13; e = 8 if (i + j) % 2 else -8; d.line((x - 8, y - e + 2, x + 8, y + e + 2), fill=(26, 23, 21), width=6); d.line((x - 8, y - e, x + 8, y + e), fill=(150, 140, 126), width=4)
    laid(a, (92, 62, 40), grain(w, h, 37).point(lambda v: max(0, v - 120) * 2)); lay('step', a, b)
    w, h = size('plate'); a, b = worn(w, h, BROWN, 38, .55); d = ImageDraw.Draw(a); seam(d, [(14, 14), (w - 14, 14), (w - 14, h - 14), (14, h - 14), (14, 14)], 4)      # the gun's housing
    for color, o in (((168, 44, 28), 0), ((226, 206, 164), 26), ((44, 84, 122), 52)): m = Image.new('L', (w, h)); ImageDraw.Draw(m).polygon([(40 + o, h - 60), (62 + o, h - 60), (126 + o, 66), (104 + o, 66)], fill=255); laid(a, color, ImageChops.multiply(m, grain(w, h, 63 + o, ((26, .6), (6, .4))).point(lambda v: 235 if v > 84 else 40)))
    d = ImageDraw.Draw(a); rivets(d, [(28 + k * (w - 56) / 4, y) for k in range(5) for y in (28, h - 28)] + [(x, 28 + k * (h - 56) / 4) for k in (1, 2, 3) for x in (28, w - 28)]); lay('plate', a, b)
    # shield: red and blue bands, a mask on it
    w, h = size('shield'); a = Image.new('RGB', (w, h), (150, 40, 34)); d = ImageDraw.Draw(a); C = ((168, 40, 32), (222, 204, 170), (44, 78, 132), (222, 204, 170))
    for k in range(-4, 22): y = k * h / 18; d.polygon([(0, y + 60), (w / 2, y), (w, y + 60), (w, y + 60 + h / 18 + 1), (w / 2, y + h / 18 + 1), (0, y + 60 + h / 18 + 1)], fill=C[k % 4])
    d.ellipse((w * .2, h * .3, w * .8, h * .72), fill=(34, 24, 18)); d.ellipse((w * .25, h * .32, w * .75, h * .70), fill=(196, 160, 104))
    for s in (-1, 1): d.polygon([(w * (.5 + s * .06), h * .47), (w * (.5 + s * .2), h * .43), (w * (.5 + s * .18), h * .485)], fill=(24, 14, 10)); d.line((w * (.5 + s * .22), h * .535, w * (.5 + s * .1), h * .55), fill=(160, 40, 30), width=8)
    d.polygon([(w * .5, h * .46), (w * .44, h * .555), (w * .56, h * .555)], fill=(120, 84, 50)); d.rectangle((w * .36, h * .6, w * .64, h * .655), fill=(24, 14, 10)); [d.polygon([(w * (.37 + .065 * k), h * .6), (w * (.42 + .065 * k), h * .6), (w * (.395 + .065 * k), h * .632)], fill=(230, 220, 196)) for k in range(4)]
    laid(a, (60, 42, 28), grain(w, h, 26, ((40, .5), (8, .5))).point(lambda v: max(0, (v - 128) * 2))); lay('shield', a, 30)
    w, h = size('bone'); a = tint(grain(w, h, 27, ((90, .4), (24, .3), (5, .3))), (150, 134, 104), (236, 226, 200)); laid(a, (84, 62, 40), Image.linear_gradient('L').transpose(Image.FLIP_TOP_BOTTOM).resize((w, h)).point(lambda v: max(0, v - 130))); lay('bone', a, 90)
    w, h = size('rope'); a = tint(grain(w, h, 28), (118, 92, 56), (190, 158, 108)); d = ImageDraw.Draw(a); [d.line((-20, y, w + 20, y - 60), fill=(76, 56, 34), width=5) for y in range(0, h + 80, 18)]; lay('rope', a, 16)
    # barrel: red, a monkey hanging on it
    w, h = size('barrel'); a, b = planks(w, h, 12, 29, (104, 18, 14), (196, 44, 30), True); d = ImageDraw.Draw(a); [d.rectangle((0, h * y, w, h * (y + .07)), fill=(206, 164, 52)) or d.line((0, h * (y + .07), w, h * (y + .07)), fill=(50, 18, 12), width=4) for y in (.08, .84)]
    for k in range(3):
        x, y = w * (k + .5) / 3, h * .47; B, F = (56, 28, 16), (226, 178, 122); d.arc((x + 18, y + 14, x + 74, y + 76), 260, 90, fill=B, width=11); d.line([(x - 26, y + 40), (x - 62, y - 14), (x - 48, y - 58)], fill=B, width=13, joint='curve'); d.line([(x + 26, y + 40), (x + 60, y + 4), (x + 74, y - 40)], fill=B, width=13, joint='curve'); d.ellipse((x - 30, y + 22, x + 30, y + 92), fill=B)
        [d.ellipse((x + s * 38 - 14, y - 20, x + s * 38 + 14, y + 12), fill=F, outline=B, width=5) for s in (-1, 1)]; d.ellipse((x - 38, y - 44, x + 38, y + 36), fill=B); d.ellipse((x - 25, y - 26, x + 1, y + 6), fill=F); d.ellipse((x - 1, y - 26, x + 25, y + 6), fill=F); d.ellipse((x - 27, y - 4, x + 27, y + 31), fill=F); [d.ellipse((x + s * 11 - 5, y - 15, x + s * 11 + 5, y - 3), fill=(20, 10, 6)) for s in (-1, 1)]; d.arc((x - 17, y - 2, x + 17, y + 23), 20, 160, fill=(20, 10, 6), width=5)
    laid(a, (50, 30, 20), grain(w, h, 30, ((40, .5), (8, .5))).point(lambda v: max(0, (v - 132) * 2))); lay('barrel', a, 60)
    w, h = size('lid'); lay('lid', *planks(w, h, 5, 32, (96, 18, 14), (178, 42, 30)))
    w, h = size('lamp'); a = Image.new('RGB', (w, h), (70, 64, 54)); d = ImageDraw.Draw(a); c = w / 2
    for k in range(40): r = c * (1 - k / 40); t = k / 40; d.ellipse((c - r, c - r, c + r, c + r), fill=(int(120 + 134 * t), int(112 + 134 * t), int(86 + 134 * t)))
    [d.line((x, 0, x, h), fill=(168, 160, 134), width=2) for x in range(0, w, 14)]; lay('lamp', a, 240)
    w, h = size('log'); lay('log', *planks(w, h, 3, 33, (70, 46, 28), (166, 124, 80), True))
    save(im, sh, path)
def save(im, sh, path):
    full = ImageEnhance.Contrast(im).enhance(1.08); full.putalpha(sh); full.save(path[:-4] + '_full.png')      # as it was painted: for car_model.py sharp
    out = full.resize((1024, 1024), Image.LANCZOS); data, n = b'', 0
    while True:      # each size packed by itself, one behind the other
        t = io.BytesIO(); out.save(t, 'DDS', pixel_format='DXT5'); head = head if n else t.getvalue()[:128]; data += t.getvalue()[128:]; n += 1
        if out.width == 1: break
        out = out.resize((out.width // 2, out.height // 2), Image.BOX)
    head = bytearray(head); struct.pack_into('<I', head, 8, struct.unpack_from('<I', head, 8)[0] | 0x20000); struct.pack_into('<I', head, 28, n); struct.pack_into('<I', head, 108, 0x401008)
    with open(path, 'wb') as f: f.write(head + data)
    print(path, os.path.getsize(path), n, 'sizes')

if __name__ == '__main__':
    to = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, 'data', 'cars', 'trapper'); os.makedirs(to, exist_ok=True); from round import body as round_off, refine; build(); round_off('trapper', faces, .015); write(os.path.join(to, 'body.obj')); faces.clear(); monkey(); faces[:] = refine(faces, .028); write(os.path.join(to, 'shot.obj')); paint(os.path.join(to, 'paint.dds'))
