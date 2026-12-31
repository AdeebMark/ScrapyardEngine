#!/bin/bash
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
# A download of Scrapyard Engine on Linux (experimental). The first time it gets Wine and what goes with it from their makers, then it opens the launcher.
#   start.sh                 the launcher            start.sh --play          the game at once
#   start.sh --prepare --game=/path/to/the.iso [--rpcs3]    makes the game from your copy without the launcher's window
#   start.sh --check         only says what is missing          start.sh --remove     takes Wine and all it got away again (not the game, not your saves)
# The game's own switches (docs/settings.md) may stand before it:   TM_RENDERER=directx ./start.sh --play
# Nothing is installed in your system, and it does not want to be root. SCRAPYARD_LINUX=<folder>: where Wine goes (else: linux/ beside engine/, or ~/.local/share/scrapyard-engine)
set -u; E=$(cd "$(dirname "$(readlink -f "$0")")/../.." && pwd) || exit 1; EXE=$E/build/ScrapyardEngine.exe
say() { printf '%s\n' "$@"; }; stop() { say "" "$@" >&2; [ -t 0 ] && [ -z "${SCRAPYARD_NO_WAIT:-}" ] && read -rp "Press Enter to close. "; exit 1; }
[ "$(id -u)" = 0 ] && stop "Please start this as your own user, not as root."
[ "$(uname -m)" = x86_64 ] || stop "This needs a 64-bit Intel or AMD processor."
grep -qw avx2 /proc/cpuinfo || stop "This processor has no AVX2, which the game needs."
[ -f "$EXE" ] || stop "build/ScrapyardEngine.exe is not there. Unpack the whole download first."

# the folder: Wine wants links, which a Windows drive or a USB stick does not have
place() { mkdir -p "$1" 2>/dev/null && ln -sfn x "$1/.link" 2>/dev/null && rm -f "$1/.link" && [ -O "$1" ]; }
L=${SCRAPYARD_LINUX:-$(dirname "$E")/linux}; place "$L" || { L=${XDG_DATA_HOME:-$HOME/.local/share}/scrapyard-engine; place "$L" || stop "No folder for Wine: $L cannot be written."; }
if [ "${1:-}" = --remove ]; then for d in wine vkd3d dxvk prefix fetched; do rm -rf "${L:?}/$d"; done; rmdir "$L" 2>/dev/null; say "Removed: Wine and what goes with it, in $L"; exit 0; fi

# ---- what the system itself must have ----
missing=(); for c in curl tar xz sha256sum zstd; do command -v $c > /dev/null || missing+=($c); done
lib() { ldconfig -p 2>/dev/null | grep -q "$1.*x86-64" || /sbin/ldconfig -p 2>/dev/null | grep -q "$1.*x86-64"; }
lib libvulkan.so.1 || missing+=(vulkan)
films=; for d in /usr/lib/x86_64-linux-gnu /usr/lib64 /usr/lib; do [ -e $d/gstreamer-1.0/libgstlibav.so ] && films=1; done; [ -n "$films" ] || missing+=(films)
if [ ${#missing[@]} -gt 0 ]; then
  . /etc/os-release 2>/dev/null; m=" ${missing[*]} "; names=
  case " ${ID:-} ${ID_LIKE:-} " in
    *debian*|*ubuntu*) how="sudo apt install"; v="libvulkan1 mesa-vulkan-drivers"; f="gstreamer1.0-libav gstreamer1.0-plugins-good gstreamer1.0-plugins-bad"; x=xz-utils;;
    *fedora*|*rhel*) how="sudo dnf install"; v="vulkan-loader mesa-vulkan-drivers"; f="gstreamer1-plugin-libav gstreamer1-plugins-good gstreamer1-plugins-bad-free"; x=xz;;
    *arch*) how="sudo pacman -S --needed"; v="vulkan-icd-loader"; f="gst-libav gst-plugins-good gst-plugins-bad"; x=xz;;
    *suse*) how="sudo zypper install"; v="libvulkan1"; f="gstreamer-plugins-libav gstreamer-plugins-good gstreamer-plugins-bad"; x=xz;;
    *) how="Install with your system's package manager:"; v="the Vulkan loader and your card's Vulkan driver"; f="GStreamer's libav, good and bad plugins"; x=xz;;
  esac
  for c in curl tar zstd; do [[ $m == *" $c "* ]] && names+=" $c"; done; [[ $m == *" sha256sum "* ]] && names+=" coreutils"; [[ $m == *" xz "* ]] && names+=" $x"; [[ $m == *" vulkan "* ]] && names+=" $v"; [[ $m == *" films "* ]] && names+=" $f"
  say "Missing on this system: ${missing[*]}" "" "    $how$names" ""
  if [ "${missing[*]}" = films ]; then say "The game runs without it, but the story stops at its first film."; else stop "Please install that and start again."; fi
fi

