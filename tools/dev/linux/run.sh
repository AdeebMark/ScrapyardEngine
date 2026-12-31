# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
# As player: the Windows build through Proton's Wine.   run.sh <seconds> <tag> [NAME=value ...]     log and picture: meta/linux/<tag>.*
SECS=$1; TAG=$2; shift 2; for a in "$@"; do export "$a"; done
G=$(cd "$(dirname "$0")/../../.." && pwd); R=~/run; L=$G/meta/linux; mkdir -p "$L" $R/game$ID/build $R/save
export WINEPREFIX=$R/prefix$ID WINEARCH=win64 WINEDEBUG=${WINEDEBUG:-err+all,fixme-all} PATH=$R/wine/bin:$PATH XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-/mnt/wslg/runtime-dir}
# the exe and its DLLs lie in Linux' own file system, the game's files are read where they are
cp -u "$G"/build/twistedmetal.exe "$G"/build/SDL3.dll $R/game$ID/build/
for d in input data; do ln -sfn "$G/$d" $R/game$ID/$d; done; mkdir -p $R/game$ID/meta
[ -d $R/save/dev_hdd0 ] || cp -r "$G/gamedata/dev_hdd0" $R/save/
[ -n "$ID" ] && [ ! -d $WINEPREFIX ] && cp -a $R/prefix $WINEPREFIX      # ID=<x>: a second one beside the first
if [ ! -f $WINEPREFIX/ready ]; then
  WINEDLLOVERRIDES="mscoree,mshtml=" timeout 200 wineboot -i > $L/prefix$ID.log 2>&1; wineserver -w
  S=$WINEPREFIX/drive_c/windows/system32; cp $R/vkd3d/x64/*.dll $S/; cp $R/dxvk/x64/*.dll $S/
  for n in d3d12 d3d12core d3d11 dxgi d3d10core; do wine reg add 'HKCU\Software\Wine\DllOverrides' /v $n /d native /f; done > /dev/null 2>&1; wineserver -w; touch $WINEPREFIX/ready
fi
if [ -n "$MSHLSL" ]; then cp /mnt/c/Windows/System32/D3DCompiler_47.dll $R/game$ID/build/d3dcompiler_47.dll; export WINEDLLOVERRIDES="d3dcompiler_47=n"; else rm -f $R/game$ID/build/d3dcompiler_47.dll; fi      # Microsoft's compiler: only to find faults, never to pass on
cd $R/game$ID; export PS3_VFS_ROOT="Z:$HOME/run/game$ID/input" PS3_GAMEDATA_ROOT="Z:$HOME/run/save" RSX_LIVE_DRAW=1 GCM_SUBCH1_3D=1 TM_LOADDONE=0 TM_SKIP_INTRO=1 PS3_VERBOSE=0 GCM_SEMA_ACQUIRE=1 TM_NO_MLAA=0 \
  TM_JQ_WORKERS=6 TM_JQ_EXTRA=6 SPU_FLOAT_RZ=1 PS3_BORDERLESS=0 VKD3D_DEBUG=warn DXVK_LOG_LEVEL=info DXVK_LOG_PATH=none TM_REPLAY=0 TM_RECORDS=0 "$@"
timeout -k 5 $SECS wine build/twistedmetal.exe "Z:$HOME/run/game$ID/input/EBOOT.elf" > "$L"/$TAG.log 2>&1 & P=$!
sleep $((SECS - 6)); W=$(xwininfo -root -tree 2>/dev/null | grep -iE "twisted metal" | head -1); echo "$W"; import -window $(echo $W | cut -d" " -f1) "$L"/$TAG.png 2>&1 | head -2; ps -C twistedmetal.exe -o pid,pcpu,rss,etime | tail -2
wait $P; echo "exit $?"; wineserver -k; ls -la "$L"/$TAG.*
