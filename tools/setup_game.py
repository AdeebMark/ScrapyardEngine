#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Everything from your own copy of the game to a playable build, in one go (the launcher runs this too).

    python tools/setup_game.py --source "D:\\Twisted Metal (UK).iso" --rpcs3
    python tools/setup_game.py --check          only list the programs it needs, as JSON
    python tools/setup_game.py --install NAME   get one of them (winget or pip)
    python tools/setup_game.py --install-all    get all that are missing

--source  the disc image, or a folder with PS3_GAME in it. Not needed when input\\PS3_GAME is there.
--rpcs3   only for a copy whose program (EBOOT.BIN) is still encrypted: fetches RPCS3 from its makers' releases, lets it
          decrypt the program, and deletes it again. Without need of it nothing is fetched.
--eboot   the same by hand: the decrypted EBOOT.elf (RPCS3: Utilities > Decrypt PS3 Binaries), or --keys <scetool key
          file>. No keys come with this project.
--redo    do every step again, also those that are done.
--build-only  after an update that needs no new translation: only build, and prepare the shaders.
--dlss --fsr --xess     fetch the files of NVIDIA, AMD or Intel for that upscaler first (tools/get_dlss.py).
--jobs N  compilers at a time (default: by processors and memory).

UK release BCES01400 only. A step that is done is skipped the next time, so it can be stopped and started again.
All that comes out is made from your files, on this PC, and stays out of git.
Progress on stdout, for the launcher: "@step <n> <all> <name>", "@part <done> <all>", "@done", "@failed <why>".
How to do the steps by hand, and what they do: docs/building.md."""
import argparse, ctypes, glob, hashlib, json, os, re, shutil, struct, subprocess, sys, time, urllib.request, zlib
from concurrent.futures import ThreadPoolExecutor, as_completed

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
# a download brings the runtime's source inside and, in kit\\, the engine ready built with a compiler for the game code (tools/make_kit.py)
KIT = os.path.isfile(os.path.join(ROOT, 'kit', 'engine.txt')); INSIDE = os.path.isdir(os.path.join(ROOT, 'ps3recomp', 'tools'))
RUNTIME = os.path.join(ROOT, 'ps3recomp') if INSIDE else os.path.abspath(os.path.join(ROOT, '..', 'ps3recomp'))
P = os.path.join(RUNTIME, 'tools')
RUNTIME_URL, RUNTIME_COMMIT = 'https://github.com/sp00nznet/ps3recomp.git', 'e85647a3'
PATCH = os.path.join(ROOT, 'docs', 'ps3recomp-uk-menu.patch')
STAMPS = os.path.join('meta', 'setup.json')
PY = sys.executable
NO_WINDOW = 0x08000000

class Failed(Exception):
    """Why it stopped; wrong: 'game' or 'eboot' when it is that file of the player's that has to be another one."""
    def __init__(self, why, wrong=None): super().__init__(why); self.wrong = wrong
def say(*a): print(*a, flush=True)
def part(done, of): say('@part %d %d' % (done, of))

def first(*paths):
    for p in paths:
        q = shutil.which(p) or (p if os.path.isfile(p) else None)
        if q: return q
