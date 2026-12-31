#!/bin/bash
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
# On a real Linux PC: one or more copies of the game, driven step by step (saves, split screen, LAN).    COPIES=2 steps.sh <tag> STEP STEP ...
#   page:NAME[:secs]  wait for this page of the title     log:TEXT[:secs]  wait until the log has the text, counted from the last button     p:MASK[:secs]  a pad button, then wait
#   hold:MASK:reports[:LX:LY]  keep it down, with the stick     v:"TEXT"  what PAD_VIRTUAL's file holds from now on (a second controller)     wait:S     shot:NAME     grep:PATTERN  lines of the log
#   2/STEP is for the second copy, all/STEP for each; without a number the first.    go:N starts copy N later (START=1: only the first at the beginning)
#   LAN=quick,quick  the copies play together over the players' network, with a room server of this PC only (sdk/server/scrapyard-rooms); each copy's TM_ONLINE_GO, empty: through the title's menus. Places: <tag>_<n>.pos, for lan_compare.py.   Step meet: while driving, behind the other one
# Settings: the environment for all, E1="NAME=value ..." for one copy. SAVE=<folder>: the save (copy n: <folder>_n); kept between runs. Logs, pictures: meta/linux/<tag>_<n>*. SECS: ends by itself.
H=$(cd "$(dirname "$0")" && pwd); G=$(cd "$H/../../.." && pwd); T=$1; shift; N=${COPIES:-1}; L=$G/meta/linux; mkdir -p "$L"; rm -f "$L/${T}"_[0-9]*; SAVE=${SAVE:-$L/save_$T}; declare -A FROM; trap '' PIPE; t0=$SECONDS
lg() { echo "$L/${T}_$1.log"; }; say() { printf '%4d s  %s\n' $((SECONDS - t0)) "$*"; }
if [ -n "${LAN+x}" ]; then      # as in lan_test.py
  V=$(sed -n 's/.*SCRAPYARD_VERSION[[:space:]]*"\(.*\)".*/\1/p' "$G/launcher/version.h"); "$G/sdk/server/scrapyard-rooms" --bind 127.0.0.1 --version "scrapyard $V" --listing "$L/$T.rooms" > "$L/$T.server" 2>&1 & SERVER=$!; sleep .5; kill -0 $SERVER || exit 1
  export PS3_NET_ONLINE=1 PS3_NET_LAN=127.0.0.1 PS3_NET_DOOR=0 PS3_NET_LOG=1 TM_JQ_WORKERS=3 TM_JQ_EXTRA=2 TM_SOUND_CORE=0 TM_HD=0 TM_FPS=${TM_FPS:-60}; IFS=, read -ra GOES <<< "$LAN"
fi
net() { [ -n "$SERVER" ] && echo "PS3_NP_ONLINE_ID=Tester_$1 TM_NET_POS=Z:$L/${T}_$1.pos TM_NET_MEET=Z:$L/${T}_$1.meet TM_ONLINE_GO=${GOES[$(($1 - 1))]}"; }
go() { local n=$1 v=E$1; mkdir -p "${SAVE}_$n"; : > "$L/${T}_$n.pad"; [ -f "$L/${T}_$n.virt" ] || : > "$L/${T}_$n.virt"; FROM[$n]=0
  ( cd "$G"; SECS=${LIFE:-280} LOG=$(lg $n) "$H/play.sh" "PAD_FILE=Z:$L/${T}_$n.pad" "PS3_GAMEDATA_ROOT=Z:${SAVE}_$n" TM_GAMELOG=1 TM_MENU_MOUSE=log TM_ARENA_LIST=0 PS3_BORDERLESS=0 TM_REPLAY=0 TM_RECORDS=0 $(net $n) ${!v} > "$L/${T}_$n.run" 2>&1 ) & }
pids() { pgrep -f "twistedmetal.exe Z:$G"; }
win() { local p w; for w in $(xwininfo -root -tree | awk '/"Twisted Metal/{print $1}'); do p=$(xprop -id "$w" _NET_WM_PID 2>/dev/null | awk '{print $NF}'); [ "$(tr '\0' '\n' < "/proc/$p/environ" 2>/dev/null | sed -n 's/^PAD_FILE=Z://p')" = "$L/${T}_$1.pad" ] && { echo "$w"; return; }; done; }
shot() { local w; w=$(win "$1"); [ -n "$w" ] && import -window "$w" "$L/${T}_$1_$2.png" && say "$1 picture $2"; }
end() { local p; p=$(pids); [ -n "$p" ] && kill $p; [ -n "$SERVER" ] && kill $SERVER; wait; exit "$1"; }
now() { grep -a 'active menu' "$(lg $1)" 2>/dev/null | tail -1 | sed 's/.*active menu: //; s/ (.*//' | tr -d '\r'; }
one() { local n=$1 c=${2%%:*} r=${2#*:} a b x i; IFS=: read -r a b x <<< "$r"
  case $c in
  page) for i in $(seq $(( ${b:-40} * 4 ))); do [ "$(now $n)" = "$a" ] && break; sleep .25; done; [ "$(now $n)" = "$a" ] || { say "$n: no page $a, but $(now $n)"; shot $n fail; end 1; }; say "$n: $a"; sleep 1.2;;
  log) b=40; [[ $r =~ ^(.*):([0-9]+)$ ]] && { r=${BASH_REMATCH[1]}; b=${BASH_REMATCH[2]}; }; for i in $(seq $((b * 4))); do tail -c +$((FROM[$n] + 1)) "$(lg $n)" | grep -aqF -- "$r" && break; sleep .25; done
    tail -c +$((FROM[$n] + 1)) "$(lg $n)" | grep -aqF -- "$r" || { say "$n: not in the log: $r | page $(now $n)"; shot $n fail; end 1; }; say "$n: $r";;
  p|hold) FROM[$n]=$(stat -c %s "$(lg $n)"); if [ $c = p ]; then echo "$a 3"; else echo "$a ${r#*:}" | tr ':' ' '; fi > "$L/${T}_$n.pad"; for i in $(seq 40); do [ -s "$L/${T}_$n.pad" ] || break; sleep .1; done; [ $c = p ] && sleep "${b:-1.5}";;
  v) echo "$r" > "$L/${T}_$n.virt";;
  meet) touch "$L/${T}_$n.meet";;
  wait) sleep "$a";; shot) shot $n "$a";; grep) grep -aE -- "$r" "$(lg $n)" | tail -${LINES_GREP:-8} | cut -c1-220 | sed "s/^/   $n: /";; go) go "$n";;
  *) say "unknown step $2"; end 2;; esac; }
for n in $(seq ${START:-$N}); do go $n; [ $n -lt ${START:-$N} ] && sleep 3; done
for s in "$@"; do n=1; [[ $s =~ ^(all|[0-9]+)/(.*)$ ]] && { n=${BASH_REMATCH[1]}; s=${BASH_REMATCH[2]}; }; [[ $s =~ ^go:([0-9]+)$ ]] && { go ${BASH_REMATCH[1]}; continue; }
  if [ $n = all ]; then for m in $(seq $N); do one $m "$s"; done; else one $n "$s"; fi; [ -n "$(pids)" ] || { sleep 2; [ -n "$(pids)" ] || { say "the game has ended after $s"; end 1; }; }; done
end 0
