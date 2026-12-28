#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Compiles the translated game code to build\\game_code.dll with the kit that comes in the download (tools/make_kit.py): clang and its
linker, no Visual Studio, no CMake, no Ninja, nothing installed.

A part that is made is kept under build\\code by a hash over everything it is made of, so a stopped build goes on and an update makes only
what changed. Used by tools/setup_game.py; alone: python tools/player_build.py [--jobs N]"""
import ctypes, glob, hashlib, os, re, shutil, subprocess, sys, threading, time
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..')); KIT = os.path.join(ROOT, 'kit'); RUNTIME = os.path.join(ROOT, 'ps3recomp') if os.path.isdir(os.path.join(ROOT, 'ps3recomp', 'tools')) else os.path.abspath(os.path.join(ROOT, '..', 'ps3recomp'))
sys.path.insert(0, os.path.join(ROOT, 'tools')); import kit_link
OUT = os.path.join(ROOT, 'build', 'code'); NO_WINDOW = 0x08000000
BOTH = ['-nologo', '-c', '/X', '-w', '/O2', '/Ob2', '/GS-', '/Zl', '/Zc:tlsGuards-', '-ffp-contract=off', '-fno-math-errno', '-DNDEBUG', '-DTM_REGION_UK=1', '-DTM_TITLE_BCES01400=1', '-DTM_US_ADDRESS_HOOKS=1']
PPU = ['/arch:AVX2', '-TP', '-std:c++20', '-DPPU_NO_STORE_WATCH=1']
SPU = ['-TC', '/std:c17', '-frounding-math', '-DSPU_RZ_ALWAYS=1', '-DSPU_LS_NODIAG=1', '-DSPU_FROM_ENGINE=__declspec(dllimport)']
class Stopped(Exception): pass
def clang(): return os.path.join(KIT, 'clang', 'clang-cl.exe')
def there(): return os.path.isfile(clang()) and os.path.isfile(os.path.join(KIT, 'engine.txt'))
def memory():
    class M(ctypes.Structure): _fields_ = [('n', ctypes.c_ulong), ('load', ctypes.c_ulong)] + [(x, ctypes.c_ulonglong) for x in ('total', 'free', 'tp', 'fp', 'tv', 'fv', 'x')]
    m = M(); m.n = ctypes.sizeof(M); ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(m)); return m
def env():
    e = {k: os.environ[k] for k in ('SystemRoot', 'TEMP', 'TMP', 'USERPROFILE') if k in os.environ}; e['PATH'] = os.path.join(os.environ['SystemRoot'], 'System32'); return e
def vbmi():
    """AVX-512 with VBMI: the SPU code is quicker there. Asked of clang, which knows this processor."""
    if os.environ.get('TM_AVX512'): return os.environ['TM_AVX512'] == 'ON'
    r = subprocess.run([clang(), '-nologo', '/clang:-march=native', '/clang:-dM', '/E', '/X', '-TC', os.path.join(ROOT, 'src', 'code_inc', 'assert.h')], capture_output=True, text=True, env=env(), creationflags=NO_WINDOW)
    return '__AVX512VBMI__' in r.stdout
def jobs_file():
    """The list of the SPU jobs, as CMakeLists.txt makes it."""
    d = os.path.join(ROOT, 'src', 'spu_gen'); names = sorted(n for n in os.listdir(d) if n.startswith('job_')) + sorted(n for n in os.listdir(d) if n.startswith('pm_'))
    t = '#include "spu_workload.h"\nextern void spu_begin_image(int image_id);\n'; r = ''
    for i, n in enumerate(names, 13):
        at = '00000A00' if n.startswith('pm_') else '00000000'
        t += 'extern void %s_spu_func_%s(spu_context*); extern void %s_spu_recomp_register(void);\n' % (n, at, n)
        r += '    spu_begin_image(%d); %s_spu_recomp_register();\n    spu_workload_register_img(0x%sULL, %s_spu_func_%s, %d, "%s");\n' % (i, n, n.split('_', 1)[1], n, at, i, n)
    return t + '__attribute__((constructor(200))) static void tm_spu_jobs_register(void)\n{\n' + r + '    spu_begin_image(0);\n}\n'
def write(path, text):
    b = text.encode()
    if not (os.path.exists(path) and open(path, 'rb').read() == b): open(path, 'wb').write(b)
def build(part, say, jobs=0):
    os.makedirs(OUT, exist_ok=True); R = lambda *a: os.path.join(RUNTIME, *a); S = lambda *a: os.path.join(ROOT, 'src', *a)
    write(os.path.join(OUT, 'tm_spu_jobs.c'), jobs_file()); write(os.path.join(OUT, 'game_link.c'), kit_link.game(open(os.path.join(KIT, 'engine.txt')).read()))
    inc = ['-imsvc' + os.path.join(KIT, 'clang', 'include'), '-imsvc' + S('code_inc'), *('-I' + x for x in (S(), S('compat'), S('recomp'), R('runtime', 'ppu'), R('runtime', 'spu'), R('include'), R('libs', 'spurs')))]
    fast = vbmi(); isa = ['/arch:AVX512', '-mavx512vbmi', '-mprefer-vector-width=256'] if fast else ['/arch:AVX2']; say('SPU code for AVX-512: %s' % ('yes' if fast else 'no'))
    todo = [(f, PPU) for f in glob.glob(S('recomp', '*.cpp'))] + [(f, SPU + isa) for f in glob.glob(S('spu_gen', '**', '*.c'), recursive=True) + [os.path.join(OUT, 'tm_spu_jobs.c')]] + [(os.path.join(OUT, 'game_link.c'), ['-TC', '/arch:AVX2'])]
    common = hashlib.sha256(repr((BOTH, os.path.getsize(clang()))).encode())
    for f in sorted(f for d in (S('code_inc'), S('compat'), R('runtime', 'ppu'), R('runtime', 'spu')) for f in glob.glob(os.path.join(d, '*')) if os.path.isfile(f) and (f.endswith('.h') or f.endswith('atomic'))) + [S('recomp', 'ppu_recomp.h'), S('rate_fix.h'), S('rate_calypso.h'), S('code_link.h')]:
        common.update(os.path.basename(f).encode() + open(f, 'rb').read())
    units = []
    for f, flags in todo:
        h = common.copy(); h.update(repr(flags).encode() + open(f, 'rb').read())
        for x in glob.glob(os.path.join(os.path.dirname(f), '*.h')) if 'spu_gen' in f else []: h.update(open(x, 'rb').read())
        name = '_'.join(os.path.relpath(f, ROOT).split(os.sep)[-2:]); units.append((os.path.getsize(f), f, flags, os.path.join(OUT, '%s.%s.obj' % (name, h.hexdigest()[:24]))))
    keep = {u[3] for u in units}
    for f in glob.glob(os.path.join(OUT, '*.obj')) + glob.glob(os.path.join(OUT, '*.tmp')):
        if f not in keep: os.remove(f)
    left = sorted((u for u in units if not os.path.exists(u[3])), key=lambda u: u[0]); of = sum(u[0] for u in units) + 1; done = [of - 1 - sum(u[0] for u in left)]
    m = memory(); most = jobs or max(1, min(os.cpu_count() or 4, int(m.total >> 30) // 3)); lock = threading.Condition(); busy = [0]; bad = []; part(done[0] * 1000 // of, 1000)
    def work():
        while True:
            with lock:
                while left and not bad and busy[0] and memory().free < 2500 << 20: lock.wait(1)      # a big part takes up to 3 GB
                if not left or bad: return
                n, f, flags, obj = left.pop(); busy[0] += 1
            r = subprocess.run([clang(), *BOTH, *flags, *inc, '-Fo' + obj + '.tmp', '--', f], capture_output=True, text=True, encoding='utf-8', errors='replace', env=env(), creationflags=NO_WINDOW)
            with lock:
                busy[0] -= 1; lock.notify_all()
                if r.returncode or not os.path.exists(obj + '.tmp'): bad.append('%s: %s' % (os.path.basename(f), (r.stdout + r.stderr)[-1500:] or 'error %d' % r.returncode)); return
                os.replace(obj + '.tmp', obj); done[0] += n; part(done[0] * 1000 // of, 1000)
    ts = [threading.Thread(target=work) for _ in range(min(most, len(left)))]; [t.start() for t in ts]; [t.join() for t in ts]
    if bad: say(bad[0]); raise Stopped('The game code could not be compiled: ' + bad[0].split(':')[0])
    dll = os.path.join(ROOT, 'build', 'game_code.dll'); rsp = os.path.join(OUT, 'link.rsp')
    open(rsp, 'w', encoding='utf-8').write('\n'.join('"%s"' % u[3] for u in sorted(units, key=lambda u: u[3])))
    r = subprocess.run([os.path.join(KIT, 'clang', 'lld-link.exe'), '/nologo', '/DLL', '/NOENTRY', '/NODEFAULTLIB', '/MACHINE:X64', '/OPT:REF', '/OPT:NOICF', '/DYNAMICBASE', '/HIGHENTROPYVA', '/Brepro', '/IMPLIB:' + os.path.join(OUT, 'unused.lib'), '/OUT:' + dll + '.tmp', '@' + rsp],
        capture_output=True, text=True, errors='replace', env=env(), creationflags=NO_WINDOW)
    if r.returncode: say((r.stdout + r.stderr)[-3000:]); raise Stopped('The game code could not be linked')
    os.replace(dll + '.tmp', dll); part(1000, 1000)
def engine(say):
    """The engine out of the kit becomes build\\twistedmetal.exe, with an icon made from the player's own files."""
    to = os.path.join(ROOT, 'build', 'twistedmetal.exe'); new = os.path.join(ROOT, 'build', 'twistedmetal.new.exe'); shutil.copyfile(os.path.join(KIT, 'twistedmetal.exe'), new)
    try:
        at = os.path.join(ROOT, 'build', 'exe_icon'); subprocess.run([sys.executable, os.path.join(ROOT, 'tools', 'make_exe_icon.py'), os.path.join(ROOT, 'input'), at], check=True, capture_output=True, creationflags=NO_WINDOW)
        put_icon(new, open(os.path.join(at, 'game.ico'), 'rb').read())
    except (OSError, subprocess.CalledProcessError) as e: say('No icon for the exe (%s)' % e); shutil.copyfile(os.path.join(KIT, 'twistedmetal.exe'), new)
    for f in glob.glob(os.path.join(KIT, 'redist', '*.dll')): shutil.copyfile(f, os.path.join(ROOT, 'build', os.path.basename(f)))
    os.replace(new, to)
