# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Read a post-FX capture (TM_PFX_CAPTURE, src/hle_extra.cpp): pfx_capture.py <folder> [picture folder]
Prints, per stage, the job count, the DMA list and user words of the first and last job, and
the memory ranges the stage changed. With a picture folder, writes the frame-sized ranges as PNG
(R8G8B8A8 as the title stores it, byte order A R G B). Captures are game data: never commit them."""
import glob, os, struct, sys, bisect
def records(b, o=0):
    while o + 8 <= len(b):
        ea, n = struct.unpack_from('<II', b, o); yield ea, b[o+8:o+8+n]; o += 8 + n
class Mem:
    """Guest memory at one point of the pass."""
    def __init__(self, folder):
        self.r = {}
        for ea, d in records(open(folder + '/base.bin', 'rb').read()): self.r[ea] = bytearray(d)
        self.k = sorted(self.r)
    def _at(self, ea):
        i = bisect.bisect_right(self.k, ea) - 1; k = self.k[i]; return self.r[k], ea - k
    def read(self, ea, n):
        out = b''
        while n > 0:
            b, o = self._at(ea); c = bytes(b[o:o+n])
            if not c: return out + bytes(n)
            out += c; ea += len(c); n -= len(c)
        return out
    def write(self, ea, d):
        b, o = self._at(ea)
        if o < len(b): b[o:o+len(d)] = d
        else: self.r[ea] = bytearray(d); self.k = sorted(self.r)
    def u32(self, ea, n=1): return struct.unpack('>%dI' % n, self.read(ea, 4 * n))
def stages(folder):
    """(name, list ea, jobs, stride, first job, [(ea, bytes)...] changed)"""
    for f in sorted(glob.glob(folder + '/[0-9][0-9]_*.bin')):
        b = open(f, 'rb').read(); yield (os.path.basename(f)[:-4],) + struct.unpack_from('<4I', b) + (list(records(b, 16)),)
def job(m, ea, stride):
    """CellSpursJob256-like: binary, DMA list bytes, the input list, the words behind it."""
    w = m.u32(ea, stride // 4); n = (w[2] & 0xFFFF) // 8
    return dict(bin=w[1] & ~1, dma=[(w[12 + 2*i] , w[13 + 2*i]) for i in range(min(n, (stride - 48) // 8))], words=w)
if __name__ == '__main__':
    m = Mem(sys.argv[1])
    for name, lst, n, stride, first, ch in stages(sys.argv[1]):
        rg = []
        for ea, d in ch:
            if rg and rg[-1][1] == ea: rg[-1][1] = ea + len(d)
            else: rg.append([ea, ea + len(d)])
        print('== %s: %d jobs of %d bytes at %08X' % (name, n, stride, first))
        for i in (0, 1, n - 1):
            if i < n: print('  job %3d: %s' % (i, ' '.join('%08X' % x for x in m.u32(first + i * stride, stride // 4))))
        print('  wrote:', ' '.join('%08X+%X' % (a, b - a) for a, b in rg if b - a >= 0x4000), '(and %d small)' % sum(b - a < 0x4000 for a, b in rg))
        for ea, d in ch: m.write(ea, d)
