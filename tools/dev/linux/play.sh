#!/bin/bash
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
# The Windows build on a real Linux PC, through Proton's Wine, with our Vulkan renderer.   play.sh [NAME=value ...]     log: meta/linux/run.log (LOG=<file>)
# TM_RENDERER=directx: DirectX through vkd3d-proton instead. SECS=<n>: ends by itself. Tools (Wine, vkd3d-proton, DXVK): ~/scrapyard-tools, or TM_LINUX_TOOLS
cd "$(dirname "$0")/../../.."; G=$PWD; T=${TM_LINUX_TOOLS:-$HOME/scrapyard-tools}; mkdir -p meta/linux
for a in "$@"; do export "$a"; done
[ -e input/PS3_GAME/USRDIR ] || { [ -x "$T/mount.sh" ] && "$T/mount.sh"; [ -e input/PS3_GAME/USRDIR ] || { echo "no game files in input/PS3_GAME"; exit 1; }; }      # they may lie on a disc image: how to mount it is that script's business
ls /usr/lib/*/gstreamer-1.0/libgstlibav.so > /dev/null 2>&1 || echo "careful: without the package gstreamer1.0-libav the story stops at its first film"
export WINEPREFIX=${WINEPREFIX:-$T/prefix} WINEARCH=win64 WINEDEBUG=${WINEDEBUG:-err+all,fixme-all} PATH=$T/wine/bin:$PATH
d() { [ -z "${!1+x}" ] && export "$1=$2"; return 0; }        # a default, unless the caller has said something
if [ ! -f "$WINEPREFIX/ready" ]; then
  WINEDLLOVERRIDES="mscoree,mshtml=" wineboot -i > meta/linux/prefix.log 2>&1; wineserver -w
  S=$WINEPREFIX/drive_c/windows/system32; cp "$T"/vkd3d/x64/*.dll "$T"/dxvk/x64/*.dll "$S"/
  for n in d3d12 d3d12core d3d11 dxgi d3d10core; do wine reg add 'HKCU\Software\Wine\DllOverrides' /v $n /d native /f; done >> meta/linux/prefix.log 2>&1; wineserver -w; touch "$WINEPREFIX/ready"
fi
d WINEFSYNC 1; d TM_RENDERER vulkan; d PS3_VFS_ROOT "Z:$G/input"; d RSX_LIVE_DRAW 1; d GCM_SUBCH1_3D 1; d TM_LOADDONE 0; d TM_SKIP_INTRO 1; d PS3_VERBOSE 0; d GCM_SEMA_ACQUIRE 1
d TM_NO_MLAA 0; d TM_JQ_WORKERS 6; d TM_JQ_EXTRA 6; d SPU_FLOAT_RZ 1; d VKD3D_DEBUG warn; d VKD3D_SHADER_CACHE_PATH "Z:$G/meta/linux"; d DXVK_LOG_LEVEL warn; d DXVK_LOG_PATH none
LOG=${LOG:-$G/meta/linux/run.log}; [ -n "$SECS" ] && K="timeout -k 5 $SECS"
$K wine "${TM_EXE:-build/twistedmetal.exe}" "Z:$G/input/EBOOT.elf" > "$LOG" 2>&1; echo "ended with $?, log: $LOG"
