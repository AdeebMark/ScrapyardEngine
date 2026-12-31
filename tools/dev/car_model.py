# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""The vehicles' models: look into them, take them out, make a vehicle folder of our own. The whole way to a new vehicle: .claude/skills/add-vehicle/SKILL.md.

  python tools/dev/car_model.py all build/vehicles [NAME ..]                every vehicle of data/cars whose files are not there or old: tools/setup_game.py does it
  python tools/dev/car_model.py sharp PAINT_full.png PAINT_hd.xz            the paint at 4096 x 4096: as it was painted, redrawn larger by Real-ESRGAN (tools/hd/setup_hd.py fetches it)
  python tools/dev/car_model.py info muscle [--from rcars]                 scenes, shapes, sizes against the room the title keeps
  python tools/dev/car_model.py obj muscle OUT.obj [--from rcars]          the body as it is drawn, as a pattern (from the game: never share or commit it)
  python tools/dev/car_model.py make commvan NEW BODY.obj --mod DIR [--paint PAINT.dds] [--hold 4.1,5.7,4.6,9,-.9,.6]
                                                                           cars/NEW.psarc and rcars/NEW.psarc in DIR/files: the base vehicle with our body, its sounds copied

NEW: at most 8 small letters or numbers. BODY.obj: x across, y ahead, z up, in the game's units (info prints the base's box), triangles or flat faces, corners against the clock seen from
outside, vt = the place on the paint, vn if there (else flat), a colour behind a point = how much light comes to it. The body has any size the pager has room for: it goes to the end of the
files. --paint: a square DDS (DXT5, all smaller sizes; clear layer = shine) that goes into the vehicle's own file; without it the body wears the base's paint. All other shapes of body and wreck
are emptied but those that lie wholly within --hold x0,x1,y0,y1,z0,z1 (x without its sign): the base's guns. The wheels (found by their round shape) and the parts that fly off stay the base's.
--lamps JSON (car.json: lamps): the glass of the base's lamps, lit by the title, and the exhausts go to where our body has them: front [x, y, z, radius], rear [x0,x1,y0,y1,z0,z1], exhaust [x, y, z], seat [x, y, z], right side.
--axles 3.95: more pairs of the base's rear wheels, so far ahead of them; they turn and spring with them. --sounds DIR: recordings of our own (c00.mp3, r00.mp3 ...) into the copied sound banks.
DIR/menu.bin: the same body with its paint for vehicle select. If PAINT_hd.xz lies beside PAINT.dds, it goes into DIR/textures under
the names of our paint: the renderer shows it in its place (rsx_hd.h), in the match and in vehicle select; the title's memory has no room for it. The game's files are only read; what comes out holds parts of them and stays on this PC."""
import argparse, hashlib, json, lzma, math, os, re, shutil, struct, sys, zlib
HERE = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')); sys.path.insert(0, os.path.join(HERE, 'tools'))
from arena_map import Archive
ROOM = {'cars': (0x333333, 0x700000), 'rcars': (0x119999, 0x280000)}      # func_001DADB8: main and card memory of one place in the vehicle pager
SPARE = 32000      # of the main memory the title itself takes for each vehicle, behind the file, some 31,000 bytes: beyond that a match never ends loading (seen: Crazy 8 with 1,138,816; the title's largest is limo, 1,117,628)

class Car:
    """.ngp: +1C number of scenes, +20 their places (each from its own address); a scene is a node 04 with its number at +04. Node types: tools/arena_map.py, launcher/map_plan.cpp; here a 05 (a part that can come off) names its node at +10"""
    def __init__(s, g, v): s.g, s.v = bytearray(g), v; s.n = s.be(0x1C); s.scenes = [s.to(0x20 + 4 * i) for i in range(s.n)]
    def be(s, o): return struct.unpack_from('>I', s.g, o)[0]
    def h(s, o): return struct.unpack_from('>H', s.g, o)[0]
    def f(s, o, n): return struct.unpack_from('>%df' % n, s.g, o)
    def to(s, o):
        if o + 4 > len(s.g): return 0
        v = struct.unpack_from('>i', s.g, o)[0]; return o + v if v and 0 < o + v < len(s.g) - 64 else 0
    def kids(s, o):      # where in a node the words stand that point at its children
        k, n = s.g[o], s.g[o + 1]; at = {0xE: [0x38], 2: [0x18], 0x11: [0x28], 0x10: [0xC], 0xF: [0xC], 4: [0xC], 0xC: [0xC], 5: [0x10], 7: [8], 3: [0x10], 9: [8 + 4 * i for i in range(n)], 0xA: [8 + 4 * i for i in range(n + (not s.g[o + 2]))],
              0xB: [8 + 4 * i for i in range(n + 1)], 0x1A: [8 + 4 * i for i in range(n + 1)], 0xD: [0x10 + 4 * i for i in range(max(1, n))]}.get(k, [])
        return [0x18 + s.be(o + 0x18) + 12] if k == 1 else at
    def leaves(s, o, loose, deep=0):      # loose: the parts too that can come off (panels, weapons, the gunner)
        if deep > 60 or not o or o & 3 or not 0 < s.g[o] < 0x1C or s.g[o + 3]: return
        k, n = s.g[o], s.g[o + 1]
        if k == 6: yield o; return
        if k == 5 and not loose: return
        at = s.kids(o)
        for a in at: yield from s.leaves(s.to(o + a), loose, deep + 1)
    def rear(s, scene):
        """the links to the two rear wheels: words in the group that holds all four. A wheel hangs under a node 05, whose +08 says which matrix of the vehicle moves it (front left, rear left, front right, rear right); it is a round shape, in ui.ngp a node 1C"""
        found = {}
        def wheel(o, deep=0):
            if not o or deep > 4: return False
            if s.g[o] == 6: x = s.shape(o); return bool(x and (stays(s, x, None) or '').startswith('wheel'))
            return s.g[o] == 0x1C or any(wheel(s.to(o + a), deep + 1) for a in s.kids(o) if s.g[o] in (9, 0xE, 0xF))
        def walk(o, link, deep=0):
            if not o or o & 3 or deep > 60 or not 0 < s.g[o] < 0x1C or s.g[o + 3]: return
            if s.g[o] == 5 and wheel(s.to(o + 0x10)): found[s.h(o + 8)] = link; return
            for a in s.kids(o): walk(s.to(o + a), o + a if s.g[o] in (9, 0xA) else link, deep + 1)
        walk(scene, 0); return [found[k] for k in sorted(found)[1::2]] if len(found) == 4 else []
    def shape(s, leaf):
        """a record: +00 where the points count from, +0C their step, +14 material, +20 indices, +24 points, +2C the indices' place, +30 streams { u16 what, u16 type, u8 step, .., u8 1 = in the .ngp, else .vram, .., u32 place }"""
        q = s.to(leaf + 8)
        if not q or not s.be(q + 0x34): return None
        st = {}
        for k in range(12):
            w, b, off = struct.unpack_from('>III', s.g, q + 0x30 + 12 * k)
            if not b or w & 0xFFFF > 9 or w >> 16 > 15 or not b >> 24 or off >= max(len(s.g), len(s.v)): break
            st[w >> 16] = (w & 0xFFFF, b >> 24, b >> 8 & 255, off)
        return (q, s.be(q + 0x20), s.be(q + 0x24), s.be(q + 0x2C), st) if 0 in st else None
    def shapes(s, scene, loose=True): return list({x[0]: x for x in map(s.shape, s.leaves(scene, loose)) if x}.values())
    def body(s): return max((o for o in s.scenes if 900 <= s.h(o + 4) <= 930), key=lambda o: sum(x[1] for x in s.shapes(o)))      # the scene with the vehicle's number
    def slots(s, m):
        """the pictures of a material: (the word that points at it, picture record). Material +04..+1C: its passes (bits of the number at +00); pass +0E: where its values start; +10: rows { u16 slot, u16 0 = picture, u16 value, u16 }"""
        for k in range(7):
            p = s.to(m + 4 + 4 * k) if m and s.h(m) >> k & 1 else 0
            if not p: continue
            d = p + s.h(p + 14)
            for q in range(p + 16, min(d, p + 1024), 8):
                at = d + s.h(q + 4)
                if not s.h(q + 2) and s.to(at) and s.g[s.to(at)] in (0x86, 0x87, 0x88): yield at, s.to(at)
    def index(s, x): return struct.unpack_from('>%dH' % x[1], s.g if x[4][0][2] else s.v, x[3])
    def point(s, x, i): t, step, own, off = x[4][0]; k = s.f(x[0] + 12, 1)[0]; org = s.f(x[0], 3); return [a * k + b for a, b in zip(struct.unpack_from('>3h', s.g if own else s.v, off + step * i), org)]

def files(usr, sub, name): a = Archive(f'{usr}/{sub}/{name}.psarc'); return {n.rsplit('.', 1)[1]: a.read(i + 1) for i, n in enumerate(a.names)}

def pack(path, members, block=65536):
    items = [(b'\0' * 16, '\n'.join(n for n, _ in members).encode())] + [(hashlib.md5(n.encode()).digest(), d) for n, d in members]; sizes, rows, body = [], [], bytearray()
    for h, d in items:
        rows.append((h, len(sizes), len(d), len(body)))
        for k in range(0, len(d), block):
            r = d[k:k + block]; z = zlib.compress(r, 6); z = r if len(z) >= len(r) else z; sizes.append(0 if len(z) == block else len(z)); body += z
    toc = 32 + 30 * len(rows) + 2 * len(sizes); o = struct.pack('>4sI4sIIIII', b'PSAR', 0x10004, b'zlib', toc, 30, len(rows), block, 0)
    for h, first, n, at in rows: o += h + struct.pack('>I', first) + n.to_bytes(5, 'big') + (at + toc).to_bytes(5, 'big')
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f: f.write(o + b''.join(struct.pack('>H', z) for z in sizes) + body)

def read_obj(path):
    P, T, N, G, out = [], [], [], [], []
    for l in open(path, encoding='utf-8', errors='replace'):
        w = l.split()
        if not w: continue
        if w[0] == 'v': P.append(tuple(map(float, w[1:4]))); G.append(float(w[4]) if len(w) > 4 else 1.0)
        elif w[0] == 'vt': T.append((float(w[1]), 1 - float(w[2])))
        elif w[0] == 'vn': N.append(tuple(map(float, w[1:4])))
        elif w[0] == 'f':
            c = []
            for t in w[1:]:
                i = [int(x) if x else 0 for x in t.split('/')] + [0, 0]; get = lambda L, k: L[k - 1 if k > 0 else len(L) + k] if k else None; c.append([get(P, i[0]), get(T, i[1]) or (0, 0), get(N, i[2]), G[i[0] - 1 if i[0] > 0 else len(G) + i[0]]])
            a, b, d = c[0][0], c[1][0], c[2][0]; e = [b[k] - a[k] for k in range(3)]; g = [d[k] - a[k] for k in range(3)]; n = (e[1] * g[2] - e[2] * g[1], e[2] * g[0] - e[0] * g[2], e[0] * g[1] - e[1] * g[0]); l_ = math.sqrt(sum(x * x for x in n)) or 1
            for k in range(1, len(c) - 1): out += [(p, t, m or tuple(x / l_ for x in n), g_) for p, t, m, g_ in (c[0], c[k], c[k + 1])]
    seen = {}; return [seen.setdefault(v, len(seen)) for v in out], list(seen)

def parts_of(path):
    """the objects of an .obj ("o NAME"), as read_obj lists their corners: { name: (from, to) }"""
    out, name, n = {}, None, 0
    for l in open(path, encoding='utf-8', errors='replace'):
        w = l.split()
        if w and w[0] == 'o': name = w[1]; out[name] = (n, n)
        elif w and w[0] == 'f': n += 3 * (len(w) - 3); out[name] = (out[name][0], n) if name else None
    return out
