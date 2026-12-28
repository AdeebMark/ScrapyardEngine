# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""The list of pipelines the game asks for (data/shaders.spl), which the exe makes ahead of play (TM_PREPARE=1).
shader_list.py show <list>                  what is in it
shader_list.py add <list> <met.rec> ...     put in what was met while playing (scratch/rsx_shader_cache_v2/met.rec)
There are hashes, texture unit masks and render states in it, nothing of the game: no program, no text, no picture.
The records: ps3recomp libs/video/rsx_recipes.h. The first list was converted from Calypso's shaders.cpl
(MIT, docs/licenses/Calypso-MIT.txt)."""
import struct, sys
V, P, S = 24, 120, 48
SCALE = 22        # ld_recipe_p.scale: 1 in the list, the exe adds the others by itself
def read(path):
    """-> [(v, p, s)]"""
    b = open(path, 'rb').read()
    magic, nv, np, ns, nl = struct.unpack_from('<4s4I', b)
    ap = 20 + nv * V; as_ = ap + np * P; al = as_ + ns * S
    if magic != b'SPL1' or al + nl * 8 != len(b): sys.exit(path + ': not a list')
    out = []
    for i in range(nl):
        v, p, s, _ = struct.unpack_from('<4H', b, al + 8 * i)
        out.append((b[20 + v * V:20 + (v + 1) * V], b[ap + p * P:ap + (p + 1) * P], b[as_ + s * S:as_ + (s + 1) * S]))
    return out
def write(path, links):
    """Each once, in a fixed order, so that a change of the list shows as a small change of the file."""
    links = sorted(widths({(v, norm(p), norm_s(s)) for v, p, s in links}))
    kinds = [sorted({l[k] for l in links}) for k in range(3)]
    at = [{r: i for i, r in enumerate(k)} for k in kinds]
    if max(map(len, kinds)) > 65000: sys.exit('too many recipes')
    with open(path, 'wb') as f:
        f.write(struct.pack('<4s4I', b'SPL1', *map(len, kinds), len(links)))
        for k in kinds: f.write(b''.join(k))
        for l in links: f.write(struct.pack('<4H', *(at[k][l[k]] for k in range(3)), 0))
    return len(links)
def norm(p): return p[:SCALE] + b'\1' + p[SCALE + 1:]
def norm_s(s): return s if s[16] else s[:17] + b'\0' + s[18:]     # z[1], the depth write, means nothing without the test z[0]
def widths(links):
    """Beams change their width while they are seen, in steps of 1/8 pixel, and each width is a shader of its own: all from 1 to 6 pixels."""
    more = {(v, p, s[:42] + struct.pack('<H', n) + s[44:]) for v, p, s in links if s[38] == 1 and not s[39] for n in range(8, 49)}
    return links | more
def met(path):
    b = open(path, 'rb').read(); n = V + P + S
    return [(b[i:i + V], b[i + V:i + V + P], b[i + V + P:i + n]) for i in range(0, len(b) - n + 1, n)]
def show(links):
    print('%d pipelines, %d vertex and %d pixel shaders, %d render states' % (len(links), *(len({l[k] for l in links}) for k in range(3))))
if __name__ == '__main__':
    if len(sys.argv) < 3 or sys.argv[1] not in ('show', 'add'): sys.exit(__doc__)
    links = read(sys.argv[2])
    if sys.argv[1] == 'show': show(links); sys.exit()
    have = {(v, norm(p), norm_s(s)) for v, p, s in links}
    for path in sys.argv[3:]:
        new = {(v, norm(p), norm_s(s)) for v, p, s in met(path)}
        print('%s: %d, new %d' % (path, len(new), len(new - have))); have |= new
    write(sys.argv[2], have); show(list(have))