def put_icon(exe, ico):
    k = ctypes.WinDLL('kernel32', use_last_error=True); k.BeginUpdateResourceW.restype = ctypes.c_void_p; k.BeginUpdateResourceW.argtypes = [ctypes.c_wchar_p, ctypes.c_int]
    k.UpdateResourceW.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_ushort, ctypes.c_char_p, ctypes.c_uint]; k.EndUpdateResourceW.argtypes = [ctypes.c_void_p, ctypes.c_int]
    n = int.from_bytes(ico[4:6], 'little'); group = ico[:6]; h = k.BeginUpdateResourceW(exe, 0)
    if not h: raise ctypes.WinError(ctypes.get_last_error())
    ok = True
    for i in range(n):                       # RT_ICON is 3, RT_GROUP_ICON 14
        e = ico[6 + 16 * i:22 + 16 * i]; size, at = int.from_bytes(e[8:12], 'little'), int.from_bytes(e[12:16], 'little'); group += e[:12] + (i + 1).to_bytes(2, 'little')
        ok = k.UpdateResourceW(h, 3, i + 1, 1033, ico[at:at + size], size) and ok
    ok = k.UpdateResourceW(h, 14, 1, 1033, group, len(group)) and ok
    if not k.EndUpdateResourceW(h, 0 if ok else 1) or not ok: raise ctypes.WinError(ctypes.get_last_error())
if __name__ == '__main__':
    t = time.time(); build(lambda a, b: print('\r%d/%d' % (a, b), end='', flush=True), print, int(sys.argv[sys.argv.index('--jobs') + 1]) if '--jobs' in sys.argv else 0); print('\n%.0f s' % (time.time() - t))