def pictures(car, ptr):
    """{ picture record: (which group of the .ptr its place is in, scenes that use it) }. .ptr: sign, how many places lie outside (pictures all vehicles share), 0, two more counts, 0, then the words' places in the .ngp, the outside ones last"""
    w = struct.unpack('>%dI' % (len(ptr) // 4), ptr); a, b = w[3], w[4]; group = {o: 0 if i < a else 1 if i < a + b else 2 for i, o in enumerate(w[6:])}; use = {}
    for i, o in enumerate(car.scenes):
        for x in car.shapes(o):
            for _, t in car.slots(car.to(x[0] + 0x14)): use.setdefault(t, set()).add(i)
    return {t: (group.get(t + 0x14), u) for t, u in use.items()}

def read_dds(path):
    d = open(path, 'rb').read(); h, w, n = struct.unpack_from('<I', d, 12)[0], struct.unpack_from('<I', d, 16)[0], struct.unpack_from('<I', d, 28)[0]
    if d[:4] != b'DDS ' or d[84:88] != b'DXT5' or w != h or w & (w - 1) or 1 << (n - 1) != w: raise SystemExit('the paint has to be a square DDS picture, DXT5, with all smaller sizes')
    return w, d[128:]

def crumple(p, box):
    """where a point of our body goes when it is dented (stream 12; the title goes from the whole form to this one as hits add up). Out of the place alone, so what meets stays closed. As with the title's own: up to .8 at both ends and corners, about .1 on the sides, the middle keeps its form (the driver sits there)"""
    def noise(q, seed):
        i = [math.floor(c) for c in q]; t = [c - a for c, a in zip(q, i)]; t = [x * x * (3 - 2 * x) for x in t]; r = 0
        for c in range(8):
            n = (i[0] + (c & 1)) * 374761393 + (i[1] + (c >> 1 & 1)) * 668265263 + (i[2] + (c >> 2)) * 1274126177 + seed * 974634777; n = (n ^ n >> 13 & 0x7FFFF) * 1103515245 & 0xFFFFFFFF
            r += ((n ^ n >> 16) & 1023) / 1023 * math.prod(t[k] if c >> k & 1 else 1 - t[k] for k in range(3))
        return r
    (x0, x1), (y0, y1), (z0, z1) = box; x, y, z = p; half = (y1 - y0) / 2; far = (y - (y0 + y1) / 2) / half; side = abs(x) / x1; up = (z - z0) / (z1 - z0)
    end = max(0, min(1, (abs(far) - .45) / .5)); end = end * end * (3 - 2 * end); a = noise((x / 1.7, y / 1.7, z / 1.3), 1); b = noise((x / .75, y / .75, z / .75), 2); fold = max(0, a * .75 + b * .45 - .32) / .88
    push = end * (.22 + .75 * fold) + (.1 + .25 * end) * (b - .5); flank = (.06 + .5 * fold) * min(1, side * side) * (.35 + .65 * end); low = (.05 + .4 * fold) * end * max(0, up - .35)
    return (x - math.copysign(flank, x) * min(1, abs(x)), y - math.copysign(min(.85, push), far), z - low + .12 * end * (a - .5))
def box_of(V): return [(min(c), max(c)) for c in ([p[k] for p, *_ in V] for k in range(3))]
def points(V, k, times, org=(0, 0, 0)): return b''.join(struct.pack('>3h', *(round((c - o) / k) for c, o in zip(p, org))) * times for p, *_ in V)
def looks(I, V, tint):
    """20 bytes a point: +0 tint and light, +4 the way it faces, +7 along the paint, +12 place on the paint, +16 the same"""
    T = [[0.0] * 3 for _ in V]; o = bytearray(); b = lambda q: bytes(max(0, min(255, round((c + 1) * 127.5))) for c in q)
    for i in range(0, len(I), 3):      # along which way the paint runs to the right
        A, B, C = (V[j] for j in I[i:i + 3]); e, f = ([y[0][m] - A[0][m] for m in range(3)] for y in (B, C)); u1, v1, u2, v2 = B[1][0] - A[1][0], B[1][1] - A[1][1], C[1][0] - A[1][0], C[1][1] - A[1][1]; s = 1 if u1 * v2 - u2 * v1 >= 0 else -1
        for j in I[i:i + 3]:
            for m in range(3): T[j][m] += s * (e[m] * v2 - f[m] * v1)
    for (p, uv, n, l), t in zip(V, T):
        d = sum(x * y for x, y in zip(n, t)); t = [x - d * y for x, y in zip(t, n)]; s = math.sqrt(sum(x * x for x in t)); t = [x / s for x in t] if s > 1e-6 else [n[1], n[2], n[0]]
        o += tint + bytes([max(0, min(255, round(255 * l)))]) + b(n) + b(t) + b'\xff\0' + struct.pack('>4e', *uv, *uv)
    return bytes(o)
def burnt(car, body):
    """how much of the paint stays when the vehicle is nearly destroyed (the third byte of what stream 3 says of a point: 255 all, 0 none, black), over the whole body of the base. Its first point alone will not do: in esport's rcars that is 0, and our opponents went all black below a tenth of their health"""
    n = m = 0
    for x in car.shapes(body):
        if not x[4].keys() >= {0, 2, 3, 12}: continue
        _, step, own, off = x[4][3]; d = car.g if own else car.v
        for i in car.index(x): n += 1; m += d[off + step * i + 2]
    return round(m / n) if n else 255
def tint_of(car, st, burns): d = car.g if st[3][2] else car.v; return bytes(d[st[3][3]:st[3][3] + 2]) + bytes([burns])
def stays(car, x, hold):
    """a shape of the base we keep: its guns (hold), its wheels (round about their own middle)"""
    P = [car.point(x, i) for i in set(car.index(x))]
    if not P: return None
    if hold and all(hold[2 * k] <= (abs(p[k]) if k == 0 else p[k]) <= hold[2 * k + 1] for p in P for k in range(3)): return 'gun'
    lo, hi = ([f(p[c] for p in P) for c in range(3)] for f in (min, max)); half = max(hi[1], hi[2])
    return f'wheel, radius {half:.2f}' if .9 < half < 3 and all(abs(abs(v) - half) < .1 * half for v in (lo[1], lo[2], hi[1], hi[2])) else None

def axles(car, scene, ahead, at):
    """more axles, each so far ahead of the rear one: every rear wheel is hung a second time under a node 0E, which moves it, so the title turns and springs both alike.
    In vehicle select a node 1C gives each wheel a place for its motion (func_003B55E8), by which it is blurred; two wheels in one place are smeared, so the new one goes around it: a copy of the part, with the shapes of 1C right under it.
    Returns the new nodes, to lie at `at`, and the words that lead to them: { word, value }"""
    if not ahead: return b'', []
    rear = car.rear(scene); out, words = bytearray(), []
    if len(rear) != 2: raise SystemExit('the rear wheels were not found')
    def lay(make): out.extend(bytes(-len(out) % 16)); o = at + len(out); out.extend(make(o)); return o
    to = lambda word, node: struct.pack('>i', node - word)      # a place counts from its own word
    group = lambda nodes: lay(lambda o: bytes([9, len(nodes), 0, 0]) + bytes(4) + b''.join(to(o + 8 + 4 * k, n) for k, n in enumerate(nodes)))
    for link in rear:
        top = part = wheel = car.to(link)
        while car.g[part] != 5: part = car.to(part + car.kids(part)[0])
        o = part
        while car.g[o] in (5, 0xF): o = car.to(o + (0x10 if car.g[o] == 5 else 0xC))
        if car.g[o] == 0x1C: shapes = group([car.to(o + 0xC + 4 * k) for k in range(car.g[o + 1])]); wheel = lay(lambda o: bytes(car.g[part:part + 16]) + to(o + 16, shapes))
        moved = [lay(lambda o: bytes([0xE, 1, 0, 0]) + bytes(4) + struct.pack('>12f', 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, y, 0) + to(o + 0x38, wheel)) for y in ahead]
        words.append((link, group([top] + moved) - link))
    return bytes(out), words
def mounts(car, body, M, at):
    """where the title shows the weapon that is chosen. A group of nodes (09) with a number at +04 stands for each place, and the title hangs the weapon's model into it: 34 the homing rocket (left), 33 the other rockets of the side (right), 38 and 3B the roof, 36, 35, 4F more.
    They hang under a part (05) that the title moves; M (car.json: mounts) { number: [x, y, z] } says how far its place goes from the base's, by a node 0E over that part. The flame at its tail and the shot start from the named place (node 15) of the same number:
    a list of the nodes from the body to there. It is written anew with the same 0E before its first part (any other place in the list moves it wrongly). Returns nodes and words as axles() does"""
    out, words, found, named = bytearray(), [], {}, {}
    def walk(o, link, deep=0):
        if not o or o & 3 or deep > 60 or not 0 < car.g[o] < 0x1F: return
        if car.g[o] == 9 and car.h(o + 4) and link: found.setdefault('%X' % car.h(o + 4), link)
        for a in car.kids(o): walk(car.to(o + a), o + a if car.g[car.to(o + a)] == 5 and car.h(car.to(o + a) + 8) != 0xFFFF else link, deep + 1)
    if M: walk(body, None)
    end = min(len(car.g), 0x20000) - 24
    for o in range(0x24, end, 4) if M else ():
        if car.g[o] == 0x15 and car.g[o + 1] > 3 and not any(car.g[o + k] for k in (2, 3, 6, 7)) and [car.g[car.to(o + 8)], car.be(o + 0xC), car.g[car.to(o + 0x10)], car.g[car.to(o + 0x14)]] == [0xD, 0, 3, 5]: named.setdefault('%X' % car.h(o + 4), o)
    for n, move in (M or {}).items():
        if n not in found or n not in named: raise SystemExit(f'no place {n} for a weapon in this base')
        link, old = found[n], named[n]; o = at + len(out)
        out += bytes([0xE, 1, 0, 0]) + bytes(4) + struct.pack('>12f', 1, 0, 0, 0, 1, 0, 0, 0, 1, *move) + struct.pack('>i', car.to(link) - o - 0x38) + bytes(4); words.append((link, o - link))
        row = [car.to(old + 8 + 4 * k) if car.be(old + 8 + 4 * k) else 0 for k in range(car.g[old + 1])]; row.insert(3, o)
        to = at + len(out); out += bytes([0x15, len(row)]) + car.g[old + 2:old + 8] + b''.join(struct.pack('>i', t and t - (to + 8 + 4 * k)) for k, t in enumerate(row)); out += bytes(-len(out) % 16)
        ways = [w for w in range(0x24, end, 4) if car.be(w) == (old - w) & 0xFFFFFFFF]
        if len(ways) != 1: raise SystemExit(f'the place {n} is not hung up as this tool knows it')
        words.append((ways[0], to - ways[0]))
    if len({w for w, _ in words}) < len(words): raise SystemExit('two places for weapons hang under one part: name one of them')
    return bytes(out), words
SHOT = 0x5359      # the number by which src/our_weapons.cpp finds the scene in the memory
def shot(car, main, vram, big, gone, I, V, tint, end, room, number=SHOT, glow=None, same=None, poses=None):
    """a model of its own for the vehicle's special weapon, in its paint: a scene behind everything else. The places in a shape's record are in .ptr, a node counts from itself: so the record of a part we have emptied is taken, and its node pointed at the next such part"""
    want = {0, 2, 3, 8, 9, 11}; free = [(l, x) for l, x in gone if set(x[4]) == want and x[4][0][2]]      # some bases (esport) keep all of a part in the .ngp, others only its points
    if poses: k_ = max(abs(c) for p in poses for q in p for c in q) / 32000; every = [(q,) for p in poses for q in p]
    near = all(t[2] for t in free[0][1][4].values()) if free else False; free = [y for y in free if all(t[2] for t in y[1][4].values()) == near]
    if number != SHOT: free = free[2:]
    if len(free) < 2: raise SystemExit('no empty part for the model of the special weapon')
    (leaf, (q, _, _, _, st)), (_, other) = free[:2]; k = k_ if poses else max(abs(c) for p, *_ in V for c in p) / 32000; struct.pack_into('>i', main, leaf + 8, other[0] - leaf - 8)
    if same: at_i, at_p, at_v = same      # the second weapon's: the same model in another light, for the data of parts are dear (see SPARE)
    else: at_i = room.put(0, struct.pack('>%dH' % len(I), *I)); at_p = room.put(0, points(V, k, 1)); at_v = room.put(0 if near else 1, looks(I, V, tint))
    if same and poses: at_p = room.put(0, points(V, k, 1))      # moves by itself
    struct.pack_into('>4f', main, q, 0, 0, 0, k); struct.pack_into('>i', main, q + 0x14, (glow or car.to(big[0] + 0x14)) - q - 0x14); struct.pack_into('>2I', main, q + 0x20, len(I), len(V)); struct.pack_into('>H', main, q + 0x28, len(V)); struct.pack_into('>I', main, q + 0x2C, at_i)
    where = {0: (6, at_p), 3: (20, at_v), 2: (20, at_v + 4), 11: (20, at_v + 7), 8: (20, at_v + 12), 9: (20, at_v + 16)}
    for j in range(len(st)):
        o = q + 0x30 + 12 * j; step, at = where[car.h(o)]; main[o + 4] = step; struct.pack_into('>I', main, o + 8, at)
        if glow and car.h(o) == 11: main[o + 1] = 10      # the lamps' material asks for this one
    lo, hi = ([f(p[c] for p, *_ in (every if poses else V)) for c in range(3)] for f in (min, max)); mid = [(a + b) / 2 for a, b in zip(lo, hi)]; half = [(b - a) / 2 for a, b in zip(lo, hi)]; r = math.sqrt(sum(h * h for h in half)); n = end(main)
    main += bytes(car.g[leaf:leaf + 4]) + struct.pack('>IiI', 0, q - n - 8, 0xFFFF) + struct.pack('>20f', *mid, r, half[0], 0, 0, 0, 0, half[1], 0, 0, 0, 0, half[2], 0, *mid, 1) + bytes(8)
    top = end(main); main += bytes([4, 1, 0, 0]) + struct.pack('>HHIi4fI', number, 0, 0, n - top - 12, *mid, r, 0x10000) + bytes(0x5C)
    if poses:      # right behind the scene: how many points and poses, how far from here to the points that are drawn. The poses are a file beside the vehicle's (weapon/poses.bin): they would be a third of what rcars has room for
        head = end(main); main += bytes(16)
        struct.pack_into('>I2H2i', main, head, 0x53594D50, len(V), len(poses), at_p - head, 0)
        if head != top + 0x80: raise SystemExit('the poses do not lie right behind their scene')
    print(f'  special weapon: {len(I) // 3} triangles, {len(V)} points, scene {top:x}' + (f', {len(poses)} poses' if poses else '')); return at_i, at_p, at_v
def read_poses(path):
    """shot.poses beside shot.obj, for a weapon that moves: [[point]], or None"""
    if not os.path.isfile(path): return None
    d = open(path, 'rb').read(); n, k = struct.unpack_from('<2H', d); q = struct.unpack_from('<%dh' % (3 * n * k), d, 4); return [[tuple(c / 1000 for c in q[3 * (n * j + i):3 * (n * j + i) + 3]) for i in range(n)] for j in range(k)]
def box20(W, at=(0, 0, 0)):
    """what a leaf says of its shape (+10): middle, how far round, three half axes, middle"""
    lo, hi = ([f(p[c] for p, *_ in W) + at[c] for c in range(3)] for f in (min, max)); mid = [(a + b) / 2 for a, b in zip(lo, hi)]; h = [(b - a) / 2 for a, b in zip(lo, hi)]; return (*mid, math.sqrt(sum(c * c for c in h)), h[0], 0, 0, 0, 0, h[1], 0, 0, 0, 0, h[2], 0, *mid, 1)
def tyres(car, scene):
    """all round shapes under the wheels of a scene that are no rim: { shape }, and the leaves of all"""
    known = {x[0] for x, _ in rims(car, scene)}; seen, out, leaves = set(), {}, []
    def walk(o, deep=0):
        if not o or o & 3 or deep > 60 or not 0 < car.g[o] < 0x20 or o in seen: return
        seen.add(o)
        if car.g[o] == 6 and (x := car.shape(o)) and (stays(car, x, None) or '').startswith('wheel'):
            leaves.append(o)
            if x[0] not in known: out[x[0]] = x
        for a in [0xC + 4 * i for i in range(car.g[o + 1])] if car.g[o] == 0x1C else car.kids(o): walk(car.to(o + a), deep + 1)
    walk(scene); return list(out.values()), leaves
def rims(car, scene):
    """the shapes a wheel shows of its rim: round, radius near 1 (tyres 1.2), under the wheels of a scene, in vehicle select behind the nodes 1C. { shape: half the tyre's width }. The outside of a wheel looks to -x in the file, for both sides"""
    out, seen = {}, set()
    def walk(o, deep=0):
        if not o or o & 3 or deep > 60 or not 0 < car.g[o] < 0x20 or o in seen: return
        seen.add(o)
        if car.g[o] == 6 and (x := car.shape(o)) and (stays(car, x, None) or '').startswith('wheel'):
            P = [car.point(x, i) for i in set(car.index(x))]
            if max(p[2] for p in P) < 1.1: out[x[0]] = (x, .02 - min(p[0] for p in P))
        for a in [0xC + 4 * i for i in range(car.g[o + 1])] if car.g[o] == 0x1C else car.kids(o): walk(car.to(o + a), deep + 1)
    walk(scene); return list(out.values())
def wheel_face(path):
    """our own rim and tyre side (wheel.obj: x = 0 at the tyre's side, outside +x), turned round as the file has it"""
    I, V = read_obj(path); return [i for t in range(0, len(I), 3) for i in (I[t], I[t + 2], I[t + 1])], [((-p[0], *p[1:]), uv, (-n[0], *n[1:]), l) for p, uv, n, l in V]
def track(car, scene, wide):
    """a wheel hangs at its place at rest: a node 02 (left) or 0E (right) under the part that moves it. wide (car.json: track) = how far from the middle [front, rear] they are drawn, when our body is narrower than the base; the title goes on reckoning with the base's. [(word, number)]"""
    out = []
    for o in range(max(0x24, scene - 0x6000) & ~3, scene, 4) if wide else ():
        at = {2: 8, 0xE: 0x2C}.get(car.g[o])
        if at and car.g[o + 2] == car.g[o + 3] == 0 and (p := car.f(o + at, 3)) and 2.4 < abs(p[0]) < 4.5 and abs(p[2] + 1.03) < .02 and any(abs(p[1] - y) < .01 for y in (4.635, -3.99)): out.append((o + at, math.copysign(wide[p[1] < 0], p[0])))
    if wide and len(out) < 4: raise SystemExit('the wheels do not hang as this tool knows them (esport)')
    return out
RESTS = ((2.984, 4.636, -1.031), (3.311, -3.988, -1.031))      # esport's wheels, front and rear: how far from the middle, ahead, up
def wheels(car, to):
    """wheels at places of our own: to (car.json: wheels) = [[from the middle, ahead, up] front, the same rear]. Where a wheel stands at rest is written in many places, each as three numbers: the nodes that hang it up, the title's places for dust and tracks, and the matrix that takes it to its joint and the
    one that takes it back (without them it wobbles about the old place). All of them, and their opposites, move by as much. The title's reckoning has its own table (src/our_cars.cpp: wheels). [(word, number)]"""
    out, n, g = [], 0, bytes(car.g)
    for m in re.finditer(rb'(?=[\x40\xc0][\x7d-\x80\x93\x94])', g):
        o = m.start() - 4
        if o < 0 or o & 3 or o + 12 > len(g): continue
        p = struct.unpack_from('>3f', g, o)
        if not abs(abs(p[2]) - 1.031) < .02: continue
        s = -1 if p[2] > 0 else 1; k = int(s * p[1] < 0); rest = RESTS[k]
        if abs(abs(p[0]) - rest[0]) < .02 and abs(s * p[1] - rest[1]) < .02:
            n += 1; side = math.copysign(1, p[0]); out += [(o + 4 * i, p[i] + (side if i == 0 else s) * (to[k][i] - rest[i])) for i in range(3)]
    if n < 20: raise SystemExit('the wheels do not stand as this tool knows them (esport)')
    return out
SPOTS = {'guns': (0x32, 0x3C), 'shells': (0x51, 0x52), 'front': (0xB4, 0xB5, 0xFA, 0xFB), 'rear': (0xB6, 0xB7), 'exhaust': (0xF0, 0xF1), 'seat': (1, 2), 'seat2': (2,)}      # seat2 (car.json): the companion's own place. one: a single gun at the right, both of the title's fire from it
def spots(car):
    """named places of a vehicle: a node 15, whose number is at +04, over a node 0E, the matrix (its place at +2C). B4/B5 (and FA/FB) front lamps, B6/B7 rear lamps, F0/F1 the exhausts: from there the turbo's flames come and their light; 32/3C and 51/52 the guns' mouths, 1/2 the seats of driver and companion. { number: the node 0E }"""
    r = {}
    for o in range(0x24, min(len(car.g), 0x20000) - 24, 4):
        if car.g[o] == 0x15 and 1 <= car.g[o + 1] <= 12 and not any(car.g[o + k] for k in (2, 3, 6, 7)):
            for a in range(o + 8, o + 20 + 4 * car.g[o + 1], 4):
                t = car.to(a)
                if o - 0x60 < t < o and car.g[t] == 0xE: r.setdefault(car.h(o + 4), t)
    return r
def lamp_shapes(car):
    """the glass of the lamps, a shape for each state, under a node 0B with a number: B5 front (off, on; esport has none: under B4 lie reflectors in the base's paint, of no use to us), B7 rear (off, on, braking). { shape: 'front' or 'rear' }"""
    r = {}
    def walk(o, what, deep=0):
        if not o or o & 3 or deep > 60 or not 0 < car.g[o] < 0x1C or car.g[o + 3]: return
        k = car.kids(o)
        if car.g[o] == 0xB and car.h(o + 4) in (0xB5, 0xB7): what, k = 'front' if car.h(o + 4) == 0xB5 else 'rear', k[1:]
        if car.g[o] == 6 and what and (x := car.shape(o)): r[x[0]] = what
        for a in k: walk(car.to(o + a), what, deep + 1)
    walk(car.body(), None); return r
def lamp_size(car, x): P = [car.point(x, i) for i in set(car.index(x))]; return tuple(round(f(p[k] for p in P), 1) for k in range(3) for f in (min, max))
def relamp(car, x, L):
    """where the points of a lamp's glass go for our body. L (car.json: lamps): front [x, y, z of the glass's middle, its radius], rear [x from, to, y from, to, z from, to], both for the right side. "glass": false leaves the base's glass out and moves the lights alone (esport's shows the base's paint, brown over red lamps). More front lamps than two (on the base's roof) vanish"""
    P = [car.point(x, i) for i in range(x[2])]; up = list(range(x[2])); at = {}; I = car.index(x)
    def top(a):
        while up[a] != a: a = up[a]
        return a
    for i in set(I): j = at.setdefault(tuple(round(c, 2) for c in P[i]), i); up[top(i)] = top(j)
    for k in range(0, len(I), 3): up[top(I[k + 1])] = top(I[k]); up[top(I[k + 2])] = top(I[k])
    parts = {}
    for i in set(I): parts.setdefault(top(i), []).append(i)
    box = {t: [(min(P[i][k] for i in v), max(P[i][k] for i in v)) for k in range(3)] for t, v in parts.items()}; low = min(b[2][0] for b in box.values()); out = [(0, 0, -2)] * x[2]
    for t, v in parts.items():
        b = box[t]; mid = [(a + c) / 2 for a, c in b]; s = 1 if mid[0] > 0 else -1
        if mid[1] > 0 and b[2][0] < low + .3: 
            X, Y, Z, R = L['front']; k = 2 * R / (b[0][1] - b[0][0]); f = lambda p: (s * X + (p[0] - mid[0]) * k, Y + (p[1] - mid[1]) * k, Z + (p[2] - mid[2]) * k)
        elif mid[1] < 0:
            to = [sorted((s * L['rear'][0], s * L['rear'][1])), L['rear'][2:4], L['rear'][4:6]]; f = lambda p: tuple(to[k][0] + (p[k] - b[k][0]) / ((b[k][1] - b[k][0]) or 1) * (to[k][1] - to[k][0]) for k in range(3))
        else: continue
        for i in v: out[i] = f(P[i])
    return out
def lamps(car, L, bent=None):
    """lamps and exhausts to where our body has them, in the file itself; returns the shapes that stay for it"""
    at = spots(car); mine = lamp_shapes(car) if L.get('glass', True) else {}; was = {}; q = {x[0]: x for x in car.shapes(car.body())}
    for what, ids in SPOTS.items():
        if what not in L: continue
        one = L[what] if isinstance(L[what][0], list) else None; X, Y, Z = one[0][:3] if one else L[what][:3] if what != 'rear' else [(a + b) / 2 for a, b in zip(L[what][::2], L[what][1::2])]
        if what == 'rear': Y = L[what][2]
        for n in ids:
            if n not in at: continue
            o = at[n]; s = 1 if car.f(o + 0x2C, 1)[0] > 0 or L.get('one') and what in ('guns', 'shells') else -1; was[n] = car.f(o + 0x2C, 3), (s * X, Y, Z)
            if one: was[n] = was[n][0], tuple(one[max(s, 0)])      # [left, right]: two places of their own, no mirror
            struct.pack_into('>3f', car.g, o + 0x2C, *was[n][1])
            if what == 'exhaust': struct.pack_into('>9f', car.g, o + 8, *((1, 0, 0, 0, 1, 0, 0, 0, 1) if L.get('up') else (1, 0, 0, 0, 0, 1, 0, -1, 0)))      # straight to the rear, or up from a stack
    for n in mine:
        x = q[n]; P = relamp(car, x, L); k = max(abs(c) for p in P for c in p) / 32000; struct.pack_into('>4f', car.g, n, 0, 0, 0, k)
        for what in (0, 12):
            if what not in x[4]: continue
            _, step, own, off = x[4][what]
            if not own: raise SystemExit('the lamps do not lie as this tool knows them')
            for i, p in enumerate(P): struct.pack_into('>3h', car.g, off + step * i, *(round(c / k) for c in (crumple(p, bent) if what and bent and p != (0, 0, -2) else p)))
        lo, hi = ([f(p[c] for p in P if p != (0, 0, -2)) for c in range(3)] for f in (min, max)); mid = [(a + b) / 2 for a, b in zip(lo, hi)]; h = [(b - a) / 2 for a, b in zip(lo, hi)]
        for l in car.leaves(car.body(), True):      # by this box the title leaves out what the camera does not see
            if (y := car.shape(l)) and y[0] == n: struct.pack_into('>20f', car.g, l + 0x10, *mid, math.sqrt(sum(c * c for c in h)), h[0], 0, 0, 0, 0, h[1], 0, 0, 0, 0, h[2], 0, *mid, 1)
    print(f'  lamps: {len(mine)} shapes, places {", ".join("%X" % n for ids in SPOTS.values() for n in ids if n in at)}'); return set(mine), list(was.values())

def planes_to_hull(F):
    """the corners of the body that lies behind all planes (n, d: n . p <= d), those that touch it, and what it holds"""
    dot = lambda a, b: a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; cross = lambda a, b: (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]); V = []
    for i, (a, da) in enumerate(F):
        for j in range(i + 1, len(F)):
            b, db = F[j]; ab = cross(a, b)
            for c, dc in F[j + 1:]:
                if abs(t := dot(ab, c)) < 1e-6: continue
                bc, ca = cross(b, c), cross(c, a); p = tuple((da * bc[k] + db * ca[k] + dc * ab[k]) / t for k in range(3))
                if all(dot(n, p) <= d + 1e-4 for n, d in F) and all(math.dist(p, q) > .02 for q in V): V.append(p)
    vol, used = 0, []
    for n, d in F:
        on = [p for p in V if abs(dot(n, p) - d) < 2e-2]
        if len(on) < 3: continue
        u = cross(n, (0, 0, 1) if abs(n[2]) < .9 else (0, 1, 0)); l = math.sqrt(dot(u, u)); u = tuple(x / l for x in u); v = cross(n, u); m = [sum(p[k] for p in on) / len(on) for k in range(3)]; flat = sorted(((dot(q, u), dot(q, v)) for q in ([p[k] - m[k] for k in range(3)] for p in on)), key=lambda q: math.atan2(q[1], q[0]))
        area = sum(a[0] * b[1] - a[1] * b[0] for a, b in zip(flat, flat[1:] + flat[:1])) / 2; vol += area * d / 3; area > .02 and used.append((n, d))
    return V, used, vol
def hull(hkx, I, V, number=None, out=.012, most=32):
    """the body the title reckons with: what shots and other vehicles meet. The base's .hkx holds three rigid bodies (the vehicle, its wreck, a wide bowl), each with a convex hull (corners in fours, planes, a skin of .25 about it). The first two get one after our body:
    the closest there is with `most` corners, the same on both sides, without the thinnest hundredth of the surface (`out`: aerials, tips). Its underside stays the base's, for kerbs and springs"""
    d = bytearray(hkx); be = lambda o: struct.unpack_from('>I', d, o)[0]; heads = [64 + 48 * i for i in range(be(20))]; data = next(h for h in heads if d[h:h + 8] == b'__data__'); names = next(h for h in heads if d[h:h + 8] == b'__classn'[:8]); at, *part = struct.unpack_from('>7I', d, data + 20); base = be(names + 20)
    objects = [(at + be(o), bytes(d[base + be(o + 8):base + be(o + 8) + 40]).split(b'\0')[0]) for o in range(at + part[2], at + part[3] - 11, 12) if be(o) != 0xFFFFFFFF]; bodies = [o for o, n in objects if n == b'hkpRigidBody']; shapes = [o for o, n in objects if n == b'hkpConvexVerticesShape']; words = {be(o): o for o in range(at + part[0], at + part[1] - 7, 8) if be(o) != 0xFFFFFFFF}
    to = {be(o): be(o + 8) for o in range(at + part[1], at + part[2] - 11, 12) if be(o) != 0xFFFFFFFF}; mine = [at + to[b - at + 0x10] for b in bodies if be(b + 0x23C) == 0x31 or 900 <= be(b + 0x23C) < 930]; skin = struct.unpack_from('>f', d, shapes[0] + 0x10)[0]
    if len(mine) != 2 or any(o not in shapes for o in mine): raise SystemExit('the collision file is not built as this tool knows it')
    P = [p for p, *_ in V]; S = []
    for a, b, c in zip(I[::3], I[1::3], I[2::3]):
        u, v = ([P[k][j] - P[a][j] for j in range(3)] for k in (b, c)); area = math.sqrt((u[1] * v[2] - u[2] * v[1]) ** 2 + (u[2] * v[0] - u[0] * v[2]) ** 2 + (u[0] * v[1] - u[1] * v[0]) ** 2); S += [(P[k], area) for k in (a, b, c)]
    whole = sum(a for _, a in S); low = struct.unpack_from('>f', d, mine[0] + 0x38)[0] - struct.unpack_from('>f', d, mine[0] + 0x28)[0]
    def plane(n):
        n = tuple(x / math.sqrt(sum(y * y for y in n)) for x in n); left = out * whole
        for far, a in sorted(((sum(x * y for x, y in zip(p, n)), a) for p, a in S), reverse=True):
            left -= a
            if left <= 0: return n, far - skin
    both = lambda n: [plane(n)] + ([plane((-n[0], *n[1:]))] if n[0] else []); F = both((1, 0, 0)) + both((0, 1, 0)) + both((0, -1, 0)) + both((0, 0, 1)) + [((0, 0, -1), -(low + skin * 0))]
    ways = [(0, s * math.cos(a), math.sin(a)) for s in (1, -1) for a in (.3, .6, .9, 1.2, 1.4, -.4, -.8)] + [(math.cos(a), 0, math.sin(a)) for a in (.3, .6, .9, 1.2, -.4, -.8)] + [(math.cos(a), s * math.sin(a), 0) for s in (1, -1) for a in (.15, .4, .8)] + [(.6, s * .5, .6) for s in (1, -1)]; new, used, vol = planes_to_hull(F)
    while True:
        best = min(((planes_to_hull(F + both(w)), w) for w in ways), key=lambda x: x[0][2] if len(x[0][0]) <= most and len(x[0][1]) <= 32 else 1e9)
        if len(best[0][0]) > most or len(best[0][1]) > 32 or best[0][2] > vol * .995: break
        F += both(best[1]); ways.remove(best[1]); new, used, vol = best[0]
    n = len(new); fours = -(-n // 4); C = new + [new[-1]] * (4 * fours - n); room = part[0]; add = b''.join(struct.pack('>12f', *(C[4 * i + k][c] for c in range(3) for k in range(4))) for i in range(fours)); far = room + len(add); add += b''.join(struct.pack('>4f', *q, -e) for q, e in used); add += bytes(-len(add) % 16)
    lo, hi = ([f(p[c] for p in new) for c in range(3)] for f in (min, max))
    for o in mine:
        struct.pack_into('>8f', d, o + 0x20, *((b - a) / 2 for a, b in zip(lo, hi)), 0, *((a + b) / 2 for a, b in zip(lo, hi)), 0); struct.pack_into('>2I', d, o + 0x44, fours, 0x80000000 | fours); struct.pack_into('>I', d, o + 0x4C, n); struct.pack_into('>2I', d, o + 0x58, len(used), 0x80000000 | len(used))
        struct.pack_into('>I', d, words[o - at + 0x40] + 4, room); struct.pack_into('>I', d, words[o - at + 0x54] + 4, far)
    if number: struct.pack_into('>I', d, next(b for b in bodies if be(b + 0x23C) >= 900) + 0x23C, number)
    if (at + room) % 16 or part[0] != min(part): raise SystemExit('the collision file is not built as this tool knows it')
    d[at + room:at + room] = add; struct.pack_into('>6I', d, data + 24, *(x + len(add) for x in part)); print(f'  collision: {n} corners, {len(used)} planes, ' + ', '.join(f'{a:.2f} to {b:.2f}' for a, b in zip(lo, hi))); return bytes(d)

def patches(I, V, box):
    """the triangles of those parts of our body that lie wholly within a box (x without its sign; a seventh number, -1 or 1: on that side only): what hangs together by its places is one part"""
    near = {}; up = {}
    def top(a):
        while up[a] != a: up[a] = up[up[a]]; a = up[a]
        return a
    name = [near.setdefault(tuple(round(c, 3) for c in p), len(near)) for p, *_ in V]; up.update({i: i for i in range(len(near))})
    for t in range(0, len(I), 3):
        for j in (1, 2): up[top(name[I[t + j]])] = top(name[I[t]])
    out = {top(name[i]) for i in I if not all(box[2 * k] <= (abs(c) if k == 0 else c) <= box[2 * k + 1] for k, c in enumerate(V[i][0]))}; side = box[6] if len(box) > 6 else 0; return [t for t in range(0, len(I), 3) if top(name[I[t]]) not in out and side * sum(V[I[t + j]][0][0] for j in range(3)) >= 0]
def fitting(x, T, I, V):
    """as many of our triangles T (where they begin in I) as the indices and points of a shape of the base hold, the largest first"""
    P = lambda t: [V[I[t + j]][0] for j in range(3)]; q, ni, nv, ia, st = x; got, points = [], set()
    if not st.keys() >= {0, 2, 3, 8, 9, 11}: return []
    for t in sorted(T, key=lambda t: (lambda a, b, c: math.dist(a, b) * math.dist(a, c))(*P(t)), reverse=True):
        if 3 * len(got) + 3 <= ni and len(more := points | {I[t + j] for j in range(3)}) <= nv: got.append(t); points = more
    return got
def refill(car, main, vram, leaves, x, T, I, V, tint, skin):
    """triangles of ours in the room of a shape of the base. Nothing grows, no place changes"""
    q, ni, nv, ia, st = x; at = {}
    for i in (I[t + j] for t in T for j in range(3)): at.setdefault(i, len(at))
    J = [at[I[t + j]] for t in T for j in range(3)]
    d = main if st[0][2] else vram; d[ia:ia + 2 * ni] = struct.pack('>%dH' % len(J), *J) + bytes(2 * (ni - len(J)))
    if not J: return 0
    W = [V[i] for i in at]; k = max(abs(c) for p, *_ in W for c in p) / 32000; L = looks(J, W, tint); bent = box_of(V); struct.pack_into('>4f', main, q, 0, 0, 0, k); struct.pack_into('>i', main, q + 0x14, skin - q - 0x14)
    for what, (_, step, own, off) in st.items():
        d = main if own else vram
        for i, (p, *_) in enumerate(W):
            if what in (0, 12): struct.pack_into('>3h', d, off + step * i, *(round(c / k) for c in (crumple(p, bent) if what else p)))
            elif what in (2, 3, 8, 9, 11): a, n = {3: (0, 4), 2: (4, 3), 11: (7, 3), 8: (12, 4), 9: (16, 4)}[what]; d[off + step * i:off + step * i + n] = L[20 * i + a:20 * i + a + n]
    lo, hi = ([f(p[c] for p, *_ in W) for c in range(3)] for f in (min, max)); mid = [(a + b) / 2 for a, b in zip(lo, hi)]; h = [(b - a) / 2 for a, b in zip(lo, hi)]
    for l in leaves: struct.pack_into('>20f', main, l + 0x10, *mid, math.sqrt(sum(c * c for c in h)), h[0], 0, 0, 0, 0, h[1], 0, 0, 0, 0, h[2], 0, *mid, 1)
    return len(J) // 3
def all_nodes(car, scene):
    seen, todo = set(), [scene]
    while todo:
        o = todo.pop()
        if o and not o & 3 and 0 < car.g[o] < 0x1F and o not in seen: seen.add(o); todo += [car.to(o + a) for a in car.kids(o)]
    return seen
def hangs_at(car, number):
    """the shapes under the part (05) with a number: what a hit can tear off while the vehicle still drives"""
    seen, out = set(), {}
    def walk(o, deep=0):
        if not o or o & 3 or deep > 60 or not 0 < car.g[o] < 0x1F or o in seen: return
        seen.add(o)
        if car.g[o] == 5 and car.h(o + 8) == number:
            for l in car.leaves(car.to(o + 0x10), True):
                if x := car.shape(l): out.setdefault(x[0], (x, []))[1].append(l)
            return
        for a in car.kids(o): walk(car.to(o + a), deep + 1)
    walk(car.body()); return sorted(out.values(), key=lambda v: -v[0][1])
def debris(car, main, vram, I, V, tint, skin, hold, torn):
    """what flies off: the scenes with number 0. Those of the base's body get pieces of ours that lie where they lie (doors, hood, bumpers); its guns and wheels stay. torn: { piece's middle: triangles } of parts that have come off before"""
    body = {x[0] for x in car.shapes(car.body())}; mid = {t: [sum(V[I[t + j]][0][k] for j in range(3)) / 3 for k in range(3)] for t in range(0, len(I), 3)}; free, told = set(mid), []
    for o in car.scenes:
        if car.h(o + 4): continue
        parts = {}; [parts.setdefault(x[0], (x, []))[1].append(l) for l in car.leaves(o, True) if (x := car.shape(l))]; parts = sorted(parts.values(), key=lambda v: -v[0][1])
        if not parts or any(x[0] in body or stays(car, x, hold) for x, _ in parts): continue
        P = [car.point(x, i) for x, _ in parts for i in set(car.index(x))]; lo, hi = ([f(p[k] for p in P) for k in range(3)] for f in (min, max)); mine = next((T for box, T in torn if all(a - 1.5 < (c + d) / 2 < b + 1.5 for (a, b), c, d in zip(box, lo, hi))), None)
        T = mine if mine is not None else [t for t in free if all(a - .7 < c < b + .7 for a, c, b in zip(lo, mid[t], hi))]; n = 0
        for x, leaves in parts: got = fitting(x, T, I, V); n += refill(car, main, vram, leaves, x, got, I, V, tint, skin); T = [t for t in T if t not in got]; free -= set(got)
        told.append(n)
    print('  pieces that fly off, triangles: ' + ' '.join(map(str, told)))
def dress(car, ptr, I, V, paint, hold, sub, ahead=(), thrown=None, glass=(), places=None, loose=None, wheel=None, wide=None, glow=None, poses=None, shade=None, places_=None, moves=()):
    """our body of any size: points and paint go to the end of the files, the largest shape of the body and of the wreck are pointed at them; all other shapes are emptied but those within hold (x0,x1,y0,y1,z0,z1, x without its sign).
    places_: where the wheels stand (wheels), wheel.obj is then the whole wheel with its tyre, its middle at 0. moves: [(from, to)], triangles of ours that hang under nodes 0E of their own, each under the one before, for src/our_weapons.cpp to turn: it finds the first by the word 'SYMV' behind its link"""
    k = max(abs(c) for p, *_ in V for c in p) / 32000; body = car.body(); wreck = next((o for o in car.scenes if car.h(o + 4) == 0x31), 0); main = bytearray(car.g); vram = bytearray(car.v); done = near = low = None; pics = pictures(car, ptr); names = {i for i, o in enumerate(car.scenes) if o in (body, wreck)}
    def end(d): d += bytes(-len(d) % 128); return len(d)
    fixed = {x[0] for o in (body, wreck) if o for x in car.shapes(o, False)}; bigs = [max((x for x in car.shapes(o) if x[0] in fixed and x[4].keys() >= {0, 2, 3, 8, 9, 11} and 10 not in x[4]), key=lambda x: (not x[4][3][2], x[1])) for o in (body, wreck) if o]      # rather one that has its looks in the .vram: a second copy of ours in the .ngp is 160 KB (the wreck of esport)
    word = lambda x: car.h(m) if (m := car.to(x[0] + 0x14)) else 0; long = lambda x: (lambda y: max(y) - min(y))([car.point(x, i)[1] for i in set(car.index(x))]); main_ = max(map(long, bigs))
    shadow = [x for x in car.shapes(body) if x[0] in fixed and (word(x) == 1 or not car.to(x[0] + 0x14) and set(x[4]) == {0}) and long(x) > main_ / 2]      # a plain hull that is drawn into the shadow only: ours has to throw it. In rcars it often has no material at all: emptied, our opponents threw the shadow of their wheels and riders only
    cover = [x for x in car.shapes(body) if set(x[4]) == {0, 2, 3, 8, 9} and word(x) == 0x31 and long(x) > main_ / 2]; shades = shadow + cover      # a second skin for effects that cover the whole body
    if not shadow: print(f'  {sub}: this base has no shape for the shadow that the tool knows: look at the shadow in a match')
    empty, leaves, dead = [], {}, []
    for l in car.leaves(body, True): x = car.shape(l); x and leaves.setdefault(x[0], []).append(l)
    burns = burnt(car, body); print(f'  {sub}: {burns} of 255 of the paint stays when burnt')
    others = {x[0] for o in car.scenes if o != body for x in car.shapes(o)}
    for o in (body, wreck):
        for x in car.shapes(o) if o else ():
            if x in bigs or x in shades or x[0] in glass: continue
            if (why := stays(car, x, hold)):
                if why != 'gun': print(f'  {sub}: {x[0]:x} stays: {why}')
                continue
            d = main if x[4][0][2] else vram; d[x[3]:x[3] + 2 * x[1]] = bytes(2 * x[1]); dead.append(x)
            if o == body and x[0] not in fixed | others and len(leaves[x[0]]) == 1: empty.append((leaves[x[0]][0], x))
    whole, torn, tears = I, [], []      # loose { number of a part (05): box }: ours that a hit tears off there; the body is drawn without them. A shape without a dented form (12) does where there is no other: ours stays straight there
    for number, box in (loose or {}).items():
        T = patches(I, V, box); there = hangs_at(car, int(number, 16)); left, rooms = T, []
        for x, ls in there:
            if 12 in x[4] or not any(12 in y[4] for y, _ in there): rooms.append((fitting(x, left, I, V), x, ls)); left = [t for t in left if t not in rooms[-1][0]]
        if not T or left: print(f'  {sub}: nothing to tear off at {number}: {len(T)} triangles, room for {[(x[1] // 3, x[2]) for x, _ in there]}'); continue
        torn += rooms; tears.append(([(min(c), max(c)) for c in zip(*(V[I[t + j]][0] for t in T for j in range(3)))], T)); empty = [e for e in empty if e[1][0] not in {x[0] for x, _ in there}]
    gone = {t for T, *_ in torn for t in T}; own = {t for a, b in moves for t in range(a, b, 3)}; pad3 = lambda L: L + L[-1:] * (-len(L) % 192)      # never filled up with point 0: a draw is converted from its lowest point to its highest, and one that spans far more than it uses goes the slow way (rsx_live_draw.c, ld_direct_draw)
    order = [pad3([i for t in range(0, len(whole), 3) if t not in gone and t not in own for i in whole[t:t + 3]])] + [pad3(whole[a:b]) for a, b in moves] if moves else None; I = [i for q in order for i in q] if moves else [i for t in range(0, len(whole), 3) if t not in gone for i in whole[t:t + 3]]; fixed_n = len(order[0]) if moves else len(I)
    if len(V) > 65535: raise SystemExit('more than 65535 points')
    if (len(shade[0] if shade else I)) > 18300: raise SystemExit('more than about 6000 triangles throw the shadow: make shadow.obj (tools/cars/shade.py)')      # what throws it goes through the title's sorter (kind 1), whose room all vehicles share: 7000 a vehicle, and wheels and shadows of opponents went missing. The title's own throw it with some 500. The body that one sees is drawn directly (kind 7)
    used = {x[0] for _, x, _ in torn}; dead = list({x[0]: x for x in dead + bigs + shades if x[0] not in used}.values()); room = Room(car, ptr, main, vram, dead); left_ = [sum(b - a for a, b in f) for f in room.free]; none = [None, None]
    for x in dead:      # the emptied ones: one triangle without size, for their room is used
        if x in bigs or x in shades: continue
        side = 0 if x[4][0][2] else 1
        if none[side] is None: none[side] = room.put(side, bytes(128))
        struct.pack_into('>2I', main, x[0] + 0x20, 3, 3); struct.pack_into('>I', main, x[0] + 0x2C, none[side])
        if car.be(x[0] + 0x10) == 1: struct.pack_into('>H', main, x[0] + 0x28, 3)
    movers = []      # records for what moves: of the kind the body's is, their own leaf then shows another empty one
    for _ in moves:
        x = max((x for x in dead if x not in bigs + shades + movers and x[0] in fixed and set(x[4]) == set(bigs[0][4])), key=lambda x: (x[4][3][2] == bigs[0][4][3][2], x[1])); movers.append(x)
    for x in movers:
        for l in leaves[x[0]]: struct.pack_into('>i', main, l + 8, next(y[0] for y in dead if y not in bigs + shades + movers and y[0] in fixed and set(y[4]) == set(x[4])) - l - 8)
    for q, ni, nv, ia, st in bigs + shades + movers:
        tint = tint_of(car, st, burns) if 3 in st else None
        if done is None:
            at_i = room.put(0, struct.pack('>%dH' % len(I), *I)); bent = box_of(V); at_p = room.put(0, b''.join(struct.pack('>6h', *(round(c / k) for c in (*p, *crumple(p, bent)))) for p, *_ in V)); at_v = room.put(1, looks(I, V, tint)); done = True      # the points twice: the second time their dented form
        if shade and (q, ni, nv, ia, st) in shadow and set(st) == {0}:
            J, W = shade; ks = max(abs(c) for p, *_ in W for c in p) / 32000
            if low is None: low = room.put(0, struct.pack('>%dH' % len(J), *J)), room.put(0, points(W, ks, 1))
            struct.pack_into('>4f', main, q, 0, 0, 0, ks); struct.pack_into('>2I', main, q + 0x20, len(J), len(W)); struct.pack_into('>I', main, q + 0x2C, low[0]); struct.pack_into('>H', main, q + 0x28, len(W)); main[q + 0x34] = 6; struct.pack_into('>I', main, q + 0x38, low[1]); continue
        m_ = next((i for i, x in enumerate(movers) if x[0] == q), None); from_ = 0 if m_ is None else sum(map(len, order[:m_ + 1])); count = len(order[m_ + 1]) if m_ is not None else fixed_n if q == bigs[0][0] else len(I)
        struct.pack_into('>4f', main, q, 0, 0, 0, k); struct.pack_into('>I', main, q + 0x20, count); struct.pack_into('>I', main, q + 0x24, len(V)); struct.pack_into('>I', main, q + 0x2C, at_i + 2 * from_)
        if m_ is not None: struct.pack_into('>i', main, q + 0x14, car.to(bigs[0][0] + 0x14) - q - 0x14)
        if car.be(q + 0x10) == 1: struct.pack_into('>H', main, q + 0x28, len(V))      # how many points are worked on: with the old number most of ours stay out
        where = {0: (12, at_p), 12: (12, at_p + 6), 3: (20, at_v), 2: (20, at_v + 4), 11: (20, at_v + 7), 8: (20, at_v + 12), 9: (20, at_v + 16)}
        for j in range(len(st)):
            o = q + 0x30 + 12 * j; what = car.h(o); plain = (q, ni, nv, ia, st) in shadow and what or (q, ni, nv, ia, st) in cover and what == 3      # step 0: what its first point had, for all
            step, at = (0, car.be(o + 8)) if plain else where[what]
            if not plain and what not in (0, 12) and st[what][2]:      # this part looks for them in the .ngp
                if near is None: near = room.put(0, looks(I, V, tint))
                at += near - at_v
            main[o + 4] = step; struct.pack_into('>I', main, o + 8, at)
    if places_ or moves:      # a body much larger than the base's: what is told to be out of sight goes by these
        for o in (body, wreck): struct.pack_into('>4f', main, o + 0x10, *(b_ := box20(V))[:3], b_[3] + 1)
        for x in bigs + shades:
            for o in (body, wreck):
                for l in car.leaves(o, True):
                    if car.to(l + 8) == x[0]: struct.pack_into('>20f', main, l + 0x10, *box20(V))
    if moves:
        big = leaves[bigs[0][0]]; n_ = end(main); rel = lambda word, node: struct.pack('>i', node - word); o = n_; out_ = bytearray(); inner = None
        for i in range(len(moves))[::-1]:      # the last first: leaf, a group with the next node in it, the node 0E
            W = [V[j] for j in set(order[i + 1])]; at = n_ + len(out_); leaf = at; out_ += bytes(main[big[0]:big[0] + 8]) + rel(at + 8, movers[i][0]) + bytes(main[big[0] + 12:big[0] + 16]) + struct.pack('>20f', *box20(W)) + bytes(16)
            at = n_ + len(out_); kids = [leaf] + ([inner] if inner else []); out_ += bytes([9, len(kids), 0, 0]) + bytes(4) + b''.join(rel(at + 8 + 4 * j, k_) for j, k_ in enumerate(kids)); out_ += bytes(-len(out_) % 16); group = at
            inner = n_ + len(out_); out_ += bytes([0xE, 1, 0, 0]) + bytes(4) + struct.pack('>12f', 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0) + rel(inner + 0x38, group) + (b'SYMV' if not i else bytes(4))
        for l in big:
            at = n_ + len(out_); out_ += bytes([9, 2, 0, 0]) + bytes(4) + rel(at + 8, l) + rel(at + 12, inner); ways = [o + a for o in all_nodes(car, body) for a in car.kids(o) if car.to(o + a) == l]
            for w_ in ways: struct.pack_into('>i', main, w_, at - w_)
        main += out_; print(f'  {sub}: {len(moves)} parts move, {[len(q) // 3 for q in order]} triangles')
    for make, what in ((axles, ahead), (mounts, places)):
        nodes, links = make(car, body, what, end(main)); main += nodes
        for at, v in links: struct.pack_into('>i', main, at, v)
    q, *_, st = bigs[0]; tint = tint_of(car, st, burns); skin = car.to(q + 0x14)
    for T, x, ls in torn: refill(car, main, vram, ls, x, T, whole, V, tint, skin)
    if torn: print(f'  {sub}: hits can tear off {len(gone)} triangles in {len(tears)} parts')
    debris(car, main, vram, whole, V, tint, skin, hold, tears)
    for at, x in wheels(car, places_) if places_ else track(car, body, wide): struct.pack_into('>f', main, at, x)
    if wheel:
        J, W = wheel; f = max(abs(c) for p, *_ in W for c in p) / 32000; at_i = room.put(0, struct.pack('>%dH' % len(J), *J)); at_p = room.put(0, points(W, f, 1)); at_v = {}; faces = list({x[0]: (x, h) for o in ([body] + [o for o in car.scenes if o != body] if places_ else [body]) for x, h in rims(car, o)}.values())
        for o in car.scenes if places_ else ():      # the title's tyres are gone, those of the wheels that fly off too
            no, on = tyres(car, o)
            for x in no: struct.pack_into('>2I', main, x[0] + 0x20, 3, 3); struct.pack_into('>I', main, x[0] + 0x2C, room.put(0 if x[4][0][2] else 1, bytes(128)))
            for l in on: struct.pack_into('>20f', main, l + 0x10, *box20(W))
        for (q, _, _, _, st), half in faces:
            half = 0 if places_ else half; struct.pack_into('>4f', main, q, -half, 0, 0, f); struct.pack_into('>i', main, q + 0x14, skin - q - 0x14); struct.pack_into('>2I', main, q + 0x20, len(J), len(W)); struct.pack_into('>H', main, q + 0x28, len(W)); struct.pack_into('>I', main, q + 0x2C, at_i)
            for j in range(len(st)):
                o = q + 0x30 + 12 * j; what = car.h(o); own = st[what][2]
                if what and own not in at_v: at_v[own] = room.put(0 if own else 1, looks(J, W, tint))
                if what == 10: main[o + 1] = 11      # the body's material wants this one
                step, at = (6, at_p) if not what else (20, at_v[own] + {3: 0, 2: 4, 10: 7, 8: 12, 9: 16}[what]); main[o + 4] = step; struct.pack_into('>I', main, o + 8, at)
        print(f'  {sub}: {len(faces)} rims are ours, {len(J) // 3} triangles')
    lit = []
    if glow:      # what shines by itself: the two materials of the rear lamps, which our body does not use ("glass": false); their picture becomes ours (below), and the light they add, the same on all of a part, gets the colours of car.json (glow)
        lit = sorted({car.to(x + 0x14) for x, v in lamp_shapes(car).items() if v == 'rear'})[::-1]
        for m, c in zip(lit, glow):
            at = [o for o in range(m - 0x1E0, m, 4) if car.be(o) == 0x01C4CF27]
            if len(at) != 2: raise SystemExit("the rear lamps' material does not lie as this tool knows it")
            for o in at: struct.pack_into('>3f', main, o + 0x1C, 1, 1, 1); struct.pack_into('>3f', main, o + 0x2C, *c)
    if thrown: at = shot(car, main, vram, bigs[0], empty, *thrown, tint, end, room, glow=lit[0] if lit else None, poses=poses); poses and shot(car, main, vram, bigs[0], empty, *thrown, tint, end, room, SHOT + 1, None, at, poses); glow and shot(car, main, vram, bigs[0], empty, *thrown, tint, end, room, SHOT + 1, lit[1], at)
    if paint:
        w, data = read_dds(paint); mats = {car.to(x[0] + 0x14) for x in bigs} | set(lit); slots = [s for m in mats for s in car.slots(m)]
        mine = lambda t: pics[t][0] in (0, 1); wide = sorted({t for _, t in slots if mine(t) and car.h(t + 8) >= 512}); skin = min(wide, key=lambda t: struct.unpack_from('>I', car.g, t + 0x14)[0]); g0 = pics[skin][0]
        flats = [t for t in pics if car.h(t + 8) == 8]; flatn = next((t for t in flats if pics[t][0] == g0), None) or next(t for t in flats if (car.g if car.g[t + 14] else car.v)[(o := car.be(t + 0x14)):o + 2] == b'\x80\x7f'); free = [t for t, (g, u) in pics.items() if g == g0 and u <= names and t not in wide and car.g[t + 13] == 1 and car.g[t + 14] == 0]
        spare = max(free, key=lambda t: car.h(t + 8)); n = w.bit_length(); size = car.h(skin + 8)
        while w > size: data = data[w * w:]; w //= 2; n -= 1      # the size the base's paint has
        at = room.put(1, data); main[spare:spare + 2] = bytes([0x88, n]); struct.pack_into('>2H', main, spare + 8, w, w); struct.pack_into('>I', main, spare + 0x14, at)
        for at, t in slots:
            if t == skin: struct.pack_into('>i', main, at, spare - at)
            elif t in wide: struct.pack_into('>i', main, at, flatn - at)
        print(f'  paint {w} x {w} in the place of picture {spare:x}; the title goes on painting {skin:x}')
    end(main); end(vram); car.g, car.v = main, bytes(vram); r = ROOM[sub]
    if len(main) > r[0] - SPARE or len(vram) > r[1]: raise SystemExit(f'{sub}: too large for the pager: .ngp {len(main)} of {r[0] - SPARE}, .vram {len(vram)} of {r[1]}')
    print(f'  {sub}: {len(whole) // 3} triangles, {len(V)} points, shadow {len(shade[0]) // 3 if shade else len(I) // 3}; room of the base used again: {left_[0] - sum(b - a for a, b in room.free[0])} of {left_[0]}, {left_[1] - sum(b - a for a, b in room.free[1])} of {left_[1]}; .ngp {len(main)} of {r[0] - SPARE}, .vram {len(vram)} of {r[1]}')

class Room:
    """where new data goes: first into what the emptied shapes of the base leave, then behind the end. The base's body is some 380 KB in the .ngp and 600 KB in the .vram of rcars, where place is dear"""
    def __init__(s, car, ptr, main, vram, dead):
        s.d = (main, vram); s.free = ([], []); q = {x[0] for x in dead}; w = struct.unpack('>%dI' % (len(ptr) // 4), ptr)[6:]; own = {o for x in q for o in range(x + 0x2C, x + 0x30 + 12 * 12, 4)}
        spans = lambda x: [(0 if x[4][0][2] else 1, x[3], x[3] + 2 * x[1])] + [(0 if m else 1, at, at + step * x[2]) for _, step, m, at in x[4].values()]
        live = [t for o in car.scenes for x in car.shapes(o) if x[0] not in q for t in spans(x)]; starts = {car.be(o) for o in w if o + 4 <= len(car.g) and o not in own}
        for side in (0, 1):
            L = sorted((a, b) for x in dead for i, a, b in spans(x) if i == side); run = []
            for a, b in L:
                if run and a <= run[-1][1] + 128: run[-1][1] = max(run[-1][1], b)
                else: run.append([a, b])
            keep = sorted({c for a, b in run for i, c, e in live if i == side and c < b and e > a} | {v for v in starts if any(a <= v < b for a, b in run)}); ends = {c: max([e for i, c2, e in live if i == side and c2 == c] or [c + 128]) for c in keep}
            for a, b in run:      # what others still use splits a piece in two; a place nobody tells the length of ends the piece there
                at = a
                for c in keep:
                    if not a <= c < b and not (c < a < ends[c]): continue
                    if c > at: s.free[side].append([at, c])
                    known = any(i == side and c2 == c for i, c2, _ in live); at = max(at, ends[c]) if known else b
                if at < b: s.free[side].append([at, b])
            s.free[side][:] = [[a + 127 & ~127, b] for a, b in s.free[side] if b - (a + 127 & ~127) >= 512]
    def put(s, side, data):
        fits = [f for f in s.free[side] if f[1] - f[0] >= len(data)]; d = s.d[side]
        if fits: f = min(fits, key=lambda f: f[1] - f[0]); at = f[0]; d[at:at + len(data)] = data; f[0] = at + len(data) + 127 & ~127; return at
        d += bytes(-len(d) % 128); at = len(d); d += data; return at

def number_as(car, number):
    """the title takes a vehicle's kind (special weapon, opponents' thinking) from the number of the scenes in its file: with another vehicle's number there, the files of one are driven as the other (src/our_cars.cpp: base and body)"""
    mine = car.h(car.body() + 4)
    if not number: return
    for o in car.scenes:
        if car.h(o + 4) == mine: struct.pack_into('>H', car.g, o + 4, number)
    # the table of the skeletons (its place at +28: how many, then rows of 8 with the number at +4) is searched by the same number (func_0066849C), and the node 03 over the moving parts bears it: without them no part moves, and the weapon that is chosen is not shown
    at = car.to(0x28); rows = [at + 4 + 8 * i for i in range(car.h(at))]; mover = [o for o in range(0x24, min(len(car.g), 0x20000), 4) if car.be(o) == 0x03010000 and car.h(o + 4) == mine and not car.h(o + 6)]
    if [car.h(o) for o in rows].count(mine) != 1 or len(mover) != 1: raise SystemExit('the skeleton does not lie as this tool knows it')
    for o in (next(o for o in rows if car.h(o) == mine), mover[0] + 4): struct.pack_into('>H', car.g, o, number)
HD = os.path.join(HERE, 'hd', 'realesrgan')
def sharp(src, out, size=4096):
    """the colours four times as large by Real-ESRGAN, then `size`; the shine (clear layer) only resized: it holds no drawing"""
    import io, subprocess, tempfile
    from PIL import Image
    exe = os.path.join(HD, 'realesrgan-ncnn-vulkan.exe'); im = Image.open(src).convert('RGBA'); rgb = im.convert('RGB')
    if os.path.exists(exe):
        with tempfile.TemporaryDirectory() as t:
            a, b = os.path.join(t, 'a.png'), os.path.join(t, 'b.png'); rgb.save(a); subprocess.run([exe, '-i', a, '-o', b, '-n', 'realesrgan-x4plus', '-s', '4', '-m', os.path.join(HD, 'models')], check=True, capture_output=True); big = Image.open(b).convert('RGB').resize((size, size), Image.LANCZOS)
    else: print('Real-ESRGAN is not there (python tools/hd/setup_hd.py fetches it): the picture is only resized'); big = rgb.resize((size, size), Image.LANCZOS)
    big.putalpha(im.getchannel('A').resize((size, size), Image.BICUBIC)); d = b''
    while big.width > 1024: t = io.BytesIO(); big.save(t, 'DDS', pixel_format='DXT5'); d += t.getvalue()[128:]; big = big.resize((big.width // 2, big.height // 2), Image.BOX)
    d = lzma.compress(b''.join(d[k::16] for k in range(16)), preset=9)      # the first bytes of all cells, the second ones ...: that packs best
    with open(out, 'wb') as f: f.write(d)
    print(out, len(d))
def textures(paint, out):
    """the large paint under the names the renderer asks for: ours at the size of cars and vehicle select, the smaller one of rcars shows the same (alias.txt)"""
    big = paint[:-4] + '_hd.xz'
    if not os.path.exists(big): return
    sys.path.insert(0, os.path.join(HERE, 'tools', 'hd')); from setup_hd import texture_name
    w, d = read_dds(paint); name = lambda d, w: f'{texture_name(d):016X}_{w}x{w}'; os.makedirs(out, exist_ok=True); full = name(d, w)
    b = lzma.decompress(open(big, 'rb').read()); n = len(b) // 16; o = bytearray(16 * n); size, left = w, len(b)
    for k in range(16): o[k::16] = b[k * n:(k + 1) * n]
    while left > 0: size *= 2; left -= size * size      # the sizes above our paint's own
    head = bytearray(open(paint, 'rb').read(128)); struct.pack_into('<3I', head, 12, size, size, size * size); struct.pack_into('<I', head, 28, size.bit_length())
    with open(f'{out}/{full}.dds', 'wb') as f: f.write(head + o + d)
    with open(f'{out}/alias.txt', 'w') as f:
        while w > 256: d = d[w * w:]; w //= 2; f.write(f'{name(d, w)} {full}\n')
    print('  large paint:', full)

KEEP = {918: (0x46E90, 0x46E10, 0x46F10, 0x46F90)}      # ui.ngp: Vermin's rat rocket; the first, the rocket itself, takes our own model, which is drawn the same way round and from the same middle
OWN = {0: (0x208000, 0xF8000), 1: (0, 0x60000), 2: (0x60000, 0x68000), 3: (0xC8000, 0x80000), 4: (0x148000, 0xC0000)}      # each vehicle's room in the 3 MB of our own (src/our_cars.cpp): where, how much
# the paints go into three large pictures only 920 uses (free, below): the first vehicle's into 0; the others' at half the size (the renderer shows the large one all the same), three fit into one: which picture, where in it. Left: two places in 1
HALF = {1: (2, 0), 2: (1, 0x40000), 3: (2, 0x56000), 4: (2, 0xAC000)}
def menu(car, I, V, paint, hold, number, out, ahead=(), thrown=None, L=None, glass=(), moved=(), room_no=0, wheel=None, wide=None, places_=None, man=None):
    """our body for vehicle select (src/our_cars.cpp puts it in). The bodies there lie in ui/ui.psarc, all at once and always loaded; that of 920, a limousine nobody can choose, gives its room: nodes of ours (axles) go where its largest shapes
    were, the paint into pictures only it uses. All else, points, indices and what the points look like, goes to memory of our own: a place for each vehicle, for split screen shows two at once (room_no; car.json: room). Then words of the base's scene are pointed at them. The file, little-endian: SYEM, 4, base, its scene, a picture record, that picture's place in the file, then
    how many blocks, each { 0 main .ngp | 1 .vram | 2 our own memory, place, length, bytes }, and how many words, each { place, what it is in the file, what it becomes, 0 as it is | 1 a place in the .ngp | 2 in the .vram | 3 was in the .ngp, becomes one in our own memory | 4 the same, was in the .vram }. Behind them, if what the special weapon throws moves while it is shown (man: how many points, where it stands, the step of its poses): MOVE, place of its points in our own memory, how many, origin and step of the body's points, place, step of the poses"""
    at = {car.h(o + 4): o for o in car.scenes}; scene, room = at[number], at[920]; thrown = thrown if number in KEEP else None; use = {}; blocks, words = [], []; k = 2 ** -7; org = [math.floor(min(p[c] for p, *_ in V)) + 256 for c in range(3)]      # as the title has them
    for i, o in enumerate(car.scenes):
        for x in car.shapes(o):
            for _, t in car.slots(car.to(x[0] + 0x14)): use.setdefault(t, set()).add(o)
    free = sorted((t for t, u in use.items() if u == {room} and car.g[t] == 0x88 and car.h(t + 8) == 1024 and car.g[t + 1] == 11 and car.g[t + 14] == 0))
    taken = {car.be(t + 0x14) for t, u in use.items() if u != {room}}; free = [t for t in free if car.be(t + 0x14) not in taken]
    if len(free) < 2: raise SystemExit('ui.ngp: not the pictures this tool knows')
    fixed = {x[0] for x in car.shapes(scene, False)}; big = max((x for x in car.shapes(scene) if x[0] in fixed), key=lambda x: x[1]); q, ni, nv, ia, st = big; body = [x for x in car.shapes(room) if x[4][0][2]]
    lo = min(min(x[3], x[4][0][3]) for x in body); hi = max(max(x[3] + 2 * x[1], x[4][0][3] + x[4][0][1] * x[2]) for x in body)
    others = [x for o in car.scenes if o != room for x in car.shapes(o) if x[4][0][2]]
    if any(lo < e and s < hi for x in others for s, e in ((x[3], x[3] + 2 * x[1]), (x[4][0][3], x[4][0][3] + x[4][0][1] * x[2]))): raise SystemExit('ui.ngp: 920 does not lie by itself')
    mine = [x for x in car.shapes(scene) if L and lamp_size(car, x) in glass]; gone = [x for x in car.shapes(scene) if x[0] != big[0] and x not in mine and not stays(car, x, hold) and (thrown or x[0] not in KEEP.get(number, ()))]; pad = lambda d: d + bytes(-len(d) % 128); word = lambda o, v, kind: words.append((o, car.be(o), v & 0xFFFFFFFF, kind))
    tint = bytes((car.g if st[3][2] else car.v)[st[3][3]:st[3][3] + 3]); lo = lo + 127 & ~127
    if room_no not in OWN: raise SystemExit('vehicle select: no place for one more vehicle yet')
    nodes_at, nodes_most = lo, hi - lo; lo, hi = OWN[room_no][0], sum(OWN[room_no]); near, far = 3, 4; none = lo; idx = lo + len(pad(bytes(2 * max(x[1] for x in gone)))); m = pad(bytes(idx - lo) + struct.pack('>%dH' % len(I), *I)); pts = lo + len(m); m = pad(m + points(V, k, 1, org)); hung, links = axles(car, scene, ahead, nodes_at)
    if len(hung) > nodes_most: raise SystemExit('ui.ngp: too many nodes')
    look = looks(I, V, tint); own = next(x for x in car.shapes(scene) if x[0] == KEEP[number][0]) if thrown else None
    if own: gone.remove(own); J, W = thrown; k2 = max(abs(c) for p, *_ in W for c in p) / 32000; idx2 = lo + len(m); m = pad(m + struct.pack('>%dH' % len(J), *J)); pts2 = lo + len(m); m = pad(m + points(W, k2, 1)); look = pad(look); look2 = len(look); look += looks(J, W, tint)
    def nodes(o, seen):
        if o and not o & 3 and 0 < car.g[o] < 0x20 and o not in seen:
            seen.add(o)
            for a in car.kids(o): nodes(car.to(o + a), seen)
        return seen
    n = 0
    for o in sorted(nodes(scene, set())) if L else ():      # the lights themselves (nodes 19: glow and what lies on the road) and the seats: nodes 02 and 0E that stand where the base has its places (which do not move the driver here: src/our_cars.cpp, driver)
        place = {2: 8, 0xE: 0x2C}.get(car.g[o]); have = car.f(o + place, 3) if place else None
        to = next((b for a, b in moved if have and abs(a[0] - have[0]) < .06 and abs(a[1] - have[1]) < .1 and abs(a[2] - have[2]) < .4), None)
        if not to and have and car.g[o] == 0xE and any(car.g[car.to(o + a)] == 0x19 for a in car.kids(o)): to = next((b for a, b in moved if a[1] > 0 and abs(a[0] - have[0]) < .06 and abs(a[1] - have[1]) < 1 and abs(a[2] - have[2]) < .1), None)      # esport: its light stands behind the lamp
        if to: [word(o + place + 4 * i, struct.unpack('>I', struct.pack('>f', c))[0], 0) for i, c in enumerate(to)]; n += 1
    if L: print(f'vehicle select: {n} places of lights and seats')
    for x in mine:      # the lamps' glass, moved to our body's lamps: the points alone
        P = relamp(car, x, L); f = max(abs(c) for p in P for c in p) / 32000; o = next(x[0] + 0x30 + 12 * j for j in range(12) if car.h(x[0] + 0x30 + 12 * j) == 0)
        for i, c in enumerate((0, 0, 0, f)): word(x[0] + 4 * i, struct.unpack('>I', struct.pack('>f', c))[0], 0)
        word(o + 4, 6 << 24 | car.be(o + 4) & 0xFFFFFF, 0); word(o + 8, lo + len(m), near); m = pad(m + b''.join(struct.pack('>3h', *(round(c / f) for c in p)) for p in P))
    if wheel:
        J, W = wheel; fw = max(abs(c) for p, *_ in W for c in p) / 32000; at_i = lo + len(m); m = pad(m + struct.pack('>%dH' % len(J), *J)); at_p = lo + len(m); m = pad(m + points(W, fw, 1)); look = pad(look); at_l = len(look); look += looks(J, W, tint)
    w, data = read_dds(paint); t_look = free[1]; t_paint = [free[0], free[2], *sorted((t for t, u in use.items() if u == {room} and car.g[t] == 0x88 and car.h(t + 8) == 256 and car.g[t + 14] == 0), reverse=True)][room_no]; v = lo + len(m); at_look = v; m += look
    if lo + len(m) > hi or w != 1024: raise SystemExit(f'vehicle select has room for {hi - lo} bytes, the body needs {len(m)}; its paint has to be 1024 x 1024')
    where_p = car.be(t_paint + 0x14)
    if room_no in HALF:
        where_p, data = car.be(free[HALF[room_no][0]] + 0x14) + HALF[room_no][1], data[w * w:]; word(t_paint, 0x88 << 24 | 10 << 16 | car.h(t_paint + 2), 0); word(t_paint + 8, 512 << 16 | 512, 0); word(t_paint + 0x14, where_p, 2)
    blocks += [(2, lo, m), (1, where_p, data)] + ([(0, nodes_at, hung)] if hung else [])
    for i, f in enumerate((*org, k)): word(q + 4 * i, struct.unpack('>I', struct.pack('>f', f))[0], 0)
    word(q + 0x20, len(I), 0); word(q + 0x24, len(V), 0); word(q + 0x28, len(V) << 16 | car.h(q + 0x2A), 0); word(q + 0x2C, idx, near)
    def streams(q, st, pts, v, tangent):
        where = {0: (6, pts), 3: (20, v), 2: (20, v + 4), 11: (20, v + 7), 8: (20, v + 12), 9: (20, v + 16), 10: (20, v + tangent)}      # the byte 1 before the place: it is in main memory, not in the card's
        for j in range(len(st)): o = q + 0x30 + 12 * j; step, to = where[car.h(o)]; word(o + 4, step << 24 | car.be(o + 4) & 0xFF00FF | 0x100, 0); word(o + 8, to, near if car.g[o + 6] else far)
    streams(q, st, pts, v, 16)
    if own:      # what the special weapon throws, on the roof: in the body's paint
        q2 = own[0]
        for i, f in enumerate((0, 0, 0, k2)): word(q2 + 4 * i, struct.unpack('>I', struct.pack('>f', f))[0], 0)
        word(q2 + 0x14, car.to(q + 0x14) - q2 - 0x14, 0); word(q2 + 0x20, len(J), 0); word(q2 + 0x24, len(W), 0); word(q2 + 0x28, len(W) << 16 | car.h(q2 + 0x2A), 0); word(q2 + 0x2C, idx2, near); streams(q2, own[4], pts2, v + look2, 7)
    for x in gone: word(x[0] + 0x2C, none, near)
    for at, x in wheels(car, places_) if places_ else track(car, scene, wide): word(at, struct.unpack('>I', struct.pack('>f', x))[0], 0)
    if places_ and wheel:
        no, on = tyres(car, scene)
        for x in no: word(x[0] + 0x2C, none, near)
        for l in on: [word(l + 0x10 + 4 * i, struct.unpack('>I', struct.pack('>f', c))[0], 0) for i, c in enumerate(box20(W))]
        for l in car.leaves(scene, True):
            if car.to(l + 8) == q: [word(l + 0x10 + 4 * i, struct.unpack('>I', struct.pack('>f', c))[0], 0) for i, c in enumerate(box20(V))]
        [word(scene + 0x10 + 4 * i, struct.unpack('>I', struct.pack('>f', c))[0], 0) for i, c in enumerate(box20(V)[:4])]
    for (q3, _, _, _, st3), half in rims(car, scene) if wheel else ():
        half = 0 if places_ else half
        for i, c in enumerate((-half, 0, 0, fw)): word(q3 + 4 * i, struct.unpack('>I', struct.pack('>f', c))[0], 0)
        word(q3 + 0x14, car.to(q + 0x14) - q3 - 0x14, 0); word(q3 + 0x20, len(J), 0); word(q3 + 0x24, len(W), 0); word(q3 + 0x28, len(W) << 16 | car.h(q3 + 0x2A), 0); word(q3 + 0x2C, at_i, near); streams(q3, st3, at_p, v + at_l, 7)
        o = next(q3 + 0x30 + 12 * j for j in range(len(st3)) if car.h(q3 + 0x30 + 12 * j) == 10); word(o, 11 << 16 | car.h(o + 2), 0)
    for at, v in links: word(at, v, 0)
    slots = list(car.slots(car.to(q + 0x14))); wide = {t for _, t in slots if car.h(t + 8) >= 512}; skin = min(wide, key=lambda t: car.be(t + 0x14)); flatn = next(t for t in use if car.g[t] == 0x88 and car.h(t + 8) == 8 and bytes(car.v[car.be(t + 0x14):car.be(t + 0x14) + 2]) == b'\x80\x7f')      # the picture of a surface without dents
    for o, t in slots:
        if t in wide: word(o, (t_paint if t == skin else flatn) - o, 0)
    d = b'SYEM' + struct.pack('<6I', 4, number, scene, t_look, car.be(t_look + 0x14), len(blocks)) + b''.join(struct.pack('<3I', a, b, len(c)) + c + bytes(-len(c) % 4) for a, b, c in blocks) + struct.pack('<I', len(words)) + b''.join(struct.pack('<4I', *x) for x in words)
    if man: d += b'MOVE' + struct.pack('<2I8f', pts + 6 * (len(V) - man[0]), man[0], *org, k, *man[1], man[2])
    with open(out, 'wb') as f: f.write(d)
    print(f'vehicle select: {len(words)} words, {len(m)} of {hi - lo} bytes of our own memory, {len(gone)} shapes of the base hidden, {len(car.shapes(scene)) - 1 - len(gone)} stay, {len(mine)} of them lamps')

def sounds(bank, folder, kind):
    """our recordings into a copy of the base's sound bank. The bank: +10 where the recordings begin, each with a head of 128 bytes { 1, 3, kbit/s (+08), rate (+0C), 3, 1, 1, bytes of a frame (+1C), samples to skip, samples (+24), .., bytes (+34) }, then plain MP3.
    A list before them says which sound plays which and for how long, so ours have to be of the same length. FOLDER/c00.mp3: the first recording of audio/cars, r00.mp3 of audio/rcars; where none is, the base's stays"""
    d = bytearray(open(bank, 'rb').read()); be = lambda o: struct.unpack_from('>I', d, o)[0]; at, k, n = be(16), 0, 0
    while at + 128 <= len(d) and (be(at), be(at + 4)) == (1, 3) and be(at + 8) in (48, 64, 96):
        size, p = be(at + 0x34), os.path.join(folder, '%s%02d.mp3' % (kind, k))
        if os.path.exists(p):
            m = open(p, 'rb').read()
            if len(m) != size or m[:3] != bytes(d[at + 128:at + 131]): raise SystemExit(f'{p}: {len(m)} bytes, the bank has {size}, or another kind of MP3')
            d[at + 128:at + 128 + size] = m; n += 1
        at += 128 + size; k += 1
        while at < len(d) and at + 4 <= len(d) and be(at) == 0: at += 4
    left = [f for f in os.listdir(folder) if f[0] == kind and f.endswith('.mp3') and int(f[1:3]) >= k]
    if left or not n: raise SystemExit(f'{bank}: {k} recordings found, no place for {left}')
    open(bank, 'wb').write(d); print(f'{bank}: {n} of {k} recordings are ours')
def all_cars(out, game, only=()):
    """data/cars/<name>/car.json: base and hold; body.obj, paint.dds, paint_hd.xz beside it. made.txt tells what the files were made of"""
    import subprocess
    top = os.path.join(HERE, 'data', 'cars'); bad = 0
    for new in sorted(os.listdir(top)):
        src = os.path.join(top, new); to = os.path.join(out, new); fresh = to + '.new'
        if not os.path.isfile(os.path.join(src, 'car.json')) or only and new not in only: continue
        car = json.load(open(os.path.join(src, 'car.json'))); h = hashlib.sha1(open(os.path.abspath(__file__), 'rb').read())
        for at, _, names in sorted(os.walk(src)):
            for f in sorted(names): h.update(f.encode() + open(os.path.join(at, f), 'rb').read())
        try:
            if open(os.path.join(to, 'made.txt')).read() == h.hexdigest(): print(new + ': done before'); continue
        except OSError: pass
        shutil.rmtree(fresh, ignore_errors=True)
        r = subprocess.run([sys.executable, os.path.abspath(__file__), 'make', car['base'], new, os.path.join(src, 'body.obj'), '--mod', fresh, '--paint', os.path.join(src, 'paint.dds'), '--hold=' + ','.join(map(str, car.get('hold', []))), '--axles=' + ','.join(map(str, car.get('axles', []))), *(['--lamps=' + json.dumps(car['lamps'])] if 'lamps' in car else []), *(['--mounts=' + json.dumps(car['mounts'])] if 'mounts' in car else []), *(['--loose=' + json.dumps(car['loose'])] if 'loose' in car else []), *(['--room', str(car['room'])] if 'room' in car else []), *(['--number', str(car['number'])] if 'number' in car else []), *(['--track=' + ','.join(map(str, car['track']))] if 'track' in car else []), *(['--wheels=' + json.dumps(car['wheels'])] if 'wheels' in car else []), *(['--moves=' + ','.join(car['moves'])] if 'moves' in car else []), *(['--wheel', os.path.join(src, 'wheel.obj')] if os.path.isfile(os.path.join(src, 'wheel.obj')) else []), *(['--shot', os.path.join(src, 'shot.obj')] if os.path.isfile(os.path.join(src, 'shot.obj')) else []), *(['--glow=' + json.dumps(car['glow'])] if 'glow' in car else []), *(['--shown=' + json.dumps(car['shown'])] if 'shown' in car else []), *(['--sounds', os.path.join(src, 'sounds')] if os.path.isdir(os.path.join(src, 'sounds')) else []), '--game', game])
        if r.returncode: bad += 1; print(new + ': could not be made'); shutil.rmtree(fresh, ignore_errors=True); continue
        with open(os.path.join(fresh, 'made.txt'), 'w') as f: f.write(h.hexdigest())
        shutil.rmtree(to, ignore_errors=True); os.replace(fresh, to); print(new + ': made')
    return bad

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); ap.add_argument('do', choices=('info', 'obj', 'make', 'sharp', 'all')); ap.add_argument('base'); ap.add_argument('rest', nargs='*')
    ap.add_argument('--from', dest='sub', default='cars'); ap.add_argument('--game', default=os.path.join(HERE, 'input', 'PS3_GAME', 'USRDIR')); ap.add_argument('--mod'); ap.add_argument('--paint'); ap.add_argument('--sounds', help='folder with recordings of our own for the sound bank: c00.mp3, r00.mp3'); ap.add_argument('--shot', help='an .obj: what the special weapon throws, in the same paint'); ap.add_argument('--lamps', type=json.loads, help='where our body has its lamps and exhausts: see relamp'); ap.add_argument('--mounts', type=json.loads, help='how far the places of the shown weapons move: see mounts'); ap.add_argument('--loose', type=json.loads, help='JSON (car.json: loose): parts of ours a hit tears off'); ap.add_argument('--number', type=int, help='the number the vehicle has in the match, if not the base\'s: number_as'); ap.add_argument('--room', type=int, default=0, help='0 to 4: which vehicle of ours it is in the room for vehicle select'); ap.add_argument('--shown', type=json.loads, help='car.json: shown, [x, y, z]: in vehicle select the model of the special weapon stands there'); ap.add_argument('--menu', action='store_true', help='only the part for vehicle select'); ap.add_argument('--glow', type=json.loads, help='two colours: what the special weapon throws shines by itself, in the first for the first weapon, in the second for the second (esport)'); ap.add_argument('--wheel', help='an .obj: rim and side of the tyre, in the same paint: wheel_face'); ap.add_argument('--track', type=lambda t: [float(x) for x in t.split(',')], help='how far from the middle front and rear wheels are drawn'); ap.add_argument('--wheels', type=json.loads, help='car.json: wheels, where front and rear wheels stand; wheel.obj is then the whole wheel: see wheels'); ap.add_argument('--moves', default=[], type=lambda t: t.split(','), help='objects of BODY.obj that move in the match, each hung on the one before: see dress'); ap.add_argument('--hold', type=lambda t: [float(x) for x in t.split(',') if x]); ap.add_argument('--axles', default=[], type=lambda t: [float(x) for x in t.split(',') if x]); A = ap.parse_args()
    if A.do == 'all': sys.exit(all_cars(A.base, A.game, A.rest))
    if A.do == 'sharp': sharp(A.base, A.rest[0]); return
    if A.do != 'make':
        f = files(A.game, A.sub, A.base); car = Car(f['ngp'], f['vram']); body = car.body(); xs = car.shapes(body); fast = {x[0] for x in car.shapes(body, False)}; pts = [car.point(x, i) for x in xs if x[0] in fast and x[1] >= 300 for i in set(car.index(x))]
        if A.do == 'obj':
            with open(A.rest[0], 'w') as o:
                at = 1
                for x in xs:
                    I = car.index(x); used = sorted(set(I)); no = {i: at + k for k, i in enumerate(used)}; at += len(used); t = x[4].get(8); o.write(f'o shape_{x[0]:x}\n')
                    for i in used: o.write('v %.5f %.5f %.5f\n' % tuple(car.point(x, i)))
                    for i in used: u = struct.unpack_from('>2e', car.g if t[2] else car.v, t[3] + t[1] * i) if t and t[0] == 3 else (0, 0); o.write('vt %.5f %.5f\n' % (u[0], 1 - u[1]))
                    for k in range(0, len(I) - 2, 3): o.write('f ' + ' '.join(f'{no[i]}/{no[i]}' for i in I[k:k + 3]) + '\n')
            print(A.rest[0]); return
        for i, o in enumerate(car.scenes): print(f'scene {i:3}  number {car.h(o + 4):5}  triangles {sum(x[1] for x in car.shapes(o)) // 3:6}' + ('   <- the body' if o == body else ''))
        for q, ni, nv, ia, st in xs: print(f'  shape {q:6x}  triangles {ni // 3:5}  points {nv:5}  material {car.to(q + 0x14):6x}  streams {sorted(st)}' + ('' if q in fast else '  (can come off)'))
        if pts: print('box of the fixed body: ' + '  '.join('%s %.2f to %.2f' % (c, min(p[k] for p in pts), max(p[k] for p in pts)) for k, c in enumerate(('x across', 'y ahead', 'z up'))))
        r = ROOM[A.sub]; print(f"room: .ngp {len(f['ngp'])} of {r[0]}, .vram {len(f['vram'])} of {r[1]}"); return
    new, obj = A.rest
    if not (0 < len(new) <= 8 and new.isalnum() and new.islower()) or not A.mod: raise SystemExit('NEW: at most 8 small letters or numbers; --mod DIR is needed')
    I, V = read_obj(obj); I2, V2 = I, V
    if A.shown:      # vehicle select: what the special weapon throws at the place where it waits, part of the body
        J, W = read_obj(A.shot); I2 = I + [len(V) + j for j in J]; V2 = V + [(tuple(a + b for a, b in zip(p, A.shown)), *w) for p, *w in W]
    P = read_poses(os.path.join(os.path.dirname(A.shot), 'shot.poses')) if A.shot else None; step = max(abs(c) for p in P for q in p for c in q) / 32000 if P else 0      # in the steps the points of shot() have
    if A.paint:
        f = files(A.game, 'cars', A.base); c = Car(f['ngp'], f['vram']); number = c.h(c.body() + 4); ls = lamp_shapes(c) if A.lamps and A.lamps.get('glass', True) else {}; glass = {lamp_size(c, x) for x in c.shapes(c.body()) if x[0] in ls}; moved = [m for sub in ('cars', 'rcars') for m in lamps((lambda f: Car(f['ngp'], f['vram']))(files(A.game, sub, A.base)), A.lamps)[1]] if A.lamps else []; f = files(A.game, 'ui', 'ui'); os.makedirs(A.mod, exist_ok=True); menu(Car(f['ngp'], f['vram']), I2, V2, A.paint, A.hold, number, f'{A.mod}/menu.bin', A.axles, read_obj(A.shot) if A.shot else None, A.lamps, glass, moved, A.room, wheel_face(A.wheel) if A.wheel else None, A.track, A.wheels, (len(P[0]), A.shown, step) if A.shown and P else None); textures(A.paint, f'{A.mod}/textures')
    if A.shot and os.path.isdir(w := os.path.join(os.path.dirname(A.shot), 'weapon')): shutil.copytree(w, f'{A.mod}/weapon', dirs_exist_ok=True)
    if P:
        os.makedirs(f'{A.mod}/weapon', exist_ok=True)
        with open(f'{A.mod}/weapon/poses.bin', 'wb') as f: f.write(struct.pack('<2H', len(P[0]), len(P)) + b''.join(struct.pack('<3h', *(round(c / step) for c in q)) for p in P for q in p))
    if A.menu: return
    for sub in ('cars', 'rcars'):
        f = files(A.game, sub, A.base); car = Car(f['ngp'], f['vram']); print(f'{sub}/{new}.psarc'); glass, _ = lamps(car, A.lamps, box_of(V)) if A.lamps else ((), 0); dress(car, f['ptr'], I, V, A.paint, A.hold, sub, A.axles, read_obj(A.shot) if A.shot else None, glass, A.mounts, A.loose, wheel_face(A.wheel) if A.wheel else None, A.track, A.glow, read_poses(os.path.join(os.path.dirname(A.shot), 'shot.poses')) if A.shot else None, read_obj(s_) if os.path.isfile(s_ := os.path.join(os.path.dirname(obj), 'shadow.obj')) else None, A.wheels, [parts_of(obj)[m] for m in A.moves]); number_as(car, A.number); f['ngp'], f['vram'] = bytes(car.g), car.v; f['hkx'] = hull(f['hkx'], I, V, A.number); con = f.pop('dat')
        rows = b''.join(new.encode().ljust(20, b'\0') + con[i + 20:i + 32] + struct.pack('<I', len(f[con[i + 20:i + 32].rstrip(b'\0').decode()])) + con[i + 36:i + 44] for i in range(0, len(con), 44))      # name, ending, length, time
        pack(f'{A.mod}/files/{sub}/{new}.psarc', [('contents.dat', rows)] + [(f'{new}.{e}', d) for e, d in f.items()])
    for sub in ('cars', 'rcars', 'sscars'):
        for e in ('bnk', 'xfx'):
            s = f'{A.game}/audio/{sub}/{A.base}.{e}'
            if os.path.exists(s): d = f'{A.mod}/files/audio/{sub}'; os.makedirs(d, exist_ok=True); shutil.copyfile(s, f'{d}/{new}.{e}')
        if A.sounds and sub != 'sscars': sounds(f'{A.mod}/files/audio/{sub}/{new}.bnk', A.sounds, sub[0])
if __name__ == '__main__': main()
