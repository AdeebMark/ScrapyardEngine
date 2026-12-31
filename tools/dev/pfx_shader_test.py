# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""The post-FX shaders (ps3recomp libs/video/rsx_postfx_hlsl.h) on a recorded pass, against the SPU result:
pfx_shader_test.py [capture folder, default meta/pfx]. Record one with drive_match.py --capture and
TM_GPU_POSTFX=0. Runs steps 0-4, 5-7 and 8-26 as three chains, each from the title's own data, so a difference carries on to the later steps.
Split screen is two views, one above the other: each is run and compared by itself.
Work files go to meta/pfx_test (game pictures: never commit)."""
import os, re, struct, subprocess, sys
from collections import Counter
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pfx_capture import Mem, stages
HLSL = '../ps3recomp/libs/video/rsx_postfx_hlsl.h'; W = 'meta/pfx_test'; EXE = 'build/pfx_shader_run.exe'; SRC = 'tools/dev/pfx_shader_run.cpp'
def build():
    if not os.path.exists(EXE) or os.path.getmtime(EXE) < os.path.getmtime(SRC):
        cl = r'C:\Program Files\LLVM\bin\clang-cl.exe'
        subprocess.check_call([cl, '/nologo', '/O2', '/EHsc', SRC, '/Fo' + EXE[:-4] + '.obj', '/Fe' + EXE, '/link', 'd3d11.lib', 'd3dcompiler.lib', 'dxguid.lib'])
    t = open(HLSL).read(); t = t[t.index('rsx_postfx_hlsl[] ='):]
    open(W + '/s.hlsl', 'w').write('#define RS 1\n#define LIT_RS 1.0\n#define MIX mix\n' + ''.join(bytes(x, 'ascii').decode('unicode_escape') for x in re.findall(r'^"(.*)";?$', t, re.M)))
def rgba(b):
    """Guest A R G B -> R G B A."""
    o = bytearray(len(b)); o[0::4] = b[1::4]; o[1::4] = b[2::4]; o[2::4] = b[3::4]; o[3::4] = b[0::4]; return bytes(o)
class Script:
    def __init__(self): self.l = []; self.n = 0
    def file(self, d):
        p = '%s/in%d.bin' % (W, self.n); self.n += 1; open(p, 'wb').write(d); return p
    def tex(self, n, w, h, fmt='rgba8', d=None): self.l.append('tex %s %d %d %s %s' % (n, w, h, fmt, self.file(d) if d else ''))
    def buf(self, n, size, d=None): self.l.append('buf %s %d %s' % (n, size, self.file(d) if d else ''))
    def counts(self, n, size): self.l.append('counts %s %d' % (n, size))
    def run(self, e, gx, gy, c=(), **b): self.l.append('run %s %d %d %s %s' % (e, gx, gy, self.file(struct.pack('<%df' % len(c), *c)) if c else '-', ' '.join('%s=%s' % x for x in b.items())))
    def go(self, save):
        for n in save: self.l.append('save %s %s/%s.bin' % (n, W, n))
        open(W + '/script.txt', 'w').write('\n'.join(self.l)); subprocess.check_call([os.path.abspath(EXE), W + '/s.hlsl', W + '/script.txt'])
        return {n: open('%s/%s.bin' % (W, n), 'rb').read() for n in save}
def compare(name, a, b, lit=False):
    """RGB x multiplier, in steps of the reference pixel's own multiplier."""
    e = Counter()
    for o in range(0, len(b), 4):
        if lit and not (a[o] | a[o+1] | a[o+2] | b[o] | b[o+1] | b[o+2]): continue
        x, y = max(1, a[o+3]), max(1, b[o+3]); e[min(9, int(max(abs(a[o+t]*x - b[o+t]*y) for t in (0, 1, 2)) / y))] += 1
    n = sum(e.values()) or 1; print('%-14s pixels %6d  within 1: %5.1f%%  within 2: %5.1f%%  %s' % (name, n, 100*(e[0] + e[1])/n, 100*(e[0] + e[1] + e[2])/n, dict(sorted(e.items()))))
