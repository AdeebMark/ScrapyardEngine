#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Puts the kit of a download together, on the developer's PC: what a player needs to make the game from their own copy without installing
anything and without an administrator.

    tools\\dev\\build_runtime.bat, tools\\dev\\build_engine.bat, then   python tools/make_kit.py

    kit\\twistedmetal.exe   the engine, ready built; nothing of the game in it          kit\\engine.txt   what the game code must fit to
    kit\\clang              clang-cl.exe, lld-link.exe and their headers (LLVM)          kit\\python       Python with pycryptodome
    kit\\hd_make.exe        the tool of the HD textures (tools/hd)                       kit\\redist   Microsoft's C++ runtime, which the engine needs
    kit\\licenses
kit\\ stays out of git; tools/make_release.py packs it. Python's files are fetched once and checked by their sums."""
import glob, hashlib, io, os, re, shutil, subprocess, sys, urllib.request, zipfile
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..')); KIT = os.path.join(ROOT, 'kit'); sys.path.insert(0, os.path.join(ROOT, 'tools'))
LLVM = os.path.join(os.environ.get('ProgramFiles', r'C:\Program Files'), 'LLVM')
PYTHON = 'https://www.python.org/ftp/python/3.12.10/python-3.12.10-embed-amd64.zip', '4acbed6dd1c744b0376e3b1cf57ce906f9dc9e95e68824584c8099a63025a3c3'
CRYPTO = 'pycryptodome-4.8.1-cp39-abi3-win_amd64.whl', 'cdef5c786b1796b0d0be2e331dda2f2257f164643a708fe34235f9505d8c0e03'
def fetch(url, want):
    p = os.path.join(ROOT, 'build_engine', 'fetched', url.rsplit('/', 1)[1]); os.makedirs(os.path.dirname(p), exist_ok=True)
    if not os.path.exists(p):
        with urllib.request.urlopen(url) as r, open(p, 'wb') as f: shutil.copyfileobj(r, f)
    b = open(p, 'rb').read()
    if hashlib.sha256(b).hexdigest() != want: os.remove(p); raise SystemExit('%s is not what it was: %s' % (url, hashlib.sha256(b).hexdigest()))
    return zipfile.ZipFile(io.BytesIO(b))
def fresh(*p):
    d = os.path.join(KIT, *p); shutil.rmtree(d, ignore_errors=True); os.makedirs(d); return d
