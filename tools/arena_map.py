#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Moves objects of a map together with their collision (the first step of the map editor of My Arena).

  python tools/arena_map.py list suburbs [--game DIR] [--min 40]            the objects that can be moved
  python tools/arena_map.py move suburbs ID DX DY DZ [TURN] --mod DIR       writes DIR/files/levels/suburbs.psarc (a mod, TM_MODS)

  python tools/arena_map.py points suburbs                                  the pick-ups and the start places
  python tools/arena_map.py pickup suburbs ID X Y Z [TYPE] --mod DIR        puts a pick-up somewhere else, or makes it another one
  python tools/arena_map.py start suburbs ID X Y Z --mod DIR                the same for a start place

Everything is made on this PC from the player's own files; those are only read. Never share or commit the result: it is a map of the game.

What a map's archive (levels/<map>.psarc) holds, as far as it is needed here (all numbers big-endian):
  .hkx  a Havok 2010.1 packfile. A rigid body (hkpRigidBody): +F0 three rows of rotation, +120 the place, +130 and +140 the
        middle of its mass (now and before), +150 and +160 the rotation as a quaternion.
  .ngp  the scene tree. Every offset counts from its own address. The first byte of a node is its type:
        0E  a place: +08 three rows of three, then the place, +38 the node that stands there
        10  a sphere round a node, for leaving out what is not in view: +0C the node, +10 middle and radius
        09, 0A  lists: the second byte is the number, +08 the nodes (0A with a third byte of 0: one more); 0B, 1A  the same from +0C,
            and perhaps another node at +08
        05, 07  +08 the node; 0F  +0C the node (an instance: several name the same one); 03  +10 the node
        0C  +0C the node; second byte 81 to 83: a group at the top, seen only in other kinds of matches
        01  versions by distance (HierLod, src/draw_distance.cpp): +08 middle
        04  the root
