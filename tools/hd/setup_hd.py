# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""HD textures: the game's own textures drawn anew at 2 to 4 times their width, on this PC, out of the player's own files.

    python tools/hd/setup_hd.py [--only <regex>] [--no-download]

Gets the upscaler (Real-ESRGAN, BSD licence, its own release on GitHub, held against known check sums) into hd\\realesrgan and hd_make.exe
(built from hd_make.cpp, or the one in kit), and lets that do the work: hd\\pack, about 9 GB, used with TM_HD=1 (launcher: Graphics). It may be
ended at any moment and goes on where it was. --only: only the archives whose path matches, for a try ("levels.suburbs|cars.muscle").
What the launcher reads: "@step <n> 3 <name>", "@part <done> <of>", "@failed <why>". Nothing of the pack may be shared: it is made of the game's pictures.
"""
import argparse
import hashlib
import io
import os
import shutil
import subprocess
import sys
import urllib.request
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
from setup_game import first, visual_studio, PF

UPSCALER = 'https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-windows.zip'
UPSCALER_SUM = 'abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d'
PARTS = {'realesrgan-ncnn-vulkan.exe': '07e49f7cbb4ede01ae4dd4c399d3a7e5846e3d2085c3128eff881e55cb7b1a0c',
         'vcomp140.dll': '8f72ef2e483465444b2059fc6744d6cb22cd8d8a27f6fa56befd2a42dcd0f78b',
         'models/realesrgan-x4plus.bin': '713ee713b0353afaa27976f0563a64a5043bd70b9bd8936c2e26e25ebcdbcddf',
         'models/realesrgan-x4plus.param': '35330ececcea33b6c397a72548e788d5d53becee4734c50b7fada36e89f10a86'}
SOURCES = [os.path.join(HERE, n) for n in ('hd_make.cpp', 'game_pictures.h', 'redraw.h', 'blocks.h', 'hd_make.manifest')] + [os.path.join(ROOT, 'src', n) for n in ('disc_archive.h', 'tm_inflate.cpp')]


class Stop(Exception):
    pass


def texture_name(data):
    """the 64 bits the renderer names a texture by, out of the bytes of all its levels (hd_name in rsx_hd.h, name_of in game_pictures.h)"""
    n = len(data)
    parts = [(0, n)] if n <= 2 << 20 else [((k << 10) + k * 200 % 960, 64) for k in range(n >> 10)] + [(n - 64, 64)]
    name = 1469598103934665603
    for at, size in parts:
        steps = [int.from_bytes(data[i:i + 8], 'little') for i in range(at, at + size // 8 * 8, 8)] + list(data[at + size // 8 * 8:at + size])
        for s in steps:
            name = (name ^ s) * 1099511628211 & 0xFFFFFFFFFFFFFFFF
    return name


def checksum(path):
    try:
        with open(path, 'rb') as f:
            return hashlib.file_digest(f, 'sha256').hexdigest() if hasattr(hashlib, 'file_digest') else hashlib.sha256(f.read()).hexdigest()
    except OSError:
        return ''


def upscaler(at, download):
    """its program in the folder `at`; fetched if a part of it is missing or not what was published"""
    where = {n: os.path.join(at, *n.split('/')) for n in PARTS}
    if any(checksum(where[n]) != s for n, s in PARTS.items()):
        if not download:
            raise Stop('Real-ESRGAN is not in %s, or not as it was published, and downloads are off.' % at)
        print('getting Real-ESRGAN (43 MB, from its page on GitHub)', flush=True)
        try:
            with urllib.request.urlopen(UPSCALER, timeout=60) as r:
                data = r.read()
        except OSError as e:
            raise Stop('The upscaler could not be downloaded. Look at the internet connection and start this again. (%s)' % getattr(e, 'reason', e))
        if hashlib.sha256(data).hexdigest() != UPSCALER_SUM:
            raise Stop('The download is not the expected file. Nothing of it was used. Start this again.')
        with zipfile.ZipFile(io.BytesIO(data)) as z:
            for name, path in where.items():
                os.makedirs(os.path.dirname(path), exist_ok=True)
                with open(path, 'wb') as f:
                    f.write(z.read(name))
        gone = [n for n, s in PARTS.items() if checksum(where[n]) != s]
        if gone:
            raise Stop('%s was changed after it was unpacked. A virus scanner may have taken it.' % gone[0])
    return where['realesrgan-ncnn-vulkan.exe']


def ensure_tool(at):
    """hd_make.exe: as new as its sources in the folder `at`, or the one that came with the download"""
    exe, ready = os.path.join(at, 'hd_make.exe'), os.path.join(ROOT, 'kit', 'hd_make.exe')
    if os.path.exists(exe) and all(os.path.getmtime(exe) >= os.path.getmtime(s) for s in SOURCES if os.path.exists(s)):
        return exe
    os.makedirs(at, exist_ok=True)
    if os.path.exists(ready):
        shutil.copyfile(ready, exe)
        return exe
    vs, clang = visual_studio(), first(PF + r'\LLVM\bin\clang-cl.exe')
    if not vs or not clang:
        raise Stop('Visual Studio Build Tools and LLVM are needed. See the Game files page.')
    print('building the texture tool', flush=True)
    bat = os.path.join(at, 'hd_make.bat')
    with open(bat, 'w', encoding='utf-8') as f:
        f.write('@chcp 65001 >nul\n@call "%s\\Common7\\Tools\\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul\n' % vs)
        f.write('@"%s" /nologo /O2 /EHsc /MT /std:c++20 /W3 -mavx2 -mfma /fp:fast /D_CRT_SECURE_NO_WARNINGS /D_SILENCE_CXX20_U8PATH_DEPRECATION_WARNING "%s" "%s" "/Fo%s\\\\" "/Fe%s" /link /Brepro /MANIFEST:EMBED "/MANIFESTINPUT:%s"\n'
                % (clang, SOURCES[0], SOURCES[6], at, exe, SOURCES[4]))
    if os.path.exists(exe):
        os.remove(exe)
    r = subprocess.run(['cmd', '/d', '/c', bat], stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding='utf-8', errors='replace')
    if not os.path.exists(exe):
        print((r.stdout + r.stderr)[-3000:], flush=True)
        raise Stop('The texture tool could not be built. Details are above.')
    return exe


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--no-download', action='store_true', help='use hd\\realesrgan as it is')
    ap.add_argument('--home', default=ROOT, help='where input and hd are')
    ap.add_argument('--only', default='', help='a regex: only these archives')
    ap.add_argument('--card', type=int, default=0, help='MB of the graphics card; with less than 7000 nothing gets four times as wide')
    ap.add_argument('--taste', default='', help='other numbers for the recipe (redraw.h), for trials')
    a = ap.parse_args()
    hd = os.path.join(os.path.abspath(a.home), 'hd')
    try:
        print('@step 1 3 getting ready', flush=True)
        at = upscaler(os.path.join(hd, 'realesrgan'), not a.no_download)
        tool = ensure_tool(os.path.join(hd, 'tool'))
        ask = [tool, 'make', '--game', os.path.join(os.path.abspath(a.home), 'input', 'PS3_GAME', 'USRDIR'), '--hd', hd, '--upscaler', at, '--card', str(a.card)]
        for n in ('only', 'taste'):
            if getattr(a, n):
                ask += ['--' + n, getattr(a, n)]
        return subprocess.run(ask, stdin=subprocess.DEVNULL).returncode
    except Stop as e:
        print('@failed %s' % e, flush=True)
    except OSError as e:
        print('@failed A file could not be written or read (%s). A virus scanner may be in the way. Start this again: it goes on from there.' % e, flush=True)
    except KeyboardInterrupt:
        return 2
    return 1


if __name__ == '__main__':
    sys.exit(main())
