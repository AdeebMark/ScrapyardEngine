#!/bin/bash
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
# The game's own benchmark on Linux: three recorded matches, with the launcher's settings for it.   bench.sh <tag> [NAME=value ...]
# Numbers: meta/linux/bench_<tag>.txt, log beside it. One map only: MAPS=1 (or 2, 3). Nothing else may run meanwhile. Keep the screen on and the window in front.
H=$(cd "$(dirname "$0")" && pwd); G=$(cd "$H/../../.." && pwd); T=$1; shift; mkdir -p "$G/meta/linux"; O=$G/meta/linux/bench_$T.txt; rm -f "$O"
L=$(cut -d' ' -f1 /proc/loadavg); [ "${L%.*}" -ge 3 ] && echo "careful: the PC is busy (load $L)"
[ -n "$MAPS" ] && F="TM_BENCH_FILES=Z:$G/data/bench/$MAPS.syreplay"
SECS=${SECS:-420} LOG=$G/meta/linux/bench_$T.log "$H/play.sh" "TM_BENCH=Z:$O" TM_FPS=0 RSX_FPS_LIMIT=0 RSX_VSYNC=off RSX_SHOW_FPS=2 TM_REPLAY=0 TM_REPLAY_SAVE=0 TM_RECORDS=0 TM_GAME_MENU=0 TM_CHEATS= TM_MODS= TM_ARENA= TM_ARENA_LIST=0 TM_MOOD= $F "$@"
python3 - "$O" <<'P'
import sys
try: t = open(sys.argv[1]).read().splitlines()
except OSError: sys.exit('no numbers: look at the log')
for l in t:
    if l.startswith('map='):
        d = dict(x.split('=', 1) for x in l.split(';') if x[:5] != 'part=')
        print('%-12s fps %6s  slowest 1%% %6s  p95 %6s ms  p99 %6s ms  processor %s  card %s  front %s' % tuple(d.get(k, '?') for k in ('map', 'fps', 'low', 'p95', 'p99', 'cpu', 'gpu', 'front')))
    elif not l.startswith('line='): print(l)
P
