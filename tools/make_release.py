#!/usr/bin/env python3
"""Makes the files of a release: three for the launcher's updates (launcher/update.cpp) and the installer. It uploads nothing.

    python tools/make_release.py --new-key                      once: the key the releases are signed with
    python tools/make_release.py 0.2.0 --note "What is new"     dist\\0.2.0\\update.txt, update.sig, the package and
                                                                ScrapyardEngine-Setup.exe, the one file a new player needs,
                                                                or ScrapyardEngine-Portable.zip, the same to unpack and start

Before the first release: put the line --new-key prints, and the address, into launcher/version.h. Every release: the new
version in launcher/version.h, commit, build the launcher (tools\\dev\\build_launcher.bat), this, then upload all five files
to one release on GitHub (not a pre-release: the launcher asks for the latest one). The private key stays in %USERPROFILE%\\.scrapyard\\update_key.pem: keep a copy in a safe place and
never share it. Without it no launcher out there accepts another update.

Only files git knows are packed, plus the launcher's exe. It stops when something looks like a part of the game or names a person."""
import argparse, hashlib, os, re, subprocess, sys, zipfile
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
KEY = os.path.join(os.path.expanduser('~'), '.scrapyard', 'update_key.pem')
LEAVE_OUT = re.compile(r'^(CLAUDE\.md|\.claude/|\.github/|\.vscode/|launcher/tests/|server/|docs/online\.md$)')
GAME_ENDS = ('.elf', '.self', '.sprx', '.bin', '.iso', '.psarc', '.rtt', '.dram', '.vram', '.ngp', '.hkx', '.edat', '.rap', '.trp', '.pkg', '.ltn', '.gfx', '.pam', '.dds', '.pem')
GAME_FOLDERS = ('input/', 'gamedata/', 'meta/', 'scratch/', 'hd/', 'sdk/', 'src/recomp/', 'src/spu_gen/', 'build/')
PORTABLE = {     # beside the folder engine in the portable zip
    'Start Scrapyard Engine.cmd': '@echo off\nstart "" "%~dp0engine\\build\\ScrapyardEngine.exe"\n',
    'READ ME FIRST.txt': """Scrapyard Engine %s, portable. Windows 10 or 11, 64-bit.

1. Unpack the whole zip into a folder with a short path in English letters, outside OneDrive,
   for example D:\\ScrapyardEngine. The drive needs 20 GB of free space.
2. Start "Start Scrapyard Engine.cmd".
3. Open the page Game files, choose your own copy of the game and press Start.

BRING YOUR OWN GAME: no game files are in here. You need the UK release (BCES01400) and its decrypted EBOOT.elf.
Everything stays in this folder: the game, your saves and your settings. The programs that build the game (the page
Game files installs them) and the launcher's web view cache are kept by Windows in their usual places.
The licences are in engine\\LICENSE, engine\\LICENSE-SCRAPYARD.md and engine\\docs\\licenses.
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
def wrong(name, data):
    """Why a file must not go out, or None."""
    low = name.lower()
    if low.endswith(GAME_ENDS) or low.startswith(GAME_FOLDERS): return 'a place or kind of file of the game'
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
    files['build/ScrapyardEngine.exe'] = exe; out = os.path.join(a.out, a.version); os.makedirs(out, exist_ok=True)
    package = 'scrapyard-engine-%s.zip' % a.version; p = os.path.join(out, package)
    with zipfile.ZipFile(p, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for n in sorted(files): z.writestr(zipfile.ZipInfo(n, (2026, 1, 1, 0, 0, 0)), files[n], zipfile.ZIP_DEFLATED)
    b = open(p, 'rb').read(); lines = ['scrapyard-update 1', 'version ' + a.version] + ['note ' + l for t in a.note for l in t.splitlines()]
    lines += ['package %s %s %d' % (package, sha(b), len(b))] + ['file %s %s' % (sha(files[n]), n) for n in sorted(files)]
    text = ('\n'.join(lines) + '\n').encode('utf-8'); sig = DSS.new(key, 'fips-186-3').sign(SHA256.new(text)).hex()
    open(os.path.join(out, 'update.txt'), 'wb').write(text); open(os.path.join(out, 'update.sig'), 'w').write(sig)
    # the installer: the launcher with the list and the package behind it
    with open(os.path.join(out, 'ScrapyardEngine-Setup.exe'), 'wb') as f: f.write(exe + text + b + b'SYEPACK1' + len(text).to_bytes(8, 'little') + len(b).to_bytes(8, 'little'))
    # the portable one: the same files as the installer puts down, under one folder
    with zipfile.ZipFile(os.path.join(out, 'ScrapyardEngine-Portable.zip'), 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        def add(n, d): z.writestr(zipfile.ZipInfo('ScrapyardEngine/' + n, (2026, 1, 1, 0, 0, 0)), d, zipfile.ZIP_DEFLATED)
        for n, t in PORTABLE.items(): add(n, (t.replace('%s', a.version)).replace('\n', '\r\n').encode('ascii'))
        for n in sorted(files): add('engine/' + n, files[n])
        add('engine/release.txt', text)
    print('%s: %d files, %.1f MB' % (out, len(files), len(b) / 1e6))
if __name__ == '__main__': main()