Beside the archives, in pts/, records of 64 bytes:
  <map>.pkp  pick-ups: +00 place, +10 number, +12 type (the title's 0x1388 + type)
  <map>.pts  the points the vehicles find their way by: +00 place, +10 number, +12 1 = a player starts here, 2 = an opponent, +20 neighbours
An object can be moved when a 0E node and a rigid body stand in the same place with the same rotation, bit for bit or nearly so.
"""
import argparse
import array
import collections
import math
import os
import re
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


class Archive:
    """a PSARC 1.4 archive"""
    def __init__(self, path):
        self.path = path
        with open(path, 'rb') as f:
            head = f.read(32)
            magic, ver, comp, self.toc, self.entry, self.files, self.block, flags = struct.unpack('>4sI4sIIIII', head)
            if magic != b'PSAR' or comp != b'zlib' or self.entry != 30:
                raise SystemExit(f'{path}: not an archive this tool knows')
            t = f.read(self.toc - 32)
        self.table = [(struct.unpack_from('>I', t, 30 * i + 16)[0], int.from_bytes(t[30 * i + 20:30 * i + 25], 'big'),
                       int.from_bytes(t[30 * i + 25:30 * i + 30], 'big')) for i in range(self.files)]
        self.width = 2 if self.block <= 65536 else 3 if self.block <= 1 << 24 else 4
        z = t[30 * self.files:]
        self.sizes = [int.from_bytes(z[i:i + self.width], 'big') for i in range(0, len(z) - self.width + 1, self.width)]
        self.names = self.read(0).decode('latin1').split('\n')

    def read(self, i):
        first, size, at = self.table[i]
        out = bytearray()
        with open(self.path, 'rb') as f:
            f.seek(at)
            while len(out) < size:
                z = self.sizes[first]
                first += 1
                d = f.read(z or self.block)
                if not d:
                    raise SystemExit(f'{self.path}: ends too early')
                if z and d[:1] == b'\x78':
                    try:
                        d = zlib.decompress(d)
                    except zlib.error:
                        pass            # a last block kept as it is
                out += d
        return bytes(out[:size])

    def member(self, ending):
        for i, n in enumerate(self.names):
            if n.lower().endswith(ending):
                return i + 1
        raise SystemExit(f'{self.path}: no {ending}')

    def write(self, out, changed):
        """a copy of the archive in which the members {number: bytes, as long as before} are others; they go to its end"""
        tmp = out + '.part'
        with open(self.path, 'rb') as src, open(tmp, 'wb') as f:
            while True:
                b = src.read(1 << 22)
                if not b:
                    break
                f.write(b)
            for i, data in changed.items():
                first, size, _ = self.table[i]
                if len(data) != size:
                    raise ValueError('a member must keep its length')
                f.seek(0, 2)
                at = f.tell()
                sizes = []
                for k in range(0, size, self.block):
                    raw = data[k:k + self.block]
                    z = zlib.compress(raw, 6)
                    if len(z) >= len(raw):
                        z = raw
                    f.write(z)
                    sizes.append(0 if len(z) == self.block else len(z))
                f.seek(32 + 30 * i + 25)
                f.write(at.to_bytes(5, 'big'))
                f.seek(32 + 30 * self.files + self.width * first)
                f.write(b''.join(s.to_bytes(self.width, 'big') for s in sizes))
            f.flush()
            os.fsync(f.fileno())
        os.replace(tmp, out)


class Collision:
    """the rigid bodies of a .hkx"""
    def __init__(self, data):
        self.d = bytearray(data)
        d = self.d
        if data[:8] != bytes.fromhex('57e0e05710c0c010') or b'hk_2010.1.0' not in data[40:56]:
            raise SystemExit('the collision file is of another kind')
        sec = {}
        for i in range(struct.unpack_from('>I', d, 20)[0]):
            o = 64 + 48 * i
            sec[bytes(d[o:o + 19]).split(b'\0')[0].decode()] = struct.unpack_from('>7I', d, o + 20)
        names, s = sec['__classnames__'][0], sec['__data__']
        self.bodies = []
        for o in range(s[0] + s[3], s[0] + s[4] - 11, 12):
            a, _, b = struct.unpack_from('>iii', d, o)
            if a >= 0 and d[names + b:names + b + 13] == b'hkpRigidBody\0':
                self.bodies.append(s[0] + a)

    def place(self, b):
        m = struct.unpack_from('>16f', self.d, b + 0xF0)
        return m[0:3] + m[4:7] + m[8:11] + m[12:15]

    def move(self, b, to):
        old = self.place(b)
        for r in range(4):
            struct.pack_into('>3f', self.d, b + 0xF0 + 16 * r, *to[3 * r:3 * r + 3])
        q = quaternion(to)
        for at in (0x130, 0x140):         # the middle of the mass keeps its place in the body
            c = struct.unpack_from('>3f', self.d, b + at)
            struct.pack_into('>3f', self.d, b + at, *point(to, back(old, c)))
        for at in (0x150, 0x160):
            struct.pack_into('>4f', self.d, b + at, *q)


def point(m, p):
    return tuple(sum(p[r] * m[3 * r + c] for r in range(3)) + m[9 + c] for c in range(3))


def back(m, p):
    d = [p[c] - m[9 + c] for c in range(3)]
    return tuple(sum(d[c] * m[3 * r + c] for c in range(3)) for r in range(3))


def quaternion(m):
    """x, y, z, w of a rotation whose rows are the pictures of the axes"""
    a = [[m[3 * r + c] for r in range(3)] for c in range(3)]        # a[row][column], for columns as vectors
    t = a[0][0] + a[1][1] + a[2][2]
    if t > 0:
        s = math.sqrt(t + 1) * 2
        return ((a[2][1] - a[1][2]) / s, (a[0][2] - a[2][0]) / s, (a[1][0] - a[0][1]) / s, s / 4)
    i = max(range(3), key=lambda k: a[k][k])
    j, k = (i + 1) % 3, (i + 2) % 3
    s = math.sqrt(max(0, a[i][i] - a[j][j] - a[k][k] + 1)) * 2
    q = [0.0] * 4
    q[i], q[j], q[k], q[3] = s / 4, (a[j][i] + a[i][j]) / s, (a[k][i] + a[i][k]) / s, (a[k][j] - a[j][k]) / s
    return tuple(q)


class Scene:
    """the scene tree of a .ngp"""
    def __init__(self, data):
        self.d = bytearray(data)
        n = len(data) // 4
        w = array.array('i', data[:4 * n])
        if sys.byteorder == 'little':
            w.byteswap()
        self.w = w
        self.places = {}
        for m in re.finditer(rb'(?=\x0e\x01\0\0\0\0\0\0)', data):
            o = m.start()
            if o % 4 or o + 0x3C > 4 * n:
                continue
            a = struct.unpack_from('>12f', data, o + 8)
            child = o + 0x38 + w[(o + 0x38) // 4]
            if all(1e-3 < sum(x * x for x in a[r:r + 3]) < 1e4 for r in (0, 3, 6)) and 0 < child < 4 * n:
                self.places[o] = a
        end = 4 * n
        self.users = collections.defaultdict(list)       # where a node is named
        for i, v in enumerate(w):
            if v and not v & 3 and 0 < 4 * i + v < end:
                self.users[4 * i + v].append(4 * i)

    def parents(self, o):
        """[(type, node)] of what holds the node o, as far as the types are known"""
        w, d, out = self.w, self.d, []
        for at in self.users.get(o, ()):
            i = at // 4
            if i >= 3 and w[i - 3] == 0x10000000 and not w[i - 2] and not w[i - 1]:
                out.append((0x10, at - 12))
                continue
            if i >= 14 and w[i - 14] == 0x0E010000 and at - 0x38 in self.places:
                out.append((0x0E, at - 0x38))
                continue
            if i >= 2 and w[i - 2] in (0x07000000, 0x05010000) and not w[i - 1]:
                out.append((d[at - 8], at - 8))
                continue
            if i >= 3 and d[at - 12] == 0x0C and not d[at - 10] and not d[at - 9]:
                out.append((0x0C, at - 12))
                continue
            if i >= 4 and w[i - 4] == 0x03010000 and not w[i - 1]:
                out.append((3, at - 16))
                continue
            if i >= 3 and w[i - 3] == 0x0F010000 and not w[i - 2]:
                out.append((0x0F, at - 12))
                continue
            for k in range(2, min(i, 259)):              # a list: type, number, flag, 0, then 0, then the nodes; 0B and 1A have one word more, perhaps another node
                h = at - 4 * k
                t, n, f = d[h], d[h + 1], d[h + 2]
                if d[h + 3] or w[h // 4 + 1] and (t != 0x0B or w[h // 4 + 1] & 0xFFFF):
                    continue                             # (an 0B may have a number of its own in the upper half)
                if t in (9, 0x0A) and f < 3 and k - 2 < n + (t == 0x0A and not f) or (t == 0x0B and not f or t == 0x1A and f == 1) and k - 2 <= n:
                    out.append((t, h))
                    break
            else:
                for k in range(7, min(i, 64)):           # versions: the word is the fourth of one of its lines of 16 bytes
                    h = at - 4 * k
                    if d[h] == 1 and 1 <= d[h + 1] <= 16 and not d[h + 2] and not d[h + 3] and not w[h // 4 + 1]:
                        first = w[h // 4 + 6]
                        if 4 * d[h + 1] <= first <= 0x60 and (at - 12 - h - 0x18 - first) in range(0, 16 * d[h + 1], 16):
                            out.append((1, h))
                            break
        return out

    def above(self, o):
        """every node over o, the nearest first"""
        seen, row, out = {o}, [o], []
        while row:
            nxt = []
            for n in row:
                for t, p in self.parents(n):
                    if p not in seen:
                        seen.add(p)
                        out.append((t, p))
                        nxt.append(p)
            row = nxt
        return out

    def sphere(self, o):
        return struct.unpack_from('>4f', self.d, o + 0x10)


class Map:
    def __init__(self, game, name):
        self.name = name
        self.far0 = {}                                   # the map's own distances of versions already changed
        self.ar = Archive(os.path.join(game, 'levels', name + '.psarc'))
        self.n_hkx, self.n_ngp = self.ar.member('.hkx'), self.ar.member('.ngp')
        self.col, self.sc = Collision(self.ar.read(self.n_hkx)), Scene(self.ar.read(self.n_ngp))

    def objects(self):
        """[(place, nodes, bodies, radius)], always in the same order"""
        at = collections.defaultdict(list)
        for b in self.col.bodies:
            p = self.col.place(b)
            if max(map(abs, p[9:])) > .01:
                at[p[9:]].append((b, p))
        nodes = collections.defaultdict(list)
        for o, p in self.sc.places.items():
            if p[9:] in at:
                nodes[p[9:]].append((o, p))
        out = []
        for k, ns in nodes.items():
            bs, m = at[k], ns[0][1]
            if any(max(abs(x - y) for x, y in zip(m, p)) > 1e-3 for _, p in ns + bs):
                continue                                 # several things in one place, turned differently: left alone
            r = [self.sc.sphere(q)[3] for o, _ in ns for t, q in self.sc.parents(o) if t == 0x10]
            if not r or any(t == 0x0E for o, _ in ns for t, _ in self.sc.above(o)):
                continue                                 # no sphere, or it stands inside another place
            out.append((m, [o for o, _ in ns], [b for b, _ in bs], max(r)))
        return sorted(out, key=lambda x: x[1][0])

    def move(self, obj, dx, dy, dz, turn=0.0):
        m, nodes, bodies, _ = obj
        c, s = math.cos(math.radians(turn)), math.sin(math.radians(turn))
        rows = [(x * c - y * s, x * s + y * c, z) for x, y, z in (m[0:3], m[3:6], m[6:9])]
        to = tuple(v for r in rows for v in r) + (m[9] + dx, m[10] + dy, m[11] + dz)
        sc, wide = self.sc, 0
        for b in bodies:
            self.col.move(b, to)
        own = {q for o in nodes for t, q in sc.parents(o) if t == 0x10}
        moved = []
        for o in nodes:
            struct.pack_into('>12f', sc.d, o + 8, *to)
        for q in own:
            x, y, z, r = sc.sphere(q)
            p = point(to, back(m, (x, y, z)))
            struct.pack_into('>3f', sc.d, q + 0x10, *p)
            moved.append((p, r))
        over = {q: t for o in nodes for t, q in sc.above(o) if q not in own}
        path = set(nodes) | own | set(over)
        for q, t in over.items():                        # drawn by the distance from the middle of its old group: from as far as before, but round the new place
            if t != 1:
                continue
            for i in range(sc.d[q + 1]):
                v = q + 0x18 + sc.w[q // 4 + 6] + 16 * i
                if v + 12 + sc.w[v // 4 + 3] not in path:
                    continue
                now = struct.unpack_from('>f', sc.d, v + 4)[0]
                was = self.far0.setdefault(v, now)
                struct.pack_into('>f', sc.d, v + 4, max(now, was + math.dist(struct.unpack_from('>3f', sc.d, q + 8), to[9:])))
        for q, t in over.items():                        # what holds it must still hold it
            if t != 0x10:
                continue
            x, y, z, r = sc.sphere(q)
            need = max(math.dist((x, y, z), p) + pr for p, pr in moved)
            if need > r:
                struct.pack_into('>f', sc.d, q + 0x1C, need * 1.0001)
                wide += 1
        return to, len(own), wide, sum(t == 1 for t in over.values())

    def save(self, out):
        os.makedirs(os.path.dirname(out), exist_ok=True)
        new = {self.n_hkx: bytes(self.col.d), self.n_ngp: bytes(self.sc.d)}
        self.ar.write(out, new)
        again = Archive(out)                             # read it back: every member must be what was meant
        for i in range(self.ar.files):
            if again.read(i) != new.get(i, None) and (i in new or again.read(i) != self.ar.read(i)):
                os.remove(out)
                raise SystemExit(f'member {i} came out wrong; nothing was kept')


class Points:
    """pts/<map>.pkp or .pts; what a mod has already changed is kept"""
    def __init__(self, game, name, kind, mod=None):
        self.out = os.path.join(mod, 'files', 'pts', name + kind) if mod else None
        src = self.out if mod and os.path.exists(self.out) else os.path.join(game, 'pts', name + kind)
        with open(src, 'rb') as f:
            self.d = bytearray(f.read())
        self.n = len(self.d) // 64

    def get(self, i):
        return struct.unpack_from('>3f', self.d, 64 * i) + struct.unpack_from('>HB', self.d, 64 * i + 16)

    def put(self, i, place, kind=None):
        struct.pack_into('>3f', self.d, 64 * i, *place)
        if kind is not None:
            self.d[64 * i + 18] = kind

    def save(self):
        os.makedirs(os.path.dirname(self.out), exist_ok=True)
        with open(self.out + '.part', 'wb') as f:
            f.write(self.d)
            f.flush()
            os.fsync(f.fileno())
        os.replace(self.out + '.part', self.out)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('--game', default=os.path.join(HERE, 'input', 'PS3_GAME', 'USRDIR'))
    s = a.add_subparsers(dest='do', required=True)
    p = s.add_parser('list')
    p.add_argument('map')
    p.add_argument('--min', type=float, default=0, help='only objects with at least this radius')
    p = s.add_parser('move')
    p.add_argument('map')
    p.add_argument('id', type=int)
    p.add_argument('by', type=float, nargs='+', help='DX DY DZ [TURN in degrees]')
    p.add_argument('--mod', required=True)
    s.add_parser('points').add_argument('map')
    for c in ('pickup', 'start'):
        p = s.add_parser(c)
        p.add_argument('map')
        p.add_argument('id', type=int)
        p.add_argument('to', type=float, nargs='+', help='X Y Z' + (' [TYPE]' if c == 'pickup' else ''))
        p.add_argument('--mod', required=True)
    o = a.parse_args()
    if o.do == 'points':
        for kind, what in (('.pkp', 'pick-up'), ('.pts', 'start')):
            q = Points(o.game, o.map, kind)
            for i in range(q.n):
                x, y, z, _, k = q.get(i)
                if kind == '.pkp' or k:
                    print(f'{what:8}{i:5}  at {x:9.1f} {y:9.1f} {z:8.1f}  ' + (f'type {k}' if kind == '.pkp' else {1: 'player', 2: 'opponent'}.get(k, f'kind {k}')))
        return
    if o.do in ('pickup', 'start'):
        q = Points(o.game, o.map, '.pkp' if o.do == 'pickup' else '.pts', o.mod)
        most = 4 if o.do == 'pickup' else 3
        if not 3 <= len(o.to) <= most or not 0 <= o.id < q.n or (most == 3 and not q.get(o.id)[4]) or (len(o.to) == 4 and o.to[3] not in range(18)):
            raise SystemExit(f'{o.do} MAP ID X Y Z; the ids are those of "points"')
        old = q.get(o.id)
        q.put(o.id, o.to[:3], int(o.to[3]) if len(o.to) == 4 else None)
        q.save()
        print(f'{o.do} {o.id}: {old} -> {q.get(o.id)}\n{q.out}')
        return
    m = Map(o.game, o.map)
    obj = m.objects()
    if o.do == 'list':
        print(f'{o.map}: {len(obj)} objects can be moved; {len(m.col.bodies)} bodies, {len(m.sc.places)} places')
        for i, (t, n, b, r) in enumerate(obj):
            if r >= o.min:
                print(f'{i:5}  at {t[9]:9.1f} {t[10]:9.1f} {t[11]:8.1f}  radius {r:7.1f}  nodes {len(n)}  bodies {len(b)}')
        return
    if len(o.by) not in (3, 4) or not 0 <= o.id < len(obj):
        raise SystemExit('move MAP ID DX DY DZ [TURN]; the ids are those of "list"')
    to, own, wide, versions = m.move(obj[o.id], *o.by)
    out = os.path.join(o.mod, 'files', 'levels', o.map + '.psarc')
    m.save(out)
    print(f'object {o.id}: now at {to[9]:.1f} {to[10]:.1f} {to[11]:.1f}; {own} spheres moved, {wide} made wider, {versions} version nodes over it\n{out}')


if __name__ == '__main__':
    main()