# ---- Wine and its helpers: one fixed release each, checked by its sum ----
WINE="wine-proton-11.0-3-amd64-wow64.tar.xz https://github.com/Kron4ek/Wine-Builds/releases/download/proton-11.0-3/wine-proton-11.0-3-amd64-wow64.tar.xz 152cfcbc7b5e97ab40bfb648aecb8f874fd4a17246b6491c77fe8295374c9718"
VKD3D="vkd3d-proton-3.2.tar.zst https://github.com/HansKristian-Work/vkd3d-proton/releases/download/v3.2/vkd3d-proton-3.2.tar.zst 48c7bec7ce0846d045d97998a66a9d1a34bc7643ef6dae75a3cb81e810d08d9b"
DXVK="dxvk-3.2.1.tar.gz https://github.com/doitsujin/dxvk/releases/download/v3.2.1/dxvk-3.2.1.tar.gz 18798917339c189a6b310f7f72a52fb85bbffc3b2c947b7934b5d271e522405c"
WEBVIEW=https://go.microsoft.com/fwlink/?linkid=2124701      # Microsoft's own installer of the WebView2 runtime (the launcher's window); it is a new one every few weeks, so there is no sum
get() {     # get <folder> <file> <address> <sum>
  [ "$(cat "$L/$1/.sum" 2>/dev/null)" = "$4" ] && return; say "Getting $1 ..."; mkdir -p "$L/fetched"; local f=$L/fetched/$2 t=$L/$1.new
  curl -fL --retry 3 --progress-bar -o "$f" "$3" || stop "The download of $1 did not work: $3"
  echo "$4  $f" | sha256sum -c --quiet - > /dev/null 2>&1 || { rm -f "$f"; stop "The download of $1 is not the file expected. Please try again."; }
  rm -rf "$t"; mkdir "$t"; tar -xf "$f" -C "$t" --strip-components=1 || stop "$2 could not be unpacked."
  echo "$4" > "$t/.sum"; rm -rf "${L:?}/$1"; mv "$t" "$L/$1"; rm -f "$f"
}
if [ "${1:-}" = --check ]; then [ -f "$L/wine/.sum" ] && say "Wine is in $L" || say "Wine will be put into $L (about 2.7 GB with all that goes with it)"; [ ${#missing[@]} = 0 ] && say "Nothing is missing on this system."; rmdir "$L" 2>/dev/null; exit 0; fi
[ -f "$L/prefix/.ready" ] || { [ "$(df --output=avail -m "$L" | tail -1)" -gt 5000 ] || stop "Not enough room in $L: Wine and what goes with it need 5 GB for a while, 2.7 GB in the end."; }
get wine $WINE; get vkd3d $VKD3D; get dxvk $DXVK
bad=$(for f in winex11 winevulkan win32u; do ldd "$L/wine/lib/wine/x86_64-unix/$f.so" 2>/dev/null; done | awk '/not found/ && $1 !~ /^(ntdll|win32u|winevulkan)\.so$/ {print $1}' | sort -u | tr '\n' ' '); [ -n "$bad" ] && say "Careful, Wine misses these libraries of your system: $bad"

export WINEPREFIX=$L/prefix WINEARCH=win64 WINEDEBUG=${WINEDEBUG:-fixme-all} WINEFSYNC=${WINEFSYNC:-1} PATH=$L/wine/bin:$PATH DXVK_LOG_LEVEL=${DXVK_LOG_LEVEL:-none} VKD3D_DEBUG=${VKD3D_DEBUG:-none} VKD3D_SHADER_CACHE_PATH="Z:$L"
unset WINELOADER WINESERVER WINEDLLPATH WINEDLLOVERRIDES
if [ "$(cat "$L/prefix/.ready" 2>/dev/null)" != 1 ]; then
  say "Preparing Wine ..."; mkdir -p "$L/prefix"; LOG=$L/prefix/setup.log; WINEDLLOVERRIDES="mscoree,mshtml=" wineboot -i > "$LOG" 2>&1 || stop "Wine could not be prepared, see $LOG"; wineserver -w
  cp "$L"/vkd3d/x64/*.dll "$L"/dxvk/x64/*.dll "$WINEPREFIX/drive_c/windows/system32/" || stop "Wine's folder is not complete, see $LOG"
  for n in d3d12 d3d12core d3d11 dxgi d3d10core; do wine reg add 'HKCU\Software\Wine\DllOverrides' /v $n /d native /f; done >> "$LOG" 2>&1; wineserver -w; echo 1 > "$L/prefix/.ready"
fi
case " $* " in *" --prepare "*|*" --play "*) window=;; *) window=1;; esac
if [ -n "$window" ] && ! compgen -G "$WINEPREFIX/drive_c/Program Files (x86)/Microsoft/EdgeWebView/Application/*/msedgewebview2.exe" > /dev/null; then
  say "Getting Microsoft's WebView2 runtime (the launcher's window, about 200 MB) ..."; mkdir -p "$L/fetched"; f=$L/fetched/webview2.exe
  curl -fL --retry 3 --progress-bar -o "$f" "$WEBVIEW" || stop "The download of WebView2 did not work."
  wine "$f" /silent /install >> "$L/prefix/setup.log" 2>&1; wineserver -w; rm -f "$f"; rm -rf "$WINEPREFIX/drive_c/Program Files (x86)/Microsoft/"{Temp,EdgeUpdate/Download}
  compgen -G "$WINEPREFIX/drive_c/Program Files (x86)/Microsoft/EdgeWebView/Application/*/msedgewebview2.exe" > /dev/null || say "WebView2 could not be installed: the launcher's window will not open. Without it:  start.sh --prepare --game=<your .iso>  and then  start.sh --play"
fi
rmdir "$L/fetched" 2>/dev/null

# ---- start ----
a=(); for x in "$@"; do case $x in --game=/*|--eboot=/*) p=${x#*=}; a+=("${x%%=*}=Z:${p//\//\\}");; --game=*|--eboot=*) p=$(readlink -f "${x#*=}"); a+=("${x%%=*}=Z:${p//\//\\}");; *) a+=("$x");; esac; done
mkdir -p "$E/meta"; cd "$E" || exit 1
if [ -n "$window" ]; then wine "$EXE" ${a[@]+"${a[@]}"} > "$E/meta/linux.log" 2>&1; else wine "$EXE" ${a[@]+"${a[@]}"} 2> "$E/meta/linux.log"; fi
r=$?; [ $r = 0 ] || stop "It ended with $r. The log: $E/meta/linux.log"
