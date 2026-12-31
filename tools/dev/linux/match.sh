# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
# As player: into a Challenge match by pretend pad.   match.sh <tag> <seconds in match> [NAME=value ...]
T=$1; STAY=$2; shift 2; H=$(cd "$(dirname "$0")" && pwd); L=$H/../../../meta/linux; mkdir -p "$L"; G=~/run/game$ID; PAD=$G/pad.txt; rm -f "$L/$T"_*.png "$L/$T.log"
bash "$H/run.sh" ${SECS:-280} $T PAD_FILE="Z:$PAD" TM_GAMELOG=1 TM_MENU_MOUSE=log TM_ARENA_LIST=0 LD_PRESENT_INTERVAL=0 "$@" > "$L"/$T.run 2>&1 & R=$!
sleep 1; mkdir -p $G; : > $PAD; export XDG_RUNTIME_DIR=/mnt/wslg/runtime-dir
shot() { import -window $(xwininfo -root -tree | grep -i "twisted metal" | head -1 | awk '{print $1}') "$L"/${T}_$1.png; }
press() { echo "$1 ${2:-3}" > $PAD; for i in $(seq 40); do [ -s $PAD ] || break; sleep .25; done; sleep ${3:-1.5}; }
menu() { for i in $(seq $(( ${2:-60} * 2 ))); do grep -a "active menu" "$L"/$T.log 2>/dev/null | tail -1 | grep -q "$1" && { echo "$(date +%T) $1"; return; }; sleep .5; done; echo "no $1; last: $(grep -a 'active menu' "$L"/$T.log | tail -1)"; shot fail; end; }
end() { WINEPREFIX=~/run/prefix$ID ~/run/wine/bin/wineserver -k; wait $R; grep -a "fps" "$L"/$T.log | tail -8 | cut -c1-140; exit; }
menu MainMenu 90; sleep 5; press 0x4000; menu _1pModes 20; sleep 7; press 0x0040 1 2; shot modes; press 0x4000; menu GameSetup_1P 20; sleep 3; shot map; press 0x4000; menu carsel_MP 30; sleep 5; shot car; press 0x4000
for i in $(seq 200); do grep -aq "WorldLoader::loadGame" "$L"/$T.log && break; sleep .5; done; echo "$(date +%T) load"; sleep 20; shot start; press 0x8000 20 1; for n in 1 2 3 4; do sleep $((STAY / 4)); echo "0x8000 8" > $PAD; shot t$n; done; end
