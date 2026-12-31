#!/bin/bash
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
# build/ScrapyardEngine.exe, the launcher, made on Linux: for tests under Wine only. Releases are linked by Microsoft's linker (why: tools/dev/build_launcher.bat, which this follows).
set -e; cd "$(dirname "$0")/../../.."; K=${TM_WINSDK:-${TM_LINUX_TOOLS:-$HOME/scrapyard-tools}/winsdk}; B=tools/dev/build_launcher.bat
V=$(grep -oP '^set V=\K[0-9.]+' $B); H=$(grep -oP '^set H=\K[0-9a-f]+' $B); W=build/webview2/$V; mkdir -p "$W" build/launcher
if [ ! -f "$W/build/native/include/WebView2.h" ]; then
  curl -sSfL -o "$W/sdk.zip" "https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/$V"; echo "$H  $W/sdk.zip" | sha256sum -c --quiet
  7z x -y "-o$W" "$W/sdk.zip" build/native/include build/native/x64 LICENSE.txt > /dev/null; rm "$W/sdk.zip"
fi
R=(/I launcher /I "$K/crt/include"); C=("/imsvc$W/build/native/include" "/imsvc$K/crt/include"); L=()
for i in ucrt um shared winrt; do [ -d "$K/sdk/include/$i" ] && R+=(/I "$K/sdk/include/$i") && C+=("/imsvc$K/sdk/include/$i"); done
for i in crt/lib/x86_64 sdk/lib/um/x86_64 sdk/lib/ucrt/x86_64; do L+=("/libpath:$K/$i"); done
llvm-rc /nologo "${R[@]}" /fo build/launcher/launcher.res launcher/launcher.rc 2> /dev/null
clang-cl --target=x86_64-pc-windows-msvc /nologo -fuse-ld=lld /std:c++20 /EHsc /O2 /MT /W0 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS "${C[@]}" /Fobuild/launcher/ \
  launcher/{main,backend,update,account,map_plan,car_picture,poster,profiles,bench}.cpp src/arena_map.cpp src/tm_inflate.cpp build/launcher/launcher.res /Febuild/ScrapyardEngine.exe \
  /link /SUBSYSTEM:WINDOWS "${L[@]}" "$W/build/native/x64/WebView2LoaderStatic.lib" {user32,gdi32,ole32,shell32,shlwapi,advapi32,bcrypt,dwmapi,version,winhttp,crypt32}.lib
echo "built build/ScrapyardEngine.exe"
