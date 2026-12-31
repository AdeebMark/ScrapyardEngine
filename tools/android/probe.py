#!/usr/bin/env python3
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
"""What a phone brings for this game (tools/android/probe.cpp).      python tools/android/probe.py [--pc]
Builds it with Android's NDK, puts it on the phone joined by adb (one phone, no app, taken away again) and prints what it says. --pc: the same work on this PC."""
import glob, os, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__)); OUT = os.path.join(HERE, '..', '..', 'build', 'android'); SRC = os.path.join(HERE, 'probe.cpp')
SDK = os.environ.get('ANDROID_HOME') or os.path.join(os.environ['LOCALAPPDATA'], 'Android', 'Sdk'); ADB = os.path.join(SDK, 'platform-tools', 'adb.exe')
def build():
    ndk = [d for d in glob.glob(os.path.join(SDK, 'ndk', '*')) if os.path.exists(os.path.join(d, 'toolchains'))]
    if not ndk: sys.exit('No NDK in ' + SDK)
    ndk = max(ndk, key=lambda d: [int(x) for x in os.path.basename(d).split('.')]); out = os.path.join(OUT, 'probe')
    subprocess.run([os.path.join(ndk, 'toolchains', 'llvm', 'prebuilt', 'windows-x86_64', 'bin', 'clang++.exe'), '--target=aarch64-linux-android33', '-std=c++20', '-O2', '-march=armv8.2-a+fp16', '-static-libstdc++', '-pie', SRC, '-ldl', '-o', out], check=True); return out
def main():
    os.makedirs(OUT, exist_ok=True)
    if '--pc' in sys.argv:
        out = os.path.join(OUT, 'probe_pc.exe'); subprocess.run([r'C:\Program Files\LLVM\bin\clang++.exe', '-std=c++20', '-O2', '-mavx2', '-mfma', '-mmovbe', '-D_CRT_SECURE_NO_WARNINGS', SRC, '-o', out], check=True); return subprocess.run([out]).returncode
    exe = build()
    if '--build' in sys.argv: return 0
    subprocess.run([ADB, 'push', exe, '/data/local/tmp/sye_probe'], check=True, stdout=subprocess.DEVNULL)
    r = subprocess.run([ADB, 'shell', 'chmod 755 /data/local/tmp/sye_probe; /data/local/tmp/sye_probe; rm /data/local/tmp/sye_probe']); return r.returncode
if __name__ == '__main__': sys.exit(main())
