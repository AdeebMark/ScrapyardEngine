#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""Makes the files of a release: three for the launcher's updates (launcher/update.cpp) and the installer. It uploads nothing.

    python tools/make_release.py --new-key                      once: the key the releases are signed with
    python tools/make_release.py 0.2.0 --note "What is new"     dist\\0.2.0\\update.txt, update.sig, the package and
                                                                ScrapyardEngine-Setup.exe, the one file a new player needs,
                                                                or ScrapyardEngine-<version>-windows-x64.zip, the same to unpack
                                                                and start; Recomp Launcher takes that one (recomplauncher.json)

The launcher shows the description of each release on GitHub as "What's new" (launcher/ui/extras.js leaves out the downloads and the like). --note is
what launchers up to 0.2.1 show, and later ones when GitHub's list cannot be read.

Before the first release: put the line --new-key prints, and the address, into launcher/version.h. Every release: the new
version in launcher/version.h, commit, build the launcher (tools\\dev\\build_launcher.bat), put the kit together (tools/make_kit.py), this, then upload all five files
to one release on GitHub (not a pre-release: the launcher asks for the latest one). The private key stays in %USERPROFILE%\\.scrapyard\\update_key.pem: keep a copy in a safe place and
never share it. Without it no launcher out there accepts another update.

Only files git knows are packed, plus the launcher's exe, the kit (kit\\: engine, compiler, Python) and the runtime's source (..\\ps3recomp, with our changes). It stops when something looks like a part of the game or names a person."""
import argparse, hashlib, os, re, subprocess, sys, zipfile
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
KEY = os.path.join(os.path.expanduser('~'), '.scrapyard', 'update_key.pem')
LEAVE_OUT = re.compile(r'^(CLAUDE\.md|docs/notes/|\.claude/|\.github/|\.vscode/|launcher/tests/|server/|docs/online\.md$)')
GAME_ENDS = ('.elf', '.self', '.sprx', '.bin', '.iso', '.psarc', '.rtt', '.dram', '.vram', '.ngp', '.hkx', '.edat', '.rap', '.trp', '.pkg', '.ltn', '.gfx', '.pam', '.dds', '.pem')
OURS = re.compile(r'^data/cars/\w+/paint\.dds$')       # the paints of our own vehicles, made by tools/cars/*.py from nothing of the game
GAME_FOLDERS = ('input/', 'gamedata/', 'meta/', 'scratch/', 'hd/', 'sdk/', 'src/recomp/', 'src/spu_gen/', 'build/')
PORTABLE = {     # beside the folder engine in the portable zip
    'Start Scrapyard Engine.cmd': '@echo off\nstart "" "%~dp0engine\\build\\ScrapyardEngine.exe"\n',
    'Start on Linux.sh': '#!/bin/bash\nexec bash "$(dirname "$(readlink -f "$0")")/engine/tools/linux/start.sh" "$@"\n',
    'READ ME FIRST.txt': """Scrapyard Engine %s, portable. Windows 10 or 11, 64-bit.

1. Unpack the whole zip into a folder with a short path in English letters, outside OneDrive,
   for example D:\\ScrapyardEngine. The drive needs 20 GB of free space.
2. Start "Start Scrapyard Engine.cmd".
3. Open the page Game files, choose your own copy of the game and press Start.

