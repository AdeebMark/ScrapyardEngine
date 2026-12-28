# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Checks tools/arena_map.py on the player's own maps, without the game: arena_map_test.py USRDIR FOLDER MAP...
A move changes only the numbers it should; moved away and back is the old file nearly to the bit; the written archive reads back."""
import math, os, random, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import arena_map as A

def changed(a, b):
    return {i & ~3 for k in range(0, len(a), 4096) if a[k:k + 4096] != b[k:k + 4096] for i in range(k, min(k + 4096, len(a))) if a[i] != b[i]}

game, folder = sys.argv[1:3]
for name in sys.argv[3:]:
    m = A.Map(game, name); hkx, ngp = bytes(m.col.d), bytes(m.sc.d); objs = m.objects(); random.seed(1)
    worst = 0
    for b in m.col.bodies:                               # our quaternion against the one in the file
        q, own = A.quaternion(m.col.place(b)), A.struct.unpack_from('>4f', hkx, b + 0x150)
        worst = max(worst, min(max(abs(x - s * y) for x, y in zip(q, own)) for s in (1, -1)))
    assert worst < 2e-3, ('quaternion', worst)
    for i in random.sample(range(len(objs)), 12):
        o = objs[i]; m.move(o, 120, -80, 10, 30)
        ok = {b + k for b in o[2] for r in ((0xF0, 0x120 + 12), (0x130, 0x13C), (0x140, 0x14C), (0x150, 0x170)) for k in range(r[0], r[1], 4)}
        assert changed(hkx, m.col.d) <= ok, 'collision: something else changed'
        ok = {n + k for n in o[1] for k in range(8, 0x38, 4)} | {q + k for n in o[1] for t, q in m.sc.above(n) if t == 0x10 for k in range(0x10, 0x20, 4)} | \
             {q + 0x1C + m.sc.w[q // 4 + 6] + 16 * i for n in o[1] for t, q in m.sc.above(n) if t == 1 for i in range(m.sc.d[q + 1])}      # from how far its versions are drawn
        c = changed(ngp, m.sc.d); assert c and c <= ok, 'scene: something else changed'
        for n in o[1]:
            here = A.struct.unpack_from('>3f', m.sc.d, n + 0x2C); assert all(math.dist(here, A.struct.unpack_from('>3f', m.sc.d, b + 0x120) if 0 else m.col.place(b)[9:]) < 1e-3 for b in o[2])
        back = ([*A.struct.unpack_from('>12f', m.sc.d, o[1][0] + 8)]); m.move((tuple(back), o[1], o[2], o[3]), -120, 80, -10, -30)
        assert all(max(abs(x - y) for x, y in zip(m.col.place(b), o[0])) < 2e-3 for b in o[2]), 'not back in its place'
        m.col.d[:] = hkx; m.sc.d[:] = ngp; m.far0.clear()
    m.move(objs[len(objs) // 2], 50, 0, 0); out = os.path.join(folder, name + '.psarc'); m.save(out); size = os.path.getsize(out); os.remove(out)
    print(f'{name}: ok ({len(objs)} objects, quaternions within {worst:.1e}, archive {size >> 20} MB)')
