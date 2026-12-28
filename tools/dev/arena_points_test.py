# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Checks the pick-up and start place commands of tools/arena_map.py on copies: arena_points_test.py USRDIR MAP..."""
import os, struct, subprocess, sys, tempfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import arena_map as A
game = sys.argv[1]; tool = os.path.join(os.path.dirname(A.__file__), 'arena_map.py')
def run(*a): return subprocess.run([sys.executable, tool, '--game', game, *map(str, a)], capture_output=True, text=True)
for name in sys.argv[2:]:
    with tempfile.TemporaryDirectory() as mod:
        for cmd, kind in (('pickup', '.pkp'), ('start', '.pts')):
            src = open(os.path.join(game, 'pts', name + kind), 'rb').read(); q = A.Points(game, name, kind)
            ids = [i for i in range(q.n) if kind == '.pkp' or q.get(i)[4]][:2]; want = bytearray(src)
            for n, i in enumerate(ids):                  # the second one must keep the first
                to = (100.5 + n, -200.25, 7); extra = (7,) if kind == '.pkp' else ()
                r = run(cmd, name, i, *to, *extra, '--mod', mod); assert r.returncode == 0, r.stderr
                struct.pack_into('>3f', want, 64 * i, *to)
                if extra: want[64 * i + 18] = 7
            assert open(os.path.join(mod, 'files', 'pts', name + kind), 'rb').read() == want, (name, kind)
            assert open(os.path.join(game, 'pts', name + kind), 'rb').read() == src, 'the original changed'
            assert run(cmd, name, 99999, 0, 0, 0, '--mod', mod).returncode, 'a wrong id was taken'
        plain = next(i for i in range(q.n) if not q.get(i)[4]); assert run('start', name, plain, 0, 0, 0, '--mod', mod).returncode, 'not a start place'
        assert run('pickup', name, 0, 0, 0, 0, 18, '--mod', mod).returncode, 'a wrong type was taken'
    print(name, 'ok')