LOCAL = os.environ.get('LOCALAPPDATA', ''); PF = os.environ.get('ProgramFiles', r'C:\Program Files')
PF86 = os.environ.get('ProgramFiles(x86)', r'C:\Program Files (x86)'); LINKS = os.path.join(LOCAL, r'Microsoft\WinGet\Links')
def seven_zip(): return first('7z', PF + r'\7-Zip\7z.exe')
def git(): return first('git', PF + r'\Git\cmd\git.exe')
def visual_studio():
    w = PF86 + r'\Microsoft Visual Studio\Installer\vswhere.exe'
    if not os.path.isfile(w): return None
    r = subprocess.run([w, '-latest', '-products', '*', '-requires', 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64', '-property', 'installationPath'],
                       capture_output=True, text=True, creationflags=NO_WINDOW)
    return r.stdout.strip() or None
def packages():
    try: import Crypto.Cipher.AES, capstone; return sys.version.split()[0]
    except ImportError: return None
def tools():
    """What the steps need: (name, where it was found or None, how to get it)."""
    if KIT: return [('Everything needed', os.path.join(ROOT, 'kit'), '')]
    return [
        ('Python packages', packages(), '"%s" -m pip install pycryptodome capstone' % PY),
        ('Git', git(), 'winget install Git.Git'),
        ('CMake', first('cmake', PF + r'\CMake\bin\cmake.exe'), 'winget install Kitware.CMake'),
        ('Ninja', first('ninja', LINKS + r'\ninja.exe'), 'winget install Ninja-build.Ninja'),
        ('LLVM (clang)', first(PF + r'\LLVM\bin\clang-cl.exe'), 'winget install LLVM.LLVM'),
        ('Visual Studio Build Tools', visual_studio(), 'winget install Microsoft.VisualStudio.2022.BuildTools --override "--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"'),
        ('7-Zip', seven_zip(), 'winget install 7zip.7zip'),
    ]

WINGET = {0x8A150011: 'the file from its maker was damaged', 0x8A150014: 'winget does not know it', 0x8A150044: 'this PC does not seem to be online', 0x8A15010C: 'it was cancelled', 0x8A150109: 'Windows has to be started again first', 0x8A15010A: 'Windows has to be started again first', 0x8A150102: 'another installation is running; wait until it is over'}
def install_all():
    """Every program that is missing, without questions of its own (Windows still asks for permission)."""
    todo = [(n, g) for n, f, g in tools() if not f]
    if not todo: say('@done'); return 0
    if any(g.startswith('winget') for n, g in todo) and not (shutil.which('winget') or os.path.exists(LOCAL + r'\Microsoft\WindowsApps\winget.exe')):
        say('@failed Windows\' program installer (winget) is missing. Get "App Installer" from the Microsoft Store, then try again.'); return 1
    failed = []
    for i, (n, g) in enumerate(todo, 1):
        say('@step %d %d %s' % (i, len(todo), n)); say('> ' + g)
        if g.startswith('winget'): g += ' -e --silent --disable-interactivity --accept-source-agreements --accept-package-agreements'
        p = subprocess.Popen(g, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace', creationflags=NO_WINDOW)
        for l in p.stdout:
            l = l.strip()
            if len(l) > 3 and not re.search('[\u2580-\u259f]', l): say(l)
        code = p.wait() & 0xFFFFFFFF
        if not dict((x, f) for x, f, _ in tools())[n]:
            why = WINGET.get(code, 'error %s' % (hex(code) if code > 0xFFFF else code)); failed.append('%s: %s' % (n, why)); say('%s could not be installed: %s' % (n, why))
    if failed: say('@failed ' + '; '.join(failed)); return 1
    say('@done'); return 0

def run(cmd, show=None, cwd=None, env=None, title=None):
    """Runs a program; every line goes to `show`. Its last lines are printed when it fails."""
    last = []
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=cwd, env=env, text=True, encoding='utf-8', errors='replace', creationflags=NO_WINDOW)
    for line in p.stdout:
        line = line.rstrip('\n')
        if line.strip(): last = (last + [line])[-25:]
        if show: show(line)
    if p.wait():
        say('\n'.join(last)); raise Failed('%s ended with error %d' % (title or os.path.basename(cmd[1] if cmd[0] == PY else cmd[0]), p.returncode))
    return last
def tool(name, *a, **k): return run([PY, os.path.join(P, name), *a], **k)
def own(name, *a, **k): return run([PY, os.path.join('tools', *name.split('/')), *a], **k)

def sha1(path):
    h = hashlib.sha1()
    with open(path, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''): h.update(b)
    return h.hexdigest()
def key_of(*paths):
    """One hash over files, line ends aside."""
    h = hashlib.sha1()
    for p in paths:
        with open(p, 'rb') as f: h.update(os.path.basename(p).encode() + b'\0' + f.read().replace(b'\r\n', b'\n'))
    return h.hexdigest()
def table():
    with open(os.path.join('tools', 'spu_programs_uk.json')) as f: return json.load(f)

# ---- the steps --------------------------------------------------------------------------------------------------------
def disc_id(folder):
    try:
        with open(os.path.join(folder, 'PS3_GAME', 'PARAM.SFO'), 'rb') as f: b = f.read()
    except OSError: return None
    m = re.search(rb'B[CL][A-Z]{2}\d{5}', b)
    return m.group().decode() if m else None
def step_files(a):
    if disc_id('input') == 'BCES01400' and os.path.isdir(r'input\PS3_GAME\USRDIR') and not os.path.exists(r'input\.unfinished'): return say('input\\PS3_GAME is there.')
    if not a.source: raise Failed('No game files yet: choose your disc image or its folder.')
    need = 16 << 30
    if shutil.disk_usage(ROOT).free < need: raise Failed('Not enough room on this drive: the game needs 16 GB.')
    os.makedirs('input', exist_ok=True); open(r'input\.unfinished', 'w').close()
    if os.path.isdir(a.source):
        src = a.source if os.path.basename(os.path.normpath(a.source)).upper() != 'PS3_GAME' else os.path.dirname(os.path.normpath(a.source))
        if disc_id(src) != 'BCES01400': raise Failed('This folder does not hold the UK release (BCES01400); found: %s' % disc_id(src), 'game')
        files = [os.path.join(d, f) for d, _, fs in os.walk(os.path.join(src, 'PS3_GAME')) for f in fs]
        size = [os.path.getsize(f) for f in files]; done = 0; shown = 0
        for f, n in zip(files, size):
            to = os.path.join('input', os.path.relpath(f, src)); os.makedirs(os.path.dirname(to), exist_ok=True)
            if not (os.path.exists(to) and os.path.getsize(to) == n): shutil.copyfile(f, to)
            done += n
            if done - shown > 100 << 20: shown = done; part(done >> 20, sum(size) >> 20)
    elif KIT or not seven_zip():
        import iso_read
        try: say('%d files' % iso_read.extract(a.source, 'input', part))
        except iso_read.NotADisc as e: raise Failed('This image could not be read: %s.' % e, 'game')
        if disc_id('input') != 'BCES01400': raise Failed('This image does not hold the UK release (BCES01400); found: %s' % disc_id('input'), 'game')
    else:
        # 7-Zip shows its percentage with backspaces, not lines: read it in small pieces.
        p = subprocess.Popen([seven_zip(), 'x', '-y', '-bsp1', '-bso0', '-oinput', a.source, 'PS3_GAME'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, creationflags=NO_WINDOW)
        text = ''; tail = ''; at = -1
        for b in iter(lambda: p.stdout.read1(256), b''):
            t = b.decode('utf-8', 'replace'); tail = (tail + t)[-1500:]; text = (text + t)[-300:]
            m = re.findall(r'(\d+)%', text)
            if m and int(m[-1]) != at: at = int(m[-1]); part(at, 100)
        r = p.wait()
        # "Headers Error" is normal for this disc image, so the files are judged and not the exit code.
        if r: say('7-Zip: ' + ' '.join(re.sub(r'\x08+|\s+', ' ', tail).split()[-40:]))
        if disc_id('input') != 'BCES01400': raise Failed('This image does not hold the UK release (BCES01400); found: %s' % disc_id('input'))
        if len(glob.glob(r'input\PS3_GAME\USRDIR\**\*.psarc', recursive=True)) < 100: raise Failed('The disc image could not be read completely.', 'game')
    os.remove(r'input\.unfinished')
def unsigned_elf(path, want):
    """The ELF inside a SELF that is only packed, not encrypted (key revision 0x8000, as in many decrypted copies); None: encrypted."""
    with open(path, 'rb') as f: d = f.read()
    if d[:4] != b'SCE\0' or struct.unpack_from('>H', d, 8)[0] != 0x8000: return None
    whole = d[struct.unpack_from('>Q', d, 16)[0]:]                  # most tools put the file behind the header as it is
    if hashlib.sha1(whole).hexdigest() == want: return whole
    head, phdr, shdr, parts = struct.unpack_from('>4Q', d, 0x30); eh = d[head:head + 0x40]; phoff, shoff = struct.unpack_from('>QQ', eh, 0x20)
    phsize, phnum, shsize, shnum = struct.unpack_from('>4H', eh, 0x36); out = bytearray()
    def put(at, b): out.extend(bytes(max(0, at + len(b) - len(out)))); out[at:at + len(b)] = b
    put(0, eh); put(phoff, d[phdr:phdr + phnum * phsize])
    for i in range(phnum):
        at, size, packed = struct.unpack_from('>QQI', d, parts + i * 0x20); b = d[at:at + size]
        if size: put(struct.unpack_from('>Q', d, phdr + i * phsize + 8)[0], zlib.decompress(b) if packed == 2 else b)
    if shoff and shnum: put(shoff, d[shdr:shdr + shnum * shsize])
    return bytes(out)
# RPCS3 (GPL-2.0) and the small unpacker of 7-Zip (LGPL): one fixed release each, from their makers' own pages, never passed on with this project
FETCH = {'rpcs3.7z': ('https://github.com/RPCS3/rpcs3-binaries-win/releases/download/build-127867be7ace3eb40b2bdc0ac0b2e75bfedce18b/rpcs3-v0.0.44-20783-127867be_win64_msvc.7z', 36659823,
                      '86704603ad1889da591bed5cfa05b57631681e931db2b3482f176e7be6fde79d'),
         '7zr.exe': ('https://github.com/ip7z/7zip/releases/download/26.06/7zr.exe', 600064, 'e80db2dad715a6c5adabe292d31ed54e11f4e9b99ca349827b50573b175891bc')}
ICU = 'cbFromUWriteUChars cbToUWriteUChars close countAvailable fromUCountPending fromUnicode getAvailableName getFromUCallBack getMaxCharSize getName getStandardName getToUCallBack reset setFromUCallBack setToUCallBack toUCountPending toUnicode'.split()
def icu(folder):
    """Wine has no icuuc.dll, a part of Windows that RPCS3's libraries do not start without. They take rare text encodings from it and nothing else; this one, made here, says that it knows none."""
    import player_build
    c = os.path.join(folder, 'icuuc.c'); clang = os.path.join(player_build.KIT, 'clang'); names = ['ucnv_' + n for n in ICU] + ['ucnv_open', 'UCNV_FROM_U_CALLBACK_SUBSTITUTE', 'UCNV_TO_U_CALLBACK_SUBSTITUTE']
    with open(c, 'w') as f:
        f.write('void *ucnv_open(const char *n, int *e) { *e = 4; return 0; }\n' + ''.join('long long %s(void) { return 0; }\n' % n for n in names if n != 'ucnv_open'))
    for cmd in ([player_build.clang(), '-nologo', '-c', '/X', '/GS-', '/Zl', '-w', '-TC', '-Fo' + c + '.obj', '--', c],
                [os.path.join(clang, 'lld-link.exe'), '/nologo', '/DLL', '/NOENTRY', '/NODEFAULTLIB', '/MACHINE:X64', *('/EXPORT:' + n for n in names), '/OUT:' + os.path.join(folder, 'icuuc.dll'), c + '.obj']):
        x = subprocess.run(cmd, capture_output=True, text=True, errors='replace', env=player_build.env(), creationflags=NO_WINDOW)
        if x.returncode: say((x.stdout + x.stderr)[-800:]); return
def by_rpcs3(path, to):
    """Lets RPCS3 decrypt the program at `path` into `to`. It needs no window and no firmware for that; everything of it is deleted afterwards."""
    d = os.path.join(ROOT, 'meta', 'rpcs3'); by_hand = ' Choose the decrypted EBOOT.elf yourself, or use a decrypted copy.'
    # RPCS3 wants Microsoft's C++ runtime installed in Windows: with a copy beside it, it stops with "incorrectly installed module"
    system = os.path.join(os.environ.get('SystemRoot', r'C:\Windows'), 'System32')
    if any(not os.path.isfile(os.path.join(system, n)) for n in ('msvcp140.dll', 'msvcp140_1.dll', 'msvcp140_2.dll', 'vcruntime140.dll', 'vcruntime140_1.dll')):
        raise Failed('The game program in this copy is encrypted, and RPCS3, which decrypts it, needs the Microsoft Visual C++ runtime. Install it from https://aka.ms/vs/17/release/vc_redist.x64.exe and start again.' + by_hand.replace(' Choose', ' Or choose'), 'eboot')
    shutil.rmtree(d, ignore_errors=True); os.makedirs(d); done = 0; of = sum(x[1] for x in FETCH.values())
    try:
        say('The game program in this copy is encrypted. Getting RPCS3 from its makers to decrypt it ...')
        for name, (url, _, want) in FETCH.items():
            h = hashlib.sha256()
            try:
                with urllib.request.urlopen(url, timeout=60) as r, open(os.path.join(d, name), 'wb') as f:
                    while b := r.read(1 << 18): f.write(b); h.update(b); done += len(b); part(done, of)
            except OSError as e: raise Failed('RPCS3 could not be downloaded (%s).' % e + by_hand, 'eboot')
            if h.hexdigest() != want: raise Failed('The download of %s is not the file expected.' % name + by_hand, 'eboot')
        ctypes.windll.kernel32.SetErrorMode(1)                  # a library it misses: an error code, not a message box
        app = os.path.join(d, 'app'); exe = os.path.join(app, 'rpcs3.exe'); shutil.copyfile(path, os.path.join(d, 'EBOOT.BIN'))
        def quiet(*c):
            p = subprocess.Popen(c, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=d, creationflags=NO_WINDOW)
            try: return p.communicate(timeout=120)[0].decode('utf-8', 'replace').strip()[-600:]
            except subprocess.TimeoutExpired:
                subprocess.run(['taskkill', '/F', '/T', '/PID', str(p.pid)], capture_output=True, creationflags=NO_WINDOW); return 'no end after 2 minutes'
        said = quiet(os.path.join(d, '7zr.exe'), 'x', '-y', '-oapp', 'rpcs3.7z')
        if os.path.isfile(exe):
            if KIT and not os.path.isfile(os.path.join(system, 'icuuc.dll')): icu(app)
            said = quiet(exe, '--allow-any-location', '--decrypt', 'EBOOT.BIN')        # by its name: letters of another script in the path get lost on the way
        out = os.path.join(d, 'EBOOT.elf')
        if not os.path.isfile(out): say(said); raise Failed('RPCS3 could not decrypt the game program.' + by_hand, 'eboot')
        shutil.copyfile(out, to); say('RPCS3 has decrypted the game program.')
    finally: shutil.rmtree(d, ignore_errors=True)
def step_eboot(a):
    to = r'input\EBOOT.elf'; want = table()['elf_sha1']
    if os.path.exists(to) and not a.eboot:
        if sha1(to) == want: return say(to + ' is there.')
        raise Failed('input\\EBOOT.elf is not the one of the UK release v01.01.')
    src = a.eboot
    if src:
        with open(src, 'rb') as f: head = f.read(4)
        if head == b'\x7fELF': shutil.copyfile(src, to + '.tmp')
        else: src_self = src; src = None
    else:                                # a copy may bring the readable one along
        near = [os.path.join(d, 'EBOOT.ELF') for d in (r'input\PS3_GAME\USRDIR', a.source or 'input', os.path.join(a.source or 'input', 'USRDIR'))]
        src = next((p for p in near if os.path.isfile(p)), None); src_self = r'input\PS3_GAME\USRDIR\EBOOT.BIN'
        if src: shutil.copyfile(src, to + '.tmp')
        else:
            with open(src_self, 'rb') as f:
                if f.read(4) == b'\x7fELF': src = src_self; shutil.copyfile(src, to + '.tmp')
    if not src:
        with open(src_self, 'rb') as f: head = f.read(4)
        if head != b'SCE\0': raise Failed('%s is not a PS3 program file.' % src_self, 'eboot')
        try: elf = unsigned_elf(src_self, want)
        except (struct.error, zlib.error): raise Failed('%s is damaged.' % src_self, 'eboot')
        if elf:
            with open(to + '.tmp', 'wb') as f: f.write(elf)
        elif a.keys: own('decrypt_self.py', src_self, '-o', to + '.tmp', '--keys', a.keys)
        elif a.rpcs3: by_rpcs3(src_self, to + '.tmp')
        else: raise Failed("The game program (EBOOT.BIN) in this copy is encrypted. Choose its decrypted EBOOT.elf too, or use a decrypted copy.", 'eboot')
    if sha1(to + '.tmp') != want: os.remove(to + '.tmp'); raise Failed('This EBOOT is not the one of the UK release v01.01 (BCES01400).', 'eboot')
    os.replace(to + '.tmp', to)
def step_runtime(a):
    if INSIDE: return say('The runtime is part of this copy.')
    g = git()
    def q(*c, inp=None): return subprocess.run([g, '-C', RUNTIME, *c], capture_output=True, text=True, creationflags=NO_WINDOW)
    if not os.path.isdir(os.path.join(RUNTIME, '.git')):
        if os.path.exists(RUNTIME) and os.listdir(RUNTIME): raise Failed(RUNTIME + ' exists but is not ps3recomp.')
        run([g, 'clone', '-c', 'core.autocrlf=false', '-n', RUNTIME_URL, RUNTIME], show=say, title='git clone')
        run([g, '-C', RUNTIME, 'checkout', '-q', '--detach', RUNTIME_COMMIT], title='git checkout')
    patch = os.path.join(ROOT, 'meta', 'runtime.patch')      # with the line ends the runtime has
    with open(PATCH, 'rb') as f, open(patch, 'wb') as t: t.write(f.read().replace(b'\r\n', b'\n'))
    applied = os.path.join(ROOT, 'meta', 'runtime.applied.patch')
    if q('apply', '--check', '-R', patch).returncode == 0: shutil.copyfile(patch, applied); return say('Our changes to ps3recomp are in.')
    # after an update an older set of our changes is in: take exactly that one out (kept from the last time, or from this repo's history)
    old = os.path.join(ROOT, 'meta', 'runtime.old.patch')
    def olds():
        if os.path.exists(applied): yield open(applied, 'rb').read()
        def own_git(*c): return subprocess.run([g, '-C', ROOT, *c], capture_output=True, creationflags=NO_WINDOW).stdout
        for c in own_git('log', '-n', '20', '--format=%H', '--', 'docs/ps3recomp-uk-menu.patch').decode().split(): yield own_git('show', c + ':docs/ps3recomp-uk-menu.patch')
    if q('status', '--porcelain').stdout.strip():
        for b in olds():
            with open(old, 'wb') as t: t.write(b.replace(b'\r\n', b'\n'))
            if b and q('apply', '--check', '-R', old).returncode == 0:
                if q('apply', '-R', old).returncode: raise Failed('The older changes could not be taken out of ' + RUNTIME)
                say('Took out the older set of our changes.'); break
    if q('status', '--porcelain', '--untracked-files=no').stdout.strip():
        raise Failed('%s has other changes than ours. Save them, clean the folder (git stash -u), and start again.' % RUNTIME)
    if not q('rev-parse', 'HEAD').stdout.startswith(RUNTIME_COMMIT): run([g, '-C', RUNTIME, 'checkout', '-q', '--detach', RUNTIME_COMMIT], title='git checkout')
    r = q('apply', patch)
    if r.returncode: say(r.stderr[-1500:]); raise Failed('Our changes do not fit this copy of ps3recomp.')
    shutil.copyfile(patch, applied)
def step_ppu(a):
    e = r'input\EBOOT.elf'; n = 0
    def did():
        nonlocal n; n += 1; part(n, 7)
    r = subprocess.run([PY, os.path.join(P, 'elf_parser.py'), e, '--imports'], capture_output=True, creationflags=NO_WINDOW)
    if r.returncode: raise Failed('elf_parser.py ended with an error')
    with open(r'meta\imports.json', 'wb') as f: f.write(r.stdout)
    did()
    tool('find_functions.py', e, '--output', r'meta\functions.json'); did()
    own('seed_gaps.py', '--region', 'uk'); did()
    tool('ppu_loader.py', e, '-o', 'meta\\'); did()
    # into a folder of its own first: a stopped lift must not look like a finished one
    new = r'src\recomp.new'; shutil.rmtree(new, ignore_errors=True)
    tool('ppu_lifter.py', e, '--functions', r'meta\functions.seeded.json', '--hle-stubs', r'meta\EBOOT.imports.json', '--toc', '0xF21968',
         '--code-end', '0xC7BD3C', '--chunk-lines', '300000', '--output', new, '-j', str(os.cpu_count() or 4)); did()
    shutil.rmtree(r'src\recomp', ignore_errors=True); os.replace(new, r'src\recomp'); did()
    own('post_lift.py', '--region', 'uk'); did()
def step_spu(a):
    t = table(); elf = open(r'input\EBOOT.elf', 'rb').read(); jobs = []
    for d in (r'meta\spu', r'meta\jobs_elf', r'meta\jobs_bin'): shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
    for q in t['programs']:
        b = elf[q['offset']:q['offset'] + q['size']]
        if hashlib.sha1(b).hexdigest() != q['sha1']: raise Failed('SPU program %s is not where it should be' % q['name'])
        with open((r'meta\spu\%s.elf' if q['kind'] == 'image' else r'meta\jobs_bin\%s.bin') % q['name'], 'wb') as f: f.write(b)
    def lift(q):
        name, elf_ = q['name'], r'meta\spu\%s.elf' % q['name']
        if q['kind'] != 'image':
            base = '0xA00' if q['kind'] == 'pm' else '0x0'; elf_ = r'meta\jobs_elf\%s.elf' % name
            tool('wrap_spu_elf.py', r'meta\jobs_bin\%s.bin' % name, '--entry', base, '--base', base, '--out', elf_)
        out = r'src\spu_gen\%s' % name; shutil.rmtree(out, ignore_errors=True)
        tool('spu_lifter.py', elf_, '--auto-functions', elf_, '--symbol-prefix', name + '_', '-o', out)
    os.makedirs(r'src\spu_gen', exist_ok=True); of = len(t['programs']) + 3
    with ThreadPoolExecutor(max(1, min(12, (os.cpu_count() or 4) - 1))) as ex:
        for n, f in enumerate(as_completed([ex.submit(lift, q) for q in t['programs']]), 1): f.result(); part(n, of)
    own('dev/lift_sound.py'); part(of - 2, of)
    own('dev/spu_fastloop.py'); part(of - 1, of)
    tool('build_spu_workloads.py', '--images', r'meta\spu', '--lifted', r'src\spu_gen', '--out', r'src\spu_gen\spu_workloads.c', '--title', 'twistedmetal', '--constructor', '--skip-lift'); part(of, of)
def build(bat, a):
    def show(line):
        m = re.match(r'\[(\d+)/(\d+)\]', line)
        if m: part(int(m[1]), int(m[2]))
        elif re.search(r'\berror(:| [A-Z]+\d)|^FAILED:', line): say(line[:400])
    env = dict(os.environ, TM_JOBS=str(a.jobs)); env['PATH'] = os.path.dirname(PY) + os.pathsep + env['PATH']
    run([os.environ.get('ComSpec', 'cmd.exe'), '/d', '/c', os.path.join('tools', 'dev', bat)], show=show, env=env, title=bat)
def step_build_runtime(a):
    if KIT: return say('Built already: it is in the engine.')
    build('build_runtime.bat', a)
def step_build_game(a):
    # an update may hook more of the translated functions; writes nothing when they are in place
    if os.path.exists(r'src\recomp\ppu_recomp.h'):
        r = subprocess.run([PY, os.path.join('tools', 'post_lift.py'), '--region', 'uk'], capture_output=True, text=True, creationflags=NO_WINDOW)
        if r.returncode == 3:            # it holds hooks this version does not have (LIFT_AGAIN there)
            say('This update needs a new translation of the game code.'); step_ppu(a)
        elif r.returncode: say((r.stdout + r.stderr)[-1500:]); raise Failed('post_lift.py ended with an error')
    if not KIT: return build('build_game.bat', a)
    import player_build
    try: player_build.build(part, say, a.jobs); player_build.engine(say)
    except player_build.Stopped as e: raise Failed(str(e))
def step_cars(a):
    try: own('dev/car_model.py', 'all', os.path.join('build', 'vehicles'), title='our vehicles')
    except Failed as e: say('Our own vehicles could not be made (%s): the game is without them.' % e)
def step_shaders(a):
    exe = r'build\twistedmetal.exe'; phases = {'programs': 0, 'text': 1, 'shaders': 1, 'pipelines': 2}
    def show(line):
        m = re.match(r'prepare (\w+) (\d+) (\d+)', line)
        if m: part(int((phases.get(m[1], 0) + int(m[2]) / max(1, int(m[3]))) * 1000), 3000)
    env = dict(os.environ, TM_PREPARE='1', PS3_VFS_ROOT=os.path.join(ROOT, 'input'))
    try: run([exe, os.path.join(ROOT, 'input', 'EBOOT.elf')], show=show, env=env, title='shader preparation')
    except Failed as e: say('The shaders could not be prepared (%s): the game makes them while you play.' % e)

def main():
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--source'); ap.add_argument('--eboot'); ap.add_argument('--keys'); ap.add_argument('--jobs', type=int, default=0)
    ap.add_argument('--build-only', action='store_true'); ap.add_argument('--rpcs3', action='store_true'); [ap.add_argument('--' + n, action='store_true') for n in ('dlss', 'fsr', 'xess')]; ap.add_argument('--redo', action='store_true'); ap.add_argument('--check', action='store_true'); ap.add_argument('--install', metavar='NAME'); ap.add_argument('--install-all', action='store_true')
    a = ap.parse_args(); os.chdir(ROOT); os.environ['PYTHONHASHSEED'] = '0'     # the same translation every time
    if a.check:
        print(json.dumps([dict(name=n, found=f, get=g) for n, f, g in tools()])); return 0
    if a.install_all: return install_all()
    if a.install:
        get = dict((n, g) for n, f, g in tools()).get(a.install)
        if not get: say('Unknown program: ' + a.install); return 1
        say(get); return subprocess.run(get).returncode
    for k in ('source', 'eboot', 'keys'):
        if getattr(a, k) and not os.path.exists(getattr(a, k)): say('@failed %s does not exist' % getattr(a, k)); return 1
    if not a.jobs:                       # a chunk of the lifted code takes up to 3 GB to compile
        class M(ctypes.Structure): _fields_ = [('n', ctypes.c_ulong), ('load', ctypes.c_ulong)] + [(x, ctypes.c_ulonglong) for x in ('total', 'free', 'tp', 'fp', 'tv', 'fv', 'x')]
        m = M(); m.n = ctypes.sizeof(M); ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(m))
        a.jobs = max(1, min(os.cpu_count() or 4, int(m.total >> 30) // 3))
    missing = ['%s: %s' % (n, g) for n, f, g in tools() if not f]
    if missing: say('Missing programs:\n  ' + '\n  '.join(missing)); say('@failed Programs are missing: ' + ', '.join(m.split(':')[0] for m in missing)); return 1
    os.makedirs('meta', exist_ok=True)
    try:
        with open(STAMPS) as f: stamps = json.load(f)
    except (OSError, ValueError): stamps = {}
    lifters = lambda *n: [os.path.join(P, x) for x in n]
    dev = lambda *n: [os.path.join('tools', 'dev', x) for x in n]
    # (name, what it does, the files its result depends on besides the EBOOT, what must exist when it is done); no files: looks for itself
    steps = [('Game files', step_files, None, None), ('Game program', step_eboot, None, None), ('Runtime source', step_runtime, None, None),
             ('Translate the game code', step_ppu, lambda: lifters('ppu_lifter.py', 'find_functions.py', 'ppu_loader.py', 'elf_parser.py') + ['tools/seed_gaps.py', 'tools/post_lift.py', 'tools/region_uk.json'], r'src\recomp\ppu_recomp.h'),
             ('Translate the SPU programs', step_spu, lambda: lifters('spu_lifter.py', 'wrap_spu_elf.py', 'build_spu_workloads.py') + ['tools/spu_programs_uk.json'] + dev('lift_sound.py', 'spu_localize.py', 'spu_fastloop.py', 'spu_expr.py'), r'src\spu_gen\spu_workloads.c'),
             ('Build the runtime', step_build_runtime, None, None), ('Build the game', step_build_game, None, None), ('Make our vehicles', step_cars, None, None), ('Prepare the shaders', step_shaders, None, None)]
    if a.build_only: steps = steps[2:3] + steps[5:]
    ups = [n for n in ('dlss', 'fsr', 'xess') if getattr(a, n)]
    if ups: steps.insert(0, ('Get the upscaler', lambda a: own('get_dlss.py', *ups), None, None))
    try:
        for i, (name, f, on, result) in enumerate(steps, 1):
            say('@step %d %d %s' % (i, len(steps), name)); t = time.time()
            if on:
                k = table()['elf_sha1'] + key_of(*on())
                if stamps.get(name) == k and os.path.exists(result) and not a.redo: say('Done before.'); continue
                stamps.pop(name, None)
                with open(STAMPS, 'w') as s: json.dump(stamps, s)
            f(a)
            if on:
                stamps[name] = k
                with open(STAMPS, 'w') as s: json.dump(stamps, s)
            say('%s: %.0f s' % (name, time.time() - t))
    except (Failed, OSError) as e:
        if getattr(e, 'wrong', None): say('@wrong %s %s' % (e.wrong, e))
        say('@failed %s' % e); return 1
    if not os.path.exists(r'build\twistedmetal.exe'): say('@failed The build made no build\\twistedmetal.exe'); return 1
    say('@done'); return 0
if __name__ == '__main__': sys.exit(main())
