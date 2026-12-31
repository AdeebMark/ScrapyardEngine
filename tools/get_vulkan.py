#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""What the Vulkan renderer (src/vk12) is built with: Vulkan's headers, glslang and SPIRV-Tools, out of LunarG's own Vulkan SDK, into
sdk\\vulkan (Include, Lib, Licenses).      python tools/get_vulkan.py [folder of an unpacked SDK]
One fixed release, checked against its SHA-256; it is only unpacked, nothing is installed. 280 MB to fetch, 130 MB stay. Without it the game is built with DirectX only."""
import hashlib, os, shutil, subprocess, sys, tempfile, urllib.request

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..')); HERE = os.path.join(ROOT, 'sdk', 'vulkan')
VERSION = '1.4.370.0'
URL = 'https://sdk.lunarg.com/sdk/download/%s/windows/vulkansdk-windows-X64-%s.exe' % (VERSION, VERSION)
SHA256 = '05b984f7279c82b5e4cee9db326ade1f759230fa07a37f5f1f486f158f3a4102'
KEEP = ['Include/vulkan', 'Include/vk_video', 'Include/glslang', 'Include/spirv-tools', 'Licenses'] + ['Lib/%s.lib' % n for n in ('glslang', 'glslang-default-resource-limits', 'SPIRV-Tools', 'SPIRV-Tools-opt')]

def take(sdk):
    new = HERE + '.new'; shutil.rmtree(new, ignore_errors=True)
    for k in KEEP:
        a, b = os.path.join(sdk, *k.split('/')), os.path.join(new, *k.split('/')); os.makedirs(os.path.dirname(b), exist_ok=True)
        shutil.copytree(a, b) if os.path.isdir(a) else shutil.copyfile(a, b)
    with open(os.path.join(new, 'version.txt'), 'w') as f: f.write(SHA256)
    shutil.rmtree(HERE, ignore_errors=True); os.rename(new, HERE)

def main():
    mark = os.path.join(HERE, 'version.txt')
    if not (os.path.exists(mark) and open(mark).read() == SHA256):
        if len(sys.argv) > 1: take(sys.argv[1])
        else:
            with tempfile.TemporaryDirectory(prefix='sye_vulkan_') as tmp:
                exe = os.path.join(tmp, 'sdk.exe'); h = hashlib.sha256()
                try:
                    with urllib.request.urlopen(urllib.request.Request(URL, headers={'User-Agent': 'sdk-download/1.0'}), timeout=60) as r, open(exe, 'wb') as f:
                        while b := r.read(1 << 20): h.update(b); f.write(b)
                except OSError as e: print('@failed No answer from LunarG: %s' % e); return 1
                if h.hexdigest() != SHA256: print('@failed The Vulkan SDK is not the file expected.'); return 1
                to = os.path.join(tmp, 'sdk'); subprocess.run([exe, '--root', to, '--accept-licenses', '--default-answer', '--confirm-command', 'install', 'copy_only=1'], check=True, stdout=subprocess.DEVNULL)
                take(to)
    print('Vulkan %s is in %s' % (VERSION, HERE)); return 0
if __name__ == '__main__': sys.exit(main())