def main():
    exe = os.path.join(ROOT, 'build_engine', 'twistedmetal.exe'); os.makedirs(KIT, exist_ok=True)
    shutil.copyfile(exe, os.path.join(KIT, 'twistedmetal.exe')); info = os.path.join(KIT, 'engine.txt')
    if os.path.exists(info): os.remove(info)
    subprocess.run([exe, os.path.join(ROOT, 'input', 'EBOOT.elf')], env=dict(os.environ, TM_KIT_INFO=info), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60)
    if not os.path.exists(info): raise SystemExit('The engine did not say what it needs.')
    # the hooks in the translated code call functions of ours: each must be among those the engine hands over, or no player can link the game (a PC that builds all in one does not notice)
    calls = {n for f in glob.glob(os.path.join(ROOT, 'src', 'recomp', '*')) for n in re.findall(r'\b(tm_\w+)\s*\(', open(f, encoding='utf-8', errors='replace').read())}
    gives = {re.sub(r'^\?(\w+)@@.*', r'\1', l.split()[1]) for l in open(info) if l.startswith('give ')}
    if not calls or calls - gives: raise SystemExit('The engine does not hand over: %s. See GIVES in tools/kit_link.py.' % (', '.join(sorted(calls - gives)) or 'src/recomp is missing'))
    # the same for what our own pieces inside the translated SPU code take from the C library (0.3.0: getenv was missing, no player could have linked the game)
    lib = set(re.findall(r'\b(\w+)\s*\([^()]*\)\s*;', ''.join(open(os.path.join(ROOT, 'src', 'code_inc', n), encoding='utf-8').read() for n in ('stdlib.h', 'stdio.h', 'string.h'))))
    used = {n for f in glob.glob(os.path.join(ROOT, 'src', 'compat', 'spu_*.h')) for n in re.findall(r'\b(\w+)\s*\(', re.sub(r'(?s)#ifdef SPF_RECORD.*?#endif', '', open(f, encoding='utf-8').read()))}
    if (used & lib) - gives: raise SystemExit('The engine does not hand over: %s. See LIB in tools/kit_link.py.' % ', '.join(sorted((used & lib) - gives)))
    d = fresh('clang')
    for n in ('clang-cl.exe', 'lld-link.exe'): shutil.copyfile(os.path.join(LLVM, 'bin', n), os.path.join(d, n))
    inc = glob.glob(os.path.join(LLVM, 'lib', 'clang', '*', 'include'))[-1]; probe = os.path.join(ROOT, 'build_engine', 'probe.c')
    open(probe, 'w').write(''.join('#include <%s>\n' % h for h in ('intrin.h', 'immintrin.h', 'x86intrin.h', 'stdint.h', 'stddef.h', 'stdarg.h', 'float.h', 'limits.h', 'mm_malloc.h', 'stdbool.h')) + '#ifndef __cplusplus\n#include <stdatomic.h>\n#endif\n')
    import player_build; used = set()         # as the game code is compiled: the C++ part and the C part, each for both kinds of processor, ask for different ones
    modes = [player_build.PPU] + [player_build.SPU + a for a in (['/arch:AVX2'], ['/arch:AVX512', '-mavx512vbmi'])]
    def run(inc, mode, *what): return subprocess.run([os.path.join(d, 'clang-cl.exe'), '-nologo', *what, '/Zs', '/X', '-imsvc' + inc, '-imsvc' + os.path.join(ROOT, 'src', 'code_inc'), *mode, probe], capture_output=True, text=True)
    for m in modes:
        r = run(inc, m, '/clang:-M'); got = {os.path.basename(x) for x in re.findall(r'[^\\/\s]+\.h\b', r.stdout) if os.path.exists(os.path.join(inc, os.path.basename(x)))}; used |= got
        if r.returncode or 'immintrin.h' not in got or len(got) < 60: raise SystemExit('The headers of clang could not be listed: ' + r.stderr[:500])
    os.makedirs(os.path.join(d, 'include')); [shutil.copyfile(os.path.join(inc, n), os.path.join(d, 'include', n)) for n in used]
    for m in modes:
        r = run(os.path.join(d, 'include'), m)
        if r.returncode: raise SystemExit('A header is missing in the kit: ' + r.stderr[:500])
    d = fresh('python'); z = fetch(*PYTHON); z.extractall(d); [os.remove(p) for p in glob.glob(os.path.join(d, '*._pth'))]       # with that file it would not look beside a script
    lib = os.path.join(d, 'python312.zip')
    with zipfile.ZipFile(lib) as z: z.extractall(os.path.join(d, 'Lib'))
    shutil.copyfile(os.path.join(ROOT, 'tools', 'kit_sitecustomize.py'), os.path.join(d, 'Lib', 'sitecustomize.py'))      # for Wine
    os.remove(lib)                           # unpacked, or it takes parts of another Python that is installed on the PC
    w = os.path.join(ROOT, 'build_engine', 'fetched'); subprocess.run([sys.executable, '-m', 'pip', 'download', '-q', '--no-deps', '--only-binary=:all:', '--platform', 'win_amd64', '--python-version', '312', 'pycryptodome==4.8.1', '-d', w], check=True)
    b = open(os.path.join(w, CRYPTO[0]), 'rb').read()
    if hashlib.sha256(b).hexdigest() != CRYPTO[1]: raise SystemExit('pycryptodome is not the file expected.')
    with zipfile.ZipFile(io.BytesIO(b)) as z:
        for n in z.namelist():
            if (n.startswith('Crypto/') and 'SelfTest' not in n and not n.endswith('.pyi')) or 'LICENSE' in n: z.extract(n, os.path.join(d, 'Lib', 'site-packages'))
    sys.path.insert(0, os.path.join(ROOT, 'tools', 'hd')); import setup_hd
    have = sorted(glob.glob(os.path.join(setup_hd.visual_studio(), 'VC', 'Redist', 'MSVC', '14.*', 'x64', 'Microsoft.VC*.CRT'))); d = fresh('redist')      # Microsoft lets these be passed on beside a program
    for n in ('msvcp140.dll', 'msvcp140_1.dll', 'msvcp140_2.dll', 'vcruntime140.dll', 'vcruntime140_1.dll'): shutil.copyfile(os.path.join(have[-1], n), os.path.join(d, n))
    shutil.copyfile(os.path.join(ROOT, 'sdk', 'sdl3', 'bin', 'SDL3.dll'), os.path.join(d, 'SDL3.dll'))      # the controllers; tools/player_build.py puts all of these beside the game
    at = os.path.join(ROOT, 'build_engine', 'hd'); os.makedirs(at, exist_ok=True); old = os.path.join(KIT, 'hd_make.exe')
    if os.path.exists(old): os.remove(old)
    shutil.copyfile(setup_hd.ensure_tool(at), old)
    d = fresh('licenses'); shutil.copyfile(os.path.join(ROOT, 'docs', 'licenses', 'LLVM.txt'), os.path.join(d, 'LLVM.txt')); [shutil.copyfile(os.path.join(ROOT, 'docs', 'licenses', n), os.path.join(d, n)) for n in ('glslang.txt', 'SPIRV-Tools.txt')]; shutil.copyfile(os.path.join(KIT, 'python', 'LICENSE.txt'), os.path.join(d, 'Python.txt'))
    for n, f in (('NVIDIA-DLSS-SDK.txt', 'dlss/LICENSE.txt'), ('AMD-FSR-SDK.md', 'fsr/LICENSE.md'), ('Intel-XeSS.txt', 'xess/LICENSE.txt'), ('SDL3.txt', 'sdl3/LICENSE.txt')):       # the engine is built with them
        shutil.copyfile(os.path.join(ROOT, 'sdk', *f.split('/')), os.path.join(d, n))
    l = [os.path.join(a, f) for a, _, fs in os.walk(KIT) for f in fs]; print('kit: %d files, %.0f MB, engine %s' % (len(l), sum(map(os.path.getsize, l)) / 1e6, open(info).readline().split()[1]))
if __name__ == '__main__': main()