BRING YOUR OWN GAME: no game files are in here. You need the UK release (BCES01400).
Only if the game program in your copy is still encrypted, the launcher offers to download RPCS3 from its makers and decrypt it with that
(it needs Microsoft's Visual C++ runtime, which most PCs have; the launcher says so if yours does not).
Linux (experimental): start "Start on Linux.sh" instead, in a terminal the first time. It gets Wine, DXVK, vkd3d-proton and
Microsoft's WebView2 from their makers into the folder linux beside engine (5 GB while it does, 2.7 GB in the end) and says so when your system misses something.
Everything stays in this folder: the game, your saves and your settings. Nothing is installed, and no administrator is needed.
Only the launcher's web view cache is kept by Windows in its usual place.
The licences are in engine\\LICENSE, engine\\LICENSE-SCRAPYARD.md engine\\docs\\licenses, engine\\kit\\licenses and engine\\ps3recomp\\LICENSE.
"""}
def sha(b): return hashlib.sha256(b).hexdigest()
def git(*a): return subprocess.run(['git', '-C', ROOT, *a], capture_output=True, check=True).stdout.decode('utf-8')

def key_line(key):
    q = key.public_key().pointQ
    return '#define SCRAPYARD_UPDATE_KEY   "%064x%064x"' % (int(q.x), int(q.y))
def new_key(path):
    from Crypto.PublicKey import ECC
    if os.path.exists(path): raise SystemExit('There is a key already: %s\nIts line for launcher/version.h:\n%s' % (path, key_line(ECC.import_key(open(path).read()))))
    os.makedirs(os.path.dirname(path), exist_ok=True); k = ECC.generate(curve='P-256')
    with open(path, 'x') as f: f.write(k.export_key(format='PEM'))
    print('The key is in %s. Keep a copy in a safe place.\nThis line goes into launcher/version.h:\n%s' % (path, key_line(k)))
RUNTIME = os.path.abspath(os.path.join(ROOT, '..', 'ps3recomp')); RUNTIME_PARTS = re.compile(r'^(libs|runtime|include|tools|cmake|third_party|tests)/|^(CMakeLists\.txt|LICENSE|README\.md|CONTRIBUTORS\.md|requirements\.txt)$')
def runtime_files():
    """ps3recomp's source with our changes, as it goes into ps3recomp/ of a download and of the public repository."""
    g = lambda *a: subprocess.run(['git', '-C', RUNTIME, *a], capture_output=True, check=True).stdout
    names = [n for n in g('ls-files', '-z', '--cached', '--others', '--exclude-standard').decode().split('\0') if n and RUNTIME_PARTS.match(n) and os.path.isfile(os.path.join(RUNTIME, n))]
    g('add', '-A'); now = g('diff', '--cached'); g('reset', '-q')
    if now != open(os.path.join(ROOT, 'docs', 'ps3recomp-uk-menu.patch'), 'rb').read().replace(b'\r\n', b'\n'): raise SystemExit('ps3recomp has other changes than docs/ps3recomp-uk-menu.patch.')
    return {'ps3recomp/' + n: open(os.path.join(RUNTIME, n), 'rb').read() for n in names}
def kit_files(a_version=None):
    k = os.path.join(ROOT, 'kit'); r = {}
    for d, _, fs in os.walk(k):
        for f in fs:
            if '__pycache__' not in d: r[os.path.relpath(os.path.join(d, f), ROOT).replace(os.sep, '/')] = open(os.path.join(d, f), 'rb').read()
    need = ['kit/twistedmetal.exe', 'kit/engine.txt', 'kit/hd_make.exe', 'kit/redist/SDL3.dll', 'kit/redist/msvcp140.dll', 'kit/redist/msvcp140_1.dll', 'kit/redist/msvcp140_2.dll', 'kit/redist/vcruntime140.dll', 'kit/redist/vcruntime140_1.dll', 'kit/clang/clang-cl.exe', 'kit/clang/lld-link.exe', 'kit/clang/include/immintrin.h', 'kit/python/python.exe', 'kit/python/Lib/site-packages/Crypto/Cipher/AES.py', 'kit/licenses/LLVM.txt', 'kit/licenses/Python.txt']
    if any(n not in r for n in need): raise SystemExit('The kit is not complete: ' + ', '.join(n for n in need if n not in r) + '. python tools/make_kit.py')
    if a_version and a_version.encode() not in r['kit/twistedmetal.exe']: raise SystemExit('The engine in the kit is not version %s: build it again.' % a_version)
    for n in ('kit/twistedmetal.exe', 'kit/hd_make.exe'):       # our own programs: no folder of this PC in them
        u = os.environ.get('USERNAME', '').encode()
        if len(u) > 2 and re.search(rb'(?i)[\\/]users[\\/]+' + re.escape(u), r[n]): raise SystemExit(n + " names this PC's user folder.")
    return r
def wrong(name, data):
    """Why a file must not go out, or None."""
    low = name.lower()
    if (low.endswith(GAME_ENDS) and not OURS.match(low)) or low.startswith(GAME_FOLDERS): return 'a place or kind of file of the game'
    if data[:4] in (b'SCE\0', b'\x7fELF', b'PSAR', b'TwkB'): return 'a file of the game'
    if len(data) > 8 << 20: return 'larger than 8 MB'
    user = os.environ.get('USERNAME', '')
    if b'\0' not in data[:4096] and len(user) > 2 and re.search(rb'(?i)[\\/]users[\\/]+' + re.escape(user.encode()), data): return "this PC's user folder"
def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('version', nargs='?'); ap.add_argument('--note', action='append', default=[]); ap.add_argument('--new-key', action='store_true')
    ap.add_argument('--key', default=KEY); ap.add_argument('--out', default=os.path.join(ROOT, 'dist')); ap.add_argument('--exe', default=os.path.join(ROOT, 'build', 'ScrapyardEngine.exe'))
    ap.add_argument('--test', action='store_true', help='for launcher/tests: skips the checks of the version and of uncommitted changes')
    a = ap.parse_args()
    if a.new_key: return new_key(a.key)
    if not a.version or not re.fullmatch(r'\d+\.\d+\.\d+', a.version): raise SystemExit('The version is three numbers: 0.2.0')
    if not os.path.exists(a.key): raise SystemExit('No key yet: python tools/make_release.py --new-key')
    from Crypto.PublicKey import ECC; from Crypto.Signature import DSS; from Crypto.Hash import SHA256
    key = ECC.import_key(open(a.key).read()); exe = open(a.exe, 'rb').read()
    if not a.test:
        h = open(os.path.join(ROOT, 'launcher', 'version.h'), encoding='utf-8').read()
        if '#define SCRAPYARD_VERSION      "%s"' % a.version not in h or a.version.replace('.', ',') + ',0' not in h: raise SystemExit('launcher/version.h has another version than %s.' % a.version)
        if key_line(key) not in h: raise SystemExit('launcher/version.h has another key. The right line:\n' + key_line(key))
        if git('status', '--porcelain', '--untracked-files=no').strip(): raise SystemExit('There are changes that are not committed.')
        if a.version.encode('utf-16-le') not in exe: raise SystemExit('build\\ScrapyardEngine.exe is not version %s: build it again.' % a.version)
    files = {}
    for n in git('ls-files', '-z').split('\0'):
        if n and not LEAVE_OUT.match(n) and os.path.isfile(os.path.join(ROOT, n)): files[n] = open(os.path.join(ROOT, n), 'rb').read()
    bad = ['  %s: %s' % (n, w) for n, d in files.items() if (w := wrong(n, d))]
    if bad: raise SystemExit('Not packed. These must not go out:\n' + '\n'.join(bad))
    if not a.test:
        more = runtime_files(); bad = ['  %s: %s' % (n, w) for n, d in more.items() if (w := wrong(n[len('ps3recomp/'):], d))]
        if bad: raise SystemExit('Not packed. These must not go out:\n' + '\n'.join(bad))
        files.update(more); files.update(kit_files('scrapyard ' + a.version))
    files['build/ScrapyardEngine.exe'] = exe; out = os.path.join(a.out, a.version); os.makedirs(out, exist_ok=True)
    package = 'scrapyard-engine-%s.update' % a.version; p = os.path.join(out, package)       # a zip; named so that nobody takes it for the download
    with zipfile.ZipFile(p, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for n in sorted(files): z.writestr(zipfile.ZipInfo(n, (2026, 1, 1, 0, 0, 0)), files[n], zipfile.ZIP_DEFLATED)
    b = open(p, 'rb').read(); lines = ['scrapyard-update 1', 'version ' + a.version] + ['note ' + l for t in a.note for l in t.splitlines()]
    lines += ['package %s %s %d' % (package, sha(b), len(b))] + ['file %s %s' % (sha(files[n]), n) for n in sorted(files)]
    text = ('\n'.join(lines) + '\n').encode('utf-8'); sig = DSS.new(key, 'fips-186-3').sign(SHA256.new(text)).hex()
    open(os.path.join(out, 'update.txt'), 'wb').write(text); open(os.path.join(out, 'update.sig'), 'w').write(sig)
    # the installer: the launcher with the list and the package behind it
    with open(os.path.join(out, 'ScrapyardEngine-Setup.exe'), 'wb') as f: f.write(exe + text + b + b'SYEPACK1' + len(text).to_bytes(8, 'little') + len(b).to_bytes(8, 'little'))
    # the portable one: the same files as the installer puts down, under one folder
    with zipfile.ZipFile(os.path.join(out, 'ScrapyardEngine-%s-windows-x64.zip' % a.version), 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        def add(n, d):
            i = zipfile.ZipInfo('ScrapyardEngine/' + n, (2026, 1, 1, 0, 0, 0)); i.create_system = 3; i.external_attr = (0o100755 if n.endswith('.sh') else 0o100644) << 16      # so that Linux may start it
            z.writestr(i, d, zipfile.ZIP_DEFLATED)
        for n, t in PORTABLE.items(): t = t.replace('%s', a.version); add(n, (t if n.endswith('.sh') else t.replace('\n', '\r\n')).encode('ascii'))
        if 'recomplauncher.json' in files: add('recomplauncher.json', files['recomplauncher.json'])
        for n in sorted(files): add('engine/' + n, files[n])
        add('engine/release.txt', text)
    print('%s: %d files, %.1f MB' % (out, len(files), len(b) / 1e6))
if __name__ == '__main__': main()