def bloom(s, src, fl):
    """The chain the title builds in func_00653764; returns {step: texture}. The renderer does the same."""
    SIZE = [(W0 >> i, H0 >> i) for i in range(1, 5)]
    def blur(o, i, l): w, h = SIZE[l]; s.tex(o + '_f', w, h, 'rgba32f'); s.tex(o, w, h); s.run('blur_x', w//8, (h+7)//8, t0=i, u2=o + '_f'); s.run('blur_y', w//8, (h+7)//8, t0=o + '_f', u0=o)
    def half(o, i, l): w, h = SIZE[l]; s.tex(o, w, h); s.run('halve', w//8, (h+7)//8, t0=i, u0=o)
    def add(o, a, b, l): w, h = SIZE[l]; s.tex(o, w, h); s.run('add_up', w//8, (h+7)//8, t0=a, t1=b, u0=o)
    blur('s09', src, 0); half('s10', 's09', 1); blur('s11', 's10', 1); half('s12', 's11', 2); blur('s13', 's12', 2); half('s14', 's13', 3); blur('s15', 's14', 3)
    add('s16', 's13', 's15', 2); add('s17', 's11', 's16', 1); last = 's17'
    if fl:
        s.tex('s18', W0//8, H0//8); s.run('flare', W0//64, (H0//8 + 7)//8, fl, t0='s16', u0='s18')
        blur('s19', 's18', 2); half('s20', 's19', 3); blur('s21', 's20', 3); blur('s22', 's21', 3); add('s23', 's19', 's22', 2); add('s24', 's17', 's23', 1); last = 's24'
    add('s25', 's09', last, 0); return ['s%02d' % i for i in range(9, 26) if fl or not 18 <= i <= 24]
N = 1280*704*4                                    # room for a layer in the shaders' buffer
W0, H0, V, VIEWS = 1280, 704, 0, 1                # size of a view, its number, how many
def view(folder, v):
    """The capture's memory, set to its view v."""
    global W0, H0, V, VIEWS
    m = Mem(folder); f = m.u32(m.u32(0xF4A450)[0], 5); VIEWS = f[1]; W0 = f[3]; H0 = f[4]//VIEWS; V = v; return m
def first_of(first, n, stride): return first + n//VIEWS*V*stride
def pad(c): return tuple(c) + (0,)*(44 - len(c)) + (W0, H0, V*H0, V)
def full(m, ea): return m.read(ea + V*W0*4*H0, W0*4*H0)
def at(ea, k): return ea + V*(W0 >> k)*4*(H0 >> k)   # k = 1 half size, 2 quarter ...
swap = lambda b: struct.pack('<%dI' % (len(b)//4), *struct.unpack('>%dI' % (len(b)//4), b))
def layers(m, D=None, E=None, Z=None, A=None):
    """The four layers in one buffer, as the renderer uploads them."""
    return b''.join(m.read(x, W0*VIEWS*H0*n//(1280*704)).ljust(n, b'\0') if x else bytes(n) for x, n in ((D, N), (E, N), (Z, N), (A, N//2)))
def floats(name, a, b):
    d = sorted(abs(x - y) for x, y in zip(a, b)); k = len(d); print('%-14s values %6d  difference: median %.6f, 99%%: %.6f, 99.9%%: %.6f, largest %.4f' % (name, k, d[k//2], d[k*99//100], d[k*999//1000], d[-1]))
def head(folder, v):
    """Steps 0-4: ambient occlusion, its blur twice, the layers put together."""
    m = view(folder, v); s = Script(); ref = {}; w2, h2 = W0//2, H0//2; H = w2*h2*4; g = (w2//8, (h2 + 7)//8); c = [0]*8
    F = lambda ea, k: struct.unpack('>%df' % k, m.read(ea, 4 * k)); fl = lambda ea: struct.unpack('>%df' % (H//4), m.read(at(ea, 1), H))
    st = list(stages(folder))[:5]; j = m.u32(st[4][4], 32); D, E, Z, B, A, C = j[15:21]
    s.buf('in', 3*N + N//2, layers(m, D, E, Z, A))
    for t in ('z', 'a0', 'a1', 'a2', 'a3', 'a4'): s.tex(t, w2, h2, 'rg32f' if t == 'z' else 'r32f')
    for name, lst, n, stride, first, ch in st:
        i = int(name[:2]); j = m.u32(first, stride//4); q = m.u32(first_of(first, n, stride), stride//4)[117 if stride == 512 else 13]
        if i == 0: c[0:2] = F(q, 5)[3:]
        if i == 1: q = F(q, 7); c[2:5] = q[2], q[3], q[6]; s.buf('dirs', 4096, swap(m.read(j[15], 4096)))
        if i == 2: c[5:7] = F(q, 5)[3:]
        for ea, d in ch: m.write(ea, d)
        if i == 0: ref['z'] = fl(j[15])
        if i == 1: ref['a0'] = fl(j[17])
        if i == 2: ref['a2'] = fl(j[118])
        if i == 3: ref['a4'] = fl(j[118])
        if i == 4: ref['pic'] = full(m, D); ref['part'] = full(m, E); w = m.read(C + V*W0*H0, W0*H0)
    c = pad(c)
    s.run('depth_half', *g, c, t2='in', u2='z'); s.run('ao', *g, c, t0='z', t3='dirs', u2='a0')
    for k in range(4): s.run('ao_blur_' + 'xy'[k & 1], *g, c, t0='a%d' % k, t1='z', u2='a%d' % (k + 1))
    for t in ('pic', 'part'): s.tex(t, W0, H0)
    s.tex('w', W0, H0, 'r32f'); s.run('join', W0//8, H0//8, c, t0='a4', t1='z', t2='in', u0='pic', u1='part', u2='w')
    out = s.go(['z', 'a0', 'a2', 'a4', 'pic', 'part', 'w'])
    f = lambda n: struct.unpack('<%df' % (len(out[n])//4), out[n])
    floats('distance', f('z')[::2], ref['z'])
    for n in ('a0', 'a2', 'a4'): floats('occlusion ' + n, f(n), ref[n])
    for n in ('pic', 'part'): compare(n, out[n], rgba(ref[n]), n == 'part')
    a = f('w'); e = Counter(min(9, abs(int(a[y*W0 + x]) - w[(y >> 1)*W0*2 + (y & 1)*4 + (x >> 2)*8 + (x & 3)])) for y in range(H0) for x in range(W0)); print('cover (bytes that differ by n):', dict(sorted(e.items())))
def middle(folder, v):
    """Steps 5-7: motion per pixel, blur by distance, motion blur."""
    m = view(folder, v); s = Script(); ref = {}; g = (W0//8, H0//8)
    F = lambda ea, k: struct.unpack('>%df' % k, m.read(ea, 4 * k))
    for name, lst, n, stride, first, ch in stages(folder):
        i = int(name[:2]); j = m.u32(first_of(first, n, stride), 32)
        if i == 5:
            D, A, Z = m.u32(j[13], 3); p = F(j[15], 32); k = lambda a, b: (1/(a - b), -b/(a - b))
            s.buf('in', 3*N + N//2, layers(m, Z=Z)); s.buf('mat', 8192, swap(m.read(j[17], 8192)))
            c = p[4:7] + (0,) + tuple((p[8+t] - p[4+t])/H0 for t in range(3)) + (0,) + tuple((p[12+t] - p[4+t])/W0 for t in range(3)) + (0,) + p[16:19] + (0,) + p[20:24] + (p[24],) + k(p[25], p[26]) + (0,) + k(p[28], p[27]); c = pad(c)
            s.tex('pic', W0, H0, d=rgba(full(m, D)))
            for t in ('mot', 'foc', 'out'): s.tex(t, W0, H0)
            for t in ('h0', 'h1', 'h2'): s.tex(t, W0//2, H0//2, 'rgba32f')
            s.tex('tiles', W0//64, H0//88); s.run('motion', *g, c, t2='in', t3='mat', u0='mot')
            s.run('focus_half', W0//16, H0//16, t0='pic', t1='mot', u2='h0'); s.run('focus_x', W0//16, H0//16, t0='h0', u2='h1'); s.run('focus_y', W0//16, H0//16, t0='h1', u2='h2')
            s.run('focus_mix', *g, t0='pic', t1='mot', t4='h2', u0='foc'); s.run('motion_max', W0//64, H0//88, t0='mot', u0='tiles'); s.run('motion_blur', *g, t0='foc', t1='mot', t4='tiles', u0='out')
        for ea, d in ch: m.write(ea, d)
        if i == 5: ref['mot'] = full(m, Z)
        if i == 6: ref['foc'] = full(m, A)
        if i == 7: ref['out'] = full(m, D); break
    out = s.go(['mot', 'foc', 'out']); e = Counter(min(9, abs(((a - b + 128) & 255) - 128)) for a, b in zip(out['mot'], ref['mot'])); print('motion (bytes that differ by n):', dict(sorted(e.items())))
    for n in ('foc', 'out'): compare(n, out[n], rgba(ref[n]))
def tail(folder, v):
    m = view(folder, v); s = Script(); ref = {}
    F = lambda ea, k: struct.unpack('>%df' % k, m.read(ea, 4 * k)); fl = None; names = []
    for name, lst, n, stride, first, ch in stages(folder):
        i = int(name[:2]); j = m.u32(first_of(first, n, stride), 32)
        if i == 8:
            e, lo, cap = F(j[13] + 16, 3); s.tex('pic', W0, H0, d=rgba(m.read(j[15], W0*4*H0)))
            w = m.read(j[17], W0*H0); s.tex('part', W0, H0, d=rgba(m.read(j[16], W0*4*H0))); s.counts('log', 256); s.tex('mixed', W0, H0); s.tex('glow', W0//2, H0//2)
            s.tex('weight', W0, H0, 'r32f', struct.pack('<%df' % (W0*H0), *(w[(y >> 1)*W0*2 + (y & 1)*4 + (x >> 2)*8 + (x & 3)] for y in range(H0) for x in range(W0))))
            s.run('mix', W0//16, H0//22, pad((e, lo*16, cap*16)), t0='pic', t1='part', t4='weight', u0='mixed', u1='glow', u2='log')
        if i == 18: fl = pad(F(j[13], 32) + F(first + 76, 1))
        if i == 26:
            names = bloom(s, 'glow', fl); gain, white, A, B, C, D, E, FF, tr, tg, tb, sat = F(j[15] + 12, 12)
            cv = lambda x: (x*(A*x + C*B) + D*E) / (x*(A*x + B) + D*FF) - E/FF
            a = first_of(first, n, stride); x0, y0 = F(a + 84, 2); x1 = F(a + stride + 92, 1)[0]; y1 = F(a + (n//VIEWS - 1)*stride + 96, 1)[0]
            s.buf('table', 4096, m.read(j[13], 4096)); s.tex('final', W0, H0)
            s.run('final', W0//8, H0//8, (gain, white, A, B, C, D, E, FF, tr, tg, tb, sat) + F(j[17], 3) + (0, x0, y0, x1, y1, 1/cv(white)), t0='mixed', t1='s25', t3='table', u0='final')
        for ea, d in ch: m.write(ea, d)
        if i == 8: ref['mixed'] = m.read(j[15], W0*4*H0); ref['glow'] = m.read(j[18], W0*H0); ref['log'] = m.read(j[19], 256//VIEWS)
        elif i == 26: ref['final'] = m.read(j[18], W0*4*H0)
        elif i > 8:
            k = name[3:]
            if k == 'E2BB00': ref['s18'] = m.read(at(m.u32(first, 32)[17], 3), W0*H0//16)
            else:
                j = m.u32(first, 32); w = j[14] if k == 'E0E400' else j[16]//4; w //= 2 if k == 'E26C00' else 1; dst = j[14] if k == 'E56200' else j[13] if k == 'E0E400' else j[15]
                ref[name[:2] and 's' + name[:2]] = m.read(at(dst, {W0 >> t: t for t in range(6)}[w]), w*4*(w*H0//W0))
    out = s.go(['mixed', 'glow', 'log', 'final'] + names)
    for n in ['mixed', 'glow'] + names + ['final']: compare(n, out[n], rgba(ref[n]), n[0] == 's' or n == 'glow')
    k = 64//VIEWS; a = [t/16384/(W0*11) for t in struct.unpack('<64I', out['log'])[V*k:]]; b = struct.unpack('>%df' % k, ref['log']); print('brightness: largest difference %.5f' % max(abs(x - y) for x, y in zip(a, b)))
if __name__ == '__main__':
    os.makedirs(W, exist_ok=True); build(); f = sys.argv[1] if len(sys.argv) > 1 else 'meta/pfx'; n = Mem(f).u32(Mem(f).u32(0xF4A450)[0], 2)[1]
    for v in range(n):
        if n > 1: print('view', v)
        head(f, v); middle(f, v); tail(f, v)
