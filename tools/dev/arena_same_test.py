# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""src/arena_map.cpp and tools/arena_map.py must do the same: python tools/dev/arena_same_test.py CLI.exe USRDIR FOLDER MAP...
FOLDER is for the changed maps (deleted again; they are the game's). CLI: tools/dev/arena_map_cli.cpp, src/arena_map.cpp, src/tm_inflate.cpp."""
import os, random, struct, subprocess, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')); import arena_map as A
exe, game, folder, maps = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]; bad = 0
def run(*a): r = subprocess.run([exe, *map(str, a)], capture_output=True, text=True); return r.returncode, r.stdout
def ok(x, what):
    global bad; bad += not x; print('ok  ' if x else 'FAIL', what, flush=True)
def near(a, b):      # equal but for the last bit of some 32-bit numbers
    if a == b: return 0
    n = 0
    for i in range(0, len(a) & ~3, 4096):
        if a[i:i + 4096] != b[i:i + 4096]:
            for k in range(i, min(i + 4096, len(a) & ~3), 4):
                if a[k:k + 4] != b[k:k + 4]:
                    x, y = struct.unpack('>f', a[k:k + 4])[0], struct.unpack('>f', b[k:k + 4])[0]; n += 1
                    if not abs(x - y) <= 1e-4 * max(1, abs(x)): return f'at {k:#x}: {x} and {y}'
    return n
for kind, t, want in ((0, '3:1:2:-3.5:90', 'ok 3:1:2:-3.5:90'), (0, '3:1:2:0:0,7:0:0:1:0', 'ok 3:1:2:0:0,7:0:0:1:0'), (1, '3:1:2:0:18', 'no '), (1, '3:1:2:0:17', 'ok 3:1:2:0:17'), (0, '3:1:2:0', 'no '), (0, '3:1:2:0:0,', 'no '),
                      (0, '3:1:2:0:0,3:1:2:0:0', 'no '), (2, '1:nan:0:0', 'no '), (2, '1:1e9:0:0', 'no '), (2, '1:99999:0:0', 'no '), (2, '-1:0:0:0', 'no '), (2, '1:0:0:0:0', 'no '), (2, '1:0x10:0:0', 'no '), (2, '1:1:2:3', 'ok 1:1:2:3')):
    r = run('parse', kind, t)[1].rstrip('\n'); ok(r == want, f'parse {kind} {t!r}: {r!r}')
for name in maps:
    m = A.Map(game, name); obj = m.objects(); rows = [l.split() for l in run('list', game, name)[1].splitlines()]
    ok(len(rows) == len(obj) and all([int(r[0]), int(r[1]), int(r[2])] == [o[1][0], len(o[1]), len(o[2])] and all(abs(float(x) - y) < 1e-6 * max(1, abs(y)) for x, y in zip(r[3:], (o[3], *o[0]))) for r, o in zip(rows, obj)), f'{name}: the same {len(obj)} objects')
    rnd = random.Random(name); pick = rnd.sample(range(len(obj)), 12); ed = [(i, rnd.randint(-300, 300), rnd.randint(-300, 300), rnd.randint(-5, 20), rnd.choice((0, 30, 90, 180, 271))) for i in pick]
    out = os.path.join(folder, f'same_{name}.psarc'); r = run('level', game, name, ','.join(':'.join(map(str, e)) for e in ed), out); ok(r[0] == 0, f'{name}: written {r[1].strip()}')
    for e in ed: m.move(obj[e[0]], *e[1:])
    ar = A.Archive(out); a, b = near(ar.read(m.n_hkx), bytes(m.col.d)), near(ar.read(m.n_ngp), bytes(m.sc.d)); ok(isinstance(a, int) and isinstance(b, int), f'{name}: the same changes ({a} and {b} numbers differ in the last bits)')
    ok(all(ar.read(i) == m.ar.read(i) for i in range(ar.files) if i not in (m.n_hkx, m.n_ngp)), f'{name}: the rest is untouched'); os.remove(out)
    ok(run('level', game, name, '9999:0:0:0:0', out)[0] == 1 and not os.path.exists(out) and not os.path.exists(out + '.part'), f'{name}: an object that is not there is refused, nothing is left behind')
    for kind, ext in (('pickup', '.pkp'), ('start', '.pts')):
        q = A.Points(game, name, ext); i = next(i for i in range(q.n) if ext == '.pkp' or q.get(i)[4]); q.put(i, (1.5, -2, 3), 9 if ext == '.pkp' else None); r = run('points', game, name, kind, f'{i}:1.5:-2:3' + (':9' if ext == '.pkp' else ''), out); ok(r[0] == 0 and open(out, 'rb').read() == bytes(q.d), f'{name}: {kind}'); os.path.exists(out) and os.remove(out)
print('all passed' if not bad else f'{bad} FAILED'); sys.exit(bool(bad))
