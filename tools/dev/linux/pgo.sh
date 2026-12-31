#!/bin/bash
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
# Profile-guided build on Linux: which code runs often is recorded in the three matches of the benchmark, the compiler then lays the code out for it.
#   TM_PGO=GEN build.sh ; pgo.sh ; build.sh        Result: build/pgo/ppu.profdata (made from the game: never commit). build_gen (3 GB) can go afterwards.
cd "$(dirname "$0")/../../.."; G=$PWD; P=$G/build/pgo; X=build_gen/twistedmetal.exe; [ -f $X ] || { echo "no $X: TM_PGO=GEN tools/dev/linux/build.sh first"; exit 1; }
mkdir -p "$P"; rm -f "$P"/run.profraw*; cp -n build/SDL3.dll build_gen/ 2>/dev/null
( while sleep ${EVERY:-45}; do touch "$P/run.profraw.go"; done ) & T=$!; trap 'kill $T 2>/dev/null; rm -f "$P/run.profraw.go"' EXIT      # the counters so far, again and again: how the game ends does not matter then
SECS=${SECS:-900} TM_EXE=$X LLVM_PROFILE_FILE="Z:$P/run.profraw" "$G/tools/dev/linux/bench.sh" pgo PS3_BORDERLESS=0 "$@"
grep -a "\[pgo\]" meta/linux/bench_pgo.log | tail -2; [ -s "$P/run.profraw" ] || { echo "nothing recorded"; exit 1; }
llvm-profdata merge -o "$P/ppu.profdata" "$P/run.profraw" && rm "$P/run.profraw" && ls -la "$P" && llvm-profdata show "$P/ppu.profdata" | tail -4
