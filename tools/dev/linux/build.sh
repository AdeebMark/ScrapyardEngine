#!/bin/bash
# Copyright (c) 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord (https://discord.gg/f2k4etQpSM), see LICENSE-SCRAPYARD.md
# The Windows build (UK) made on Linux: the runtime, then build/twistedmetal.exe.   build.sh [runtime|game]     logs: meta/linux
# JOBS_BIG = how many pieces of the translated code at once (each 1.2 GB of memory), TM_PGO = AUTO, GEN (into build_gen: tools/dev/linux/pgo.sh) or OFF
set -e; cd "$(dirname "$0")/../../.."; R=$PWD; TC=$R/tools/dev/linux/windows.cmake; mkdir -p meta/linux; F="/O2 /Ob2 /DNDEBUG /arch:AVX2 -ffp-contract=off"
FREE=$(awk '/MemAvailable/ {print int($2 / 1048576)}' /proc/meminfo); BIG=${JOBS_BIG:-$(( FREE * 2 / 3 > 0 ? FREE * 2 / 3 : 1 ))}; PGO=${TM_PGO:-AUTO}; B=build; RB=../ps3recomp/build; [ $PGO = GEN ] && B=build_gen && RB=$RB/gen; D=$R/build/pgo/ppu.profdata
[ $PGO = GEN ] && F="$F -fprofile-generate"; [ $PGO = AUTO ] && [ -f "$D" ] && F="$F -fprofile-use=$D -Wno-profile-instr-out-of-date -Wno-profile-instr-unprofiled"
make_it() { cmake --build "$@" >> $LOG 2>&1 || { grep -aE "error:|error LNK|undefined symbol|FAILED:|ninja: " $LOG | cut -c1-300 | sort | uniq -c | sort -rn | head -40; exit 1; }; }
if [ "$1" != game ]; then
  LOG=meta/linux/runtime_$PGO.log; python3 tools/get_sdl3.py > $LOG
  cmake -S ../ps3recomp -B $RB -G Ninja -DCMAKE_TOOLCHAIN_FILE=$TC -DCMAKE_BUILD_TYPE=Release "-DCMAKE_C_FLAGS_RELEASE=$F" "-DCMAKE_CXX_FLAGS_RELEASE=$F" -DDLSS_SDK= -DFSR_SDK= -DXESS_SDK= "-DSDL3_SDK=$R/sdk/sdl3" >> $LOG 2>&1 || { tail -30 $LOG; exit 1; }
  make_it $RB -- -k 0; echo "runtime built"
fi
[ "$1" = runtime ] && exit
LOG=meta/linux/game_$PGO.log
cmake -S . -B $B -G Ninja "-DPS3RECOMP_RUNTIME_LIB=$(realpath $RB)/ps3recomp_runtime.lib" -DCMAKE_TOOLCHAIN_FILE=$TC -DCMAKE_BUILD_TYPE=Release -DTM_REGION=UK -DTM_PGO=$PGO -DTM_SPU_AVX512=OFF > $LOG 2>&1 || { tail -30 $LOG; exit 1; }
O=$(ninja -C $B -t targets all | grep -oE "^CMakeFiles/twistedmetal\.dir/src/recomp/[^:]*\.obj" | tr '\n' ' ')
S=$(ninja -C $B -t targets all | grep -oE "^CMakeFiles/twistedmetal\.dir/[^:]*\.obj" | grep -v src/recomp/ | tr '\n' ' ')
echo "small pieces first, then the translated code, $BIG at once"
make_it $B --target $S -- -k 0; echo "small pieces built"; make_it $B --target $O -- -k 0 -j $BIG; echo "translated code built"
make_it $B -- -k 0 -j $BIG; ls -la $B/twistedmetal.exe
