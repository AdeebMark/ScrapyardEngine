# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""The post-FX shaders in every form (size, HDR, with DLSS) as Wine's compiler makes them, against Microsoft's: same random
pictures in, results compared. Wine's d3dcompiler_47 has compiled some of them without a word and wrongly (2026-12-28).
pfx_wine_test.py: needs the Ubuntu of tools/dev/linux/setup.sh. Work files: meta/pfx_wine."""
import os, random, re, struct, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pfx_shader_test as T
W = 'meta/pfx_wine'; os.makedirs(W, exist_ok=True); os.makedirs(T.W, exist_ok=True); T.build()
body = open(T.W + '/s.hlsl').read(); body = body[body.index('cbuffer'):]
names = re.search(r'pf_entry\[PF_SHADERS\] = \{(.*?)\}', open('../ps3recomp/libs/video/rsx_live_postfx.h').read(), re.S)[1]; names = re.findall(r'"(\w+)"', names)
C = r'''#include <windows.h>
#include <d3dcompiler.h>
#include <stdio.h>
int main(int c, char** v) { static char s[400000]; pD3DCompile D = (pD3DCompile)GetProcAddress(LoadLibraryA("d3dcompiler_47.dll"), "D3DCompile");
  for (int d = 1; d < c; d++) { char p[200]; sprintf(p, "%s/s.hlsl", v[d]); FILE* f = fopen(p, "rb"); size_t n = fread(s, 1, sizeof s, f); fclose(f); s[n] = 0;
    static const char* const e[] = { ENTRIES };
    for (int i = 0; i < (int)(sizeof e / sizeof *e); i++) { ID3DBlob *b = 0, *x = 0;
      if (!strcmp(e[i], strstr(s, "#define LIT\n") ? "mix" : "mix_lit")) continue;
      if (FAILED(D(s, n, "postfx", 0, 0, e[i], "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &b, &x))) { printf("%s %s: %s\n", v[d], e[i], x ? (char*)x->lpVtbl->GetBufferPointer(x) : "?"); continue; }
      sprintf(p, "%s/%s.cso", v[d], e[i]); f = fopen(p, "wb"); fwrite(b->lpVtbl->GetBufferPointer(b), 1, b->lpVtbl->GetBufferSize(b), f); fclose(f); } }
  return 0; }'''
open(W + '/cc.c', 'w').write(C.replace('ENTRIES', ','.join('"%s"' % n for n in names)))
subprocess.check_call([r'C:\Program Files\LLVM\bin\clang-cl.exe', '/nologo', '/D_CRT_SECURE_NO_WARNINGS', W + '/cc.c', '/Fo' + W + '/cc.obj', '/Fe' + W + '/cc.exe'])
forms = [(rs, hdr, lit) for rs in (1, 2, 3) for hdr in (0, 1) for lit in (0, 1)]
for rs, hdr, lit in forms:
    d = '%s/%d%d%d' % (W, rs, hdr, lit); os.makedirs(d, exist_ok=True)
    for f in os.listdir(d): os.remove(d + '/' + f)
    open(d + '/s.hlsl', 'w', newline='\n').write('#define RS %d\n#define LIT_RS 1.5000\n#define SMOOTH_BLUR 1\n#define %s 1\n#define MIX %s\n%s\n' % (rs, 'HDR' if hdr else 'SDR', 'mix_lit' if lit else 'mix', '#define LIT' if lit else '') + body)
dirs = ' '.join('%d%d%d' % f for f in forms)
r = subprocess.run(['wsl.exe', '-d', 'Ubuntu-24.04', '-u', 'player', '--', 'bash', '-c', 'cd %s && WINEDEBUG=-all WINEPREFIX=~/run/prefix ~/run/wine/bin/wine cc.exe %s' % (W, dirs)], capture_output=True, text=True); print(r.stdout.strip())
random.seed(5); pic = lambda n: bytes(random.randrange(256) for _ in range(n)); bad = 0; w, h = 128, 176
few = lambda n: b''.join(bytes((random.randrange(256), random.randrange(256), random.randrange(256), random.choice((1, 1, 2, 5)))) for _ in range(n))
F = struct.pack; P = {'rgba8': few(w * h), 'rg32f': b''.join(F('<2f', random.uniform(1, 90), random.random()) for _ in range(w * h)), 'rgba32f': b''.join(F('<4f', *(random.uniform(0, 300) for _ in range(4))) for _ in range(w * h)), 'r32f': b''.join(F('<f', random.random()) for _ in range(w * h))}
wants = {'ao': 'rg32f', 'ao_blur_x': 'r32f', 'ao_blur_y': 'r32f', 'join': 'r32f', 'focus_x': 'rgba32f', 'focus_y': 'rgba32f', 'blur_y': 'rgba32f', 'mix_lit': 'rgba32f'}
raw = pic(1 << 20)
for f in forms:
    d = '%s/%d%d%d' % (W, *f)
    s = []
    for n in names:
        if n == ('mix' if f[2] else 'mix_lit') or (f[2] and n != 'mix_lit'): continue       # the others are the same in both
        t0 = wants.get(n, 'rgba8'); t1 = 'rg32f' if n in ('ao_blur_x', 'ao_blur_y', 'join') else 'rgba32f' if n == 'focus_mix' else 'rgba8'
        c = [random.uniform(.05, 2) for _ in range(44)] + [w // f[0], h // f[0], 0, 0]
        if n in ('mix', 'mix_lit'): c[44:] = [1280, 704, 0, 0]
        if n == 'light': pass
        S = T.Script(); S.n = 1000 * len(s)
        S.tex('a', w, h, t0, P[t0]); S.tex('b', w, h, t1, P[t1]); S.tex('e', w, h, 'r32f', P['r32f']); S.buf('r', len(raw), raw); S.buf('q', len(raw), raw)
        S.tex('o0', w, h); S.tex('o1', w, h, 'rgba32f' if n == 'final' and f[1] else 'rgba8')
        S.counts('o2', 256) if n in ('mix', 'mix_lit') else S.tex('o2', w, h, 'rgba32f')
        S.run(n, *((w // 16, h // 22) if n in ('mix', 'mix_lit') else (w // 8, h // 8)), c, t0='a', t1='b', t4='e', t2='r', t3='q', u0='o0', u1='o1', u2='o2')
        s.append(n); os.environ.pop('PFX_CSO', None); g = []
        for who in (0, 1):
            if who: os.environ['PFX_CSO'] = d
            for o in ('o0', 'o1', 'o2'): S.l.append('save %s %s/%s.bin' % (o, W, o))
            open(W + '/script.txt', 'w').write('\n'.join(S.l)); S.l = S.l[:-3]
            subprocess.check_call([os.path.abspath(T.EXE), d + '/s.hlsl', W + '/script.txt']); g.append([open('%s/%s.bin' % (W, o), 'rb').read() for o in ('o0', 'o1', 'o2')])
        os.environ.pop('PFX_CSO', None); far = []
        for i, (a, b) in enumerate(zip(*g)):
            if i == 2 and n in ('mix', 'mix_lit'): x, y = (struct.unpack('<%dI' % (len(q) // 4), q) for q in (a, b)); far.append(sum(abs(p - q) > 1 + 1e-3 * p for p, q in zip(x, y)) / len(x))
            elif i == 2 or (i == 1 and n == 'final' and f[1]):
                x, y = (struct.unpack('<%df' % (len(q) // 4), q) for q in (a, b)); far.append(sum(not (p == q or (p != p and q != q) or abs(p - q) <= 2e-3 * max(abs(p), abs(q), 1e-2)) for p, q in zip(x, y)) / len(x))
            else: far.append(sum(abs(p - q) > 2 for p, q in zip(a, b)) / len(a))
        used = [any(x) for x in g[0]]
        if max(far) > .002 or not any(used): bad += 1; print('RS%d HDR%d LIT%d %-12s different: %s  written: %s' % (*f, n, ' '.join('%.2f%%' % (100 * x) for x in far), used))
print('shaders that differ or wrote nothing:', bad)
