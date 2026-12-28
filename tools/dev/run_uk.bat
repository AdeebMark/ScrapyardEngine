@echo off
rem Copyright 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord https://discord.gg/f2k4etQpSM, see LICENSE-SCRAPYARD.md
rem Run the UK build (BCES01400) from the repo root with the settings the
rem progress log (docs/notes/progress-log.md) found. The game window opens on its own; the
rem log goes to meta\run.log.
rem   Controller or keyboard, the one used last wins. Keys: see README.md.
rem SPU jobs the game loads from its data and we have not lifted yet are
rem dumped to meta\spu_miss (SPU_DUMP_MISS), ready to lift.
cd /d "%~dp0..\.." || exit /b 1
if not exist build\twistedmetal.exe (echo build\twistedmetal.exe is missing: run tools\dev\build_game.bat first & exit /b 1)
if not exist meta\spu_miss mkdir meta\spu_miss
set PS3_VFS_ROOT=%CD%\input
set RSX_LIVE_DRAW=1
set GCM_SUBCH1_3D=1
rem TM_LOADDONE forces the load-complete byte; it stopped the post-FX after ~70 s.
if not defined TM_LOADDONE set TM_LOADDONE=0
set TM_SKIP_INTRO=1
set PS3_VERBOSE=0
rem Wait for the SPU post-FX each frame: this draws the 3D background.
rem Mode 1 with ps3recomp's GCM_SEMA_RESYNC (default on) accepts a post-FX
rem label one frame behind after one 5 s timeout (before: every frame waited 5 s,
rem the match looked frozen after ~4 min). Mode 2 (wait in place) was worse:
rem the menu fell to 0.3 fps and stopped.
rem set GCM_SEMA_ACQUIRE=0 first for the fast, black-background mode.
if not defined GCM_SEMA_ACQUIRE set GCM_SEMA_ACQUIRE=1

rem Antialiasing (on the graphics card; TM_GPU_MLAA=0 = the game's own SPU pass). TM_NO_MLAA=1 turns it off.
if not defined TM_NO_MLAA set TM_NO_MLAA=0
rem SPU JobQueue workers: 6 + 6 extra = 12 (this PC has 16 threads). Menu
rem measured 2026-12-21: 4 workers ~11.4 fps, 12 workers ~20 fps; 9 and 16 were
rem not better than 12. The match freezes once blamed on more workers were the
rem Havok agent bug (now fixed). TM_JQ_WORKERS=4 TM_JQ_EXTRA=0 for the old setup.
if not defined TM_JQ_WORKERS set TM_JQ_WORKERS=6
if not defined TM_JQ_EXTRA set TM_JQ_EXTRA=6
rem SPU single-precision floats as native ops: MXCSR round toward zero + FTZ + DAZ
rem while SPU code runs, bit-identical to the exact emulation (out-of-range lanes
rem still go the exact way). SPU_FLOAT_RZ=0 for the old exact-only path.
if not defined SPU_FLOAT_RZ set SPU_FLOAT_RZ=1
set SPU_DUMP_MISS=%CD%\meta\spu_miss
echo Starting Twisted Metal (UK) - log: meta\run.log
rem TM_EXE=<exe>: run another build (A/B tests)
if not defined TM_EXE set TM_EXE=build\twistedmetal.exe
if not defined TM_LOG set TM_LOG=meta\run.log
"%TM_EXE%" "%CD%\input\EBOOT.elf" > "%TM_LOG%" 2>&1
echo Exit code %ERRORLEVEL%
