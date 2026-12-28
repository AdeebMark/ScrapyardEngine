# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Reads the folder PS3_GAME out of a disc image (ISO 9660 with Joliet names when it has them), without another program."""
import os, struct
SECTOR = 2048
class NotADisc(Exception): pass
def _folder(f, at, size, wide):
    """(name, is folder, [(place, size), ...]) of everything in a folder. A file over 4 GB has several pieces."""
    f.seek(at * SECTOR); b = f.read(size); i = 0; pieces = []
    if len(b) < size: raise NotADisc('the image is cut off')
    while i < len(b):
        n = b[i]
        if not n: i = (i // SECTOR + 1) * SECTOR; continue      # an entry never crosses a sector
        e = b[i:i + n]; i += n; where, = struct.unpack_from('<I', e, 2); length, = struct.unpack_from('<I', e, 10); flags = e[25]; name = e[33:33 + e[32]]
        if name in (b'\0', b'\1'): continue
        pieces.append((where + e[1], length))
        if flags & 0x80: continue
        yield (name.decode('utf-16-be') if wide else name.decode('latin-1')).split(';')[0].rstrip('.'), bool(flags & 2), pieces; pieces = []
def files(f, top='PS3_GAME'):
    """All files below `top`: (path with /, pieces)."""
    root = None
    for s in range(16, 64):
        f.seek(s * SECTOR); d = f.read(SECTOR)
        if len(d) < SECTOR or d[1:6] != b'CD001' or d[0] == 255: break
        if d[0] == 1 and not root: root = struct.unpack_from('<I', d, 158)[0], struct.unpack_from('<I', d, 166)[0], False
        if d[0] == 2 and d[88:91] in (b'%/@', b'%/C', b'%/E'): root = struct.unpack_from('<I', d, 158)[0], struct.unpack_from('<I', d, 166)[0], True
    if not root: raise NotADisc('this is not a disc image (or it is still encrypted)')
    out = []
    def walk(at, size, path, deep):
        if deep > 24: raise NotADisc('the folders of the image are damaged')
        for name, folder, pieces in _folder(f, at, size, root[2]):
            if not name or name in ('.', '..') or any(c in name for c in '/\\:*?"<>|\0'): raise NotADisc('a name in the image is not a file name')
            if not deep and name.upper() != top: continue
            if folder: walk(pieces[0][0], pieces[0][1], path + [name if deep else top], deep + 1)
            elif deep: out.append(('/'.join(path + [name]), pieces))
    walk(root[0], root[1], [], 0); return out
def extract(image, to, part):
    """Writes them below `to`; those there with the right size stay. part(done, all) in MB."""
    with open(image, 'rb') as f:
        l = files(f); of = sum(n for _, p in l for _, n in p); done = shown = 0
        for name, pieces in sorted(l, key=lambda x: x[1][0]):
            path = os.path.join(to, *name.split('/')); size = sum(n for _, n in pieces)
            if os.path.exists(path) and os.path.getsize(path) == size: done += size
            else:
                os.makedirs(os.path.dirname(path), exist_ok=True)
                with open(path + '.part', 'wb') as t:
                    for at, n in pieces:
                        f.seek(at * SECTOR)
                        while n:
                            b = f.read(min(n, 8 << 20))
                            if not b: raise NotADisc('the image is cut off')
                            t.write(b); n -= len(b); done += len(b)
                            if done - shown > 64 << 20: shown = done; part(done >> 20, of >> 20)
                os.replace(path + '.part', path)
        part(1, 1); return len(l)
