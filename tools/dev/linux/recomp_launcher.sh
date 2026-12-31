#!/bin/bash
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
# The released Windows zip as Recomp Launcher sets it up and starts it on Linux (GE-Proton on its own, without umu-run): the same command lines, folders and variables, without its window.
#   recomp_launcher.sh get                         GE-Proton (its newest) and our newest release, both checked by their sums
#   recomp_launcher.sh prepare <image> [--rpcs3]   its setup step, timed        recomp_launcher.sh play [NAME=value ...]     Play (SECS=<n>: ends by itself)
#   recomp_launcher.sh check                       room, card, what is there    DRY=1: only shows the command
# Everything goes into ~/scrapyard-recomp (or RL_DIR=<folder>): 20 GB for the game, 3 GB for GE-Proton. ZIP=<file>: this zip instead of the released one.
set -u; BAR=-sS; [ -t 2 ] && BAR=--progress-bar; R=${RL_DIR:-$HOME/scrapyard-recomp}; mkdir -p "$R/data/proton" "$R/steam/compatibilitytools.d" "$R/logs"; I=$R/game
win() { printf 'Z:%s' "${1//\//\\}"; }; die() { echo "$*" >&2; exit 1; }
sum() { [ "$(${1}sum "$2" | cut -d' ' -f1)" = "$3" ] || { rm -f "$2"; die "wrong sum: $2"; }; }
P=$(ls -d "$R"/steam/compatibilitytools.d/GE-Proton*/ 2>/dev/null | sort -V | tail -1); P=${P%/}

case "${1:-}" in
get)
  t=$(curl -fsSLo /dev/null -w '%{url_effective}' https://github.com/GloriousEggroll/proton-ge-custom/releases/latest); t=${t##*/}; [[ $t == GE-Proton* ]] || die "no answer about GE-Proton"
  if [ ! -f "$R/steam/compatibilitytools.d/$t/proton" ]; then
    u=https://github.com/GloriousEggroll/proton-ge-custom/releases/download/$t; n=$t-x86_64; curl -fsIL "$u/$n.tar.gz" > /dev/null || n=$t
    curl -fL $BAR -o "$R/ge.tar.gz" "$u/$n.tar.gz" || die "GE-Proton: no download"; sum sha512 "$R/ge.tar.gz" "$(curl -fsSL "$u/$n.sha512sum" | cut -d' ' -f1)"
    rm -rf "$R/part"; mkdir "$R/part"; tar -xf "$R/ge.tar.gz" -C "$R/part" || die "GE-Proton could not be unpacked"; d=$(dirname "$(ls "$R"/part/*/proton | head -1)"); mv "$d" "$R/steam/compatibilitytools.d/$t"; rm -rf "$R/part" "$R/ge.tar.gz"
  fi; echo "GE-Proton: $t"
  z=${ZIP:-}; if [ -z "$z" ]; then
    read -r n u s < <(curl -fsSL https://api.github.com/repos/AdeebMark/ScrapyardEngine/releases/latest | python3 -c 'import json,sys
a = [x for x in json.load(sys.stdin)["assets"] if x["name"].endswith("windows-x64.zip")][0]; print(a["name"], a["browser_download_url"], (a.get("digest") or "").replace("sha256:", ""))' | tr -d "\r") || die "no answer about our release"
    z=$R/$n; [ -f "$z" ] || curl -fL $BAR -o "$z" "$u" || die "our zip: no download"; [ -n "$s" ] && sum sha256 "$z" "$s"; fi
  [ -e "$I" ] && die "$I is there already: move it away first (it may hold a finished setup and saves)"
  python3 -m zipfile -e "$z" "$I" || die "our zip could not be unpacked"; mv "$I"/ScrapyardEngine/* "$I/" 2>/dev/null; rmdir "$I/ScrapyardEngine" 2>/dev/null; [ -f "$I/engine/build/ScrapyardEngine.exe" ] || die "no engine/build/ScrapyardEngine.exe in $z"; echo "game: $I  ($(basename "$z"))"; exit;;
check)
  df -h --output=avail "$R" | tail -1 | sed 's/^ */free: /'; (vulkaninfo --summary 2>/dev/null || echo "vulkaninfo is not installed") | grep -i "deviceName\|driverInfo\|not installed"; grep -qw avx2 /proc/cpuinfo && echo "AVX2: yes" || echo "AVX2: NO"
  echo "GE-Proton: ${P:-none, run: get}"; for f in ScrapyardEngine.exe game_code.dll twistedmetal.exe; do [ -f "$I/engine/build/$f" ] && echo "$f: there" || echo "$f: missing"; done; exit;;
prepare|play) ;;
*) sed -n '3,7p' "$0" | cut -c3-; exit 1;;
esac

[ -n "$P" ] && [ -d "$I" ] || die "run first: $0 get"; W=$1; shift; X=$I/engine/build/ScrapyardEngine.exe
# as src-tauri/src/proton.rs (std_command, setup_command) and lib.rs (run_prepare, Play) of Recomp Launcher do it
E=(STEAM_COMPAT_DATA_PATH="$R/data/proton" STEAM_COMPAT_CLIENT_INSTALL_PATH="$R/steam" PROTON_USE_XALIA=0 RECOMPLAUNCHER=1 RECOMPLAUNCHER_VERSION=test RECOMPLAUNCHER_DATA="$(win "$R/data/game")"); mkdir -p "$R/data/game"
if [ "$W" = prepare ]; then
  g=$(readlink -f "${1:?which image?}"); shift; [ -e "$g" ] || die "not there: $g"; t=$I/.recomplauncher-tmp; rm -rf "$t"; mkdir "$t"; for v in TMPDIR TEMP TMP; do E+=("$v=$(win "$t")"); done
  C=("$P/proton" run "$(win "$X")" --prepare "--game=$(win "$g")" "$@"); E+=(UMU_ID=umu-default)
else for v in "$@"; do E+=("$v"); done; C=("$P/proton" run "$X" --play); [ -n "${SECS:-}" ] && C=(timeout -k 10 "$SECS" "${C[@]}"); fi
if [ -n "${DRY:-}" ]; then printf '%s\n' "${E[@]}" "${C[@]}"; exit; fi
L=$R/logs/$W.log; echo "log: $L"; cd "$I/engine/build" || exit 1; b=$SECONDS
env -u PYTHONHOME -u PYTHONPATH "${E[@]}" "${C[@]}" 2>&1 | tee "$L" | grep --line-buffered -v "^fixme\|^[0-9a-f]*:fixme"; r=${PIPESTATUS[0]}
echo "ended with $r after $(( (SECONDS - b) / 60 )) min $(( (SECONDS - b) % 60 )) s"; rm -rf "$I/.recomplauncher-tmp"
[ "$W" = prepare ] && for f in game_code.dll twistedmetal.exe; do [ -s "$I/engine/build/$f" ] && echo "$f: made" || { echo "$f: MISSING"; r=1; }; done; exit "$r"
