#!/usr/bin/env python3
"""SDL 3 for the controllers: the makers' own release from GitHub into sdk\\sdl3 (include, bin\\SDL3.dll, LICENSE.txt), and
the DLL beside the game in build\\.      python tools/get_sdl3.py
One fixed release, checked against its SHA-256. zlib licence. Without it only Xbox controllers and the keyboard work."""
import hashlib, io, os, shutil, sys, urllib.request, zipfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..')); HERE = os.path.join(ROOT, 'sdk', 'sdl3')
VERSION = '3.4.22'
URL = 'https://github.com/libsdl-org/SDL/releases/download/release-%s/SDL3-devel-%s-VC.zip' % (VERSION, VERSION)
SHA256 = '8e2abf2c6a0d91593b1cc9af6da5368f916da7fc8defae1bb1921247ba30954b'

def main():
    mark = os.path.join(HERE, 'version.txt'); dll = os.path.join(HERE, 'bin', 'SDL3.dll')
    if not (os.path.exists(dll) and os.path.exists(mark) and open(mark).read() == SHA256):
        try:
            with urllib.request.urlopen(URL, timeout=60) as r: data = r.read()
        except OSError as e: print('@failed No answer from GitHub: %s' % e); return 1
        if hashlib.sha256(data).hexdigest() != SHA256: print('@failed SDL 3 is not the file expected.'); return 1
        top = 'SDL3-%s/' % VERSION; z = zipfile.ZipFile(io.BytesIO(data))
        for n in z.namelist():
            to = n[len(top):]
            if to == 'lib/x64/SDL3.dll': to = 'bin/SDL3.dll'
            elif not (to == 'LICENSE.txt' or (to.startswith('include/SDL3/') and to.endswith('.h'))): continue
            path = os.path.join(HERE, *to.split('/')); os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, 'wb') as f: f.write(z.read(n))
        with open(mark, 'w') as f: f.write(SHA256)
    os.makedirs(os.path.join(ROOT, 'build'), exist_ok=True); beside = os.path.join(ROOT, 'build', 'SDL3.dll')
    if not (os.path.exists(beside) and open(beside, 'rb').read() == open(dll, 'rb').read()): shutil.copyfile(dll, beside)
    print('SDL %s is in %s' % (VERSION, HERE)); return 0
if __name__ == '__main__': sys.exit(main())
