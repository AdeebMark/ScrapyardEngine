#!/bin/bash
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
# On a real Linux PC: through the menus into a Challenge match with a pretend controller, driving, with pictures.   drive.sh <tag> <seconds in the match> [NAME=value ...]
# Log and pictures: meta/linux/<tag>.log, <tag>_*.png (never commit). RIGHT=<n>: presses to the right on MAP SELECT.
H=$(cd "$(dirname "$0")" && pwd); G=$(cd "$H/../../.." && pwd); T=$1; STAY=$2; shift 2; L=$G/meta/linux; PAD=$L/$T.pad; mkdir -p "$L"; rm -f "$L/$T"_*.png "$L/$T.log"; : > "$PAD"; trap '' PIPE
SECS=${SECS:-280} LOG=$L/$T.log "$H/play.sh" "PAD_FILE=Z:$PAD" TM_GAMELOG=1 TM_MENU_MOUSE=log TM_ARENA_LIST=0 PS3_BORDERLESS=0 "$@" > "$L/$T.run" 2>&1 & R=$!
win() { xwininfo -root -tree | grep -m1 "Twisted Metal" | awk '{print $1}'; }
shot() { local w; w=$(win); [ -n "$w" ] && import -window "$w" "$L/${T}_$1.png"; }
press() { echo "$1 ${2:-3}" > "$PAD"; for _ in $(seq 40); do [ -s "$PAD" ] || break; sleep .25; done; sleep "${3:-1.5}"; }
end() { P=$(pgrep -f "^build/twistedmetal.exe|twistedmetal.exe Z:$G" | tr '\n' ' '); [ -n "$P" ] && kill $P; wait $R; grep -aE "fps|^\[sound\] match" "$L/$T.log" | tail -${LINES_END:-6} | cut -c1-160; exit "${1:-0}"; }
menu() { for _ in $(seq $(( ${2:-60} * 2 ))); do grep -a "active menu" "$L/$T.log" 2>/dev/null | tail -1 | grep -q "$1" && { echo "$(date +%T) $1"; return; }; sleep .5; done; echo "no $1; last: $(grep -a 'active menu' "$L/$T.log" | tail -1)"; shot fail; end 1; }
menu MainMenu 90; sleep 4; shot menu; press 0x4000; menu _1pModes 20; sleep 5; press 0x0040 1 2; press 0x4000; menu GameSetup_1P 20; sleep 3; for _ in $(seq ${RIGHT:-0}); do press 0x0020 1 1; done; shot map; press 0x4000; menu carsel_MP 30; sleep 4; shot car; press 0x4000
for _ in $(seq 200); do grep -aq "WorldLoader::loadGame" "$L/$T.log" && break; sleep .5; done; echo "$(date +%T) load"; sleep 18; shot start; press 0x8000 20 1; for n in 1 2 3; do sleep $((STAY / 3)); echo "0x8000 8" > "$PAD"; shot t$n; done; end
