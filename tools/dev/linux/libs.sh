#!/bin/bash
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
# Once, on Linux: libraries the Windows build needs, compiled here from their makers' sources with tools/dev/linux/windows.cmake.   libs.sh [profile]
#   sdk/vulkan: Vulkan's headers, glslang and SPIRV-Tools of the SDK that tools/get_vulkan.py takes (its installer does not run in Wine)
#   <winsdk>/profile: LLVM's profile library for Windows, for TM_PGO=GEN (Ubuntu's clang has Linux' only); "profile": this one alone
set -e; cd "$(dirname "$0")/../../.."; R=$PWD; T=${TM_LINUX_TOOLS:-$HOME/scrapyard-tools}; W=${TM_WINSDK:-$T/winsdk}; TC=$R/tools/dev/linux/windows.cmake; TAG=vulkan-sdk-1.4.370.0; D=$(mktemp -d "$T/libs.XXXX"); cd "$D"
V=$(clang --version | grep -oE '[0-9]+\.[0-9]+\.[0-9]+' | head -1); [ -f "$T/dl/crt.tar.xz" ] && cp "$T/dl/crt.tar.xz" . || curl -sfL -o crt.tar.xz https://github.com/llvm/llvm-project/releases/download/llvmorg-$V/compiler-rt-$V.src.tar.xz
mkdir crt && tar -xf crt.tar.xz -C crt --strip-components=1; cd crt/lib/profile; I=""; for i in crt/include sdk/include/ucrt sdk/include/um sdk/include/shared; do I="$I /imsvc$W/$i"; done
for f in *.c *.cpp; do case $f in *Linux*|*Darwin*|*Other*|*Fuchsia*|*AIX*|*GPU*|*ROCm*) ;; *) clang-cl --target=x86_64-pc-windows-msvc /nologo /c /O2 /MT /GS- /Zl -w $I -I. -I../../include $f /Fo$f.obj ;; esac; done      # an error stops here (set -e)
mkdir -p "$W/profile"; for n in clang_rt.profile-x86_64.lib clang_rt.profile.lib; do llvm-lib /nologo /out:"$W/profile/$n" *.obj; done; cd "$D"      # clang asks for either name
[ "$1" = profile ] && { rm -rf "$D"; ls -la "$W/profile"; exit; }
c() { git -c advice.detachedHead=false clone -q --depth 1 -b $TAG https://github.com/KhronosGroup/$1 $2; }
c glslang glslang & c SPIRV-Tools st & c SPIRV-Headers sh & c Vulkan-Headers vh & wait
mv st glslang/External/spirv-tools; mv sh glslang/External/spirv-tools/external/spirv-headers
cmake -S glslang -B b -G Ninja -DCMAKE_TOOLCHAIN_FILE=$TC -DCMAKE_POLICY_DEFAULT_CMP0091=NEW -DCMAKE_BUILD_TYPE=Release -DENABLE_OPT=ON -DENABLE_HLSL=ON -DGLSLANG_TESTS=OFF -DENABLE_GLSLANG_BINARIES=OFF -DSPIRV_SKIP_EXECUTABLES=ON -DSPIRV_SKIP_TESTS=ON -DSPIRV_WERROR=OFF -DCMAKE_INSTALL_PREFIX="$D/out" > cmake.log
cmake --build b > build.log 2>&1 || { grep -E "error" build.log | head; exit 1; }; cmake --install b > /dev/null
N=$R/sdk/vulkan; rm -rf "$N"; mkdir -p "$N/Lib" "$N/Licenses"; cp -r out/include "$N/Include"; cp -r vh/include/vulkan vh/include/vk_video "$N/Include/"; cp out/lib/*.lib "$N/Lib/"
cp glslang/LICENSE.txt "$N/Licenses/glslang.txt"; cp glslang/External/spirv-tools/LICENSE "$N/Licenses/SPIRV-Tools.txt"; echo "$TAG, made from source by tools/dev/linux/libs.sh" > "$N/version.txt"; cd "$R"; rm -rf "$D"; ls -la "$N/Lib/glslang.lib" "$W/profile"
