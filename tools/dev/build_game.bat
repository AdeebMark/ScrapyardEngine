@echo off
rem Copyright 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord https://discord.gg/f2k4etQpSM, see LICENSE-SCRAPYARD.md
rem Build build\twistedmetal.exe (UK by default; pass US to build the US region).
rem Usage: tools\dev\build_game.bat [UK|US]
set REGION=%~1
if "%REGION%"=="" set REGION=UK
set PATH=C:\Program Files (x86)\Microsoft Visual Studio\Installer;%PATH%
set VS=
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VS=%%i
if not defined VS (echo Visual Studio Build Tools with C++ are not installed.& exit /b 1)
call "%VS%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul
set PATH=C:\Program Files\LLVM\bin;C:\Program Files\CMake\bin;%LOCALAPPDATA%\Microsoft\WinGet\Links;%PATH%
cd /d "%~dp0..\.." || exit /b 1
rem AVX-512 SPU code when this CPU has VBMI (set TM_AVX512=ON/OFF to choose).
if not defined TM_AVX512 (
  set TM_AVX512=OFF
  clang -march=native -dM -E -x c nul | findstr /c:"__AVX512VBMI__" >nul && set TM_AVX512=ON
)
echo AVX-512 SPU code: %TM_AVX512%
rem Profile-guided build: AUTO = with build\pgo\ppu.profdata if present, GEN = record one, OFF.
if not defined TM_PGO set TM_PGO=AUTO
rem Vulkan for the renderer (tools\get_vulkan.py); without it the game has DirectX only.
python tools\get_vulkan.py || echo The Vulkan files are missing: the game is built with DirectX only.
cmake -S . -B build -G Ninja -DTM_SPU_AVX512=%TM_AVX512% -DTM_PGO=%TM_PGO% -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DTM_REGION=%REGION% -DCMAKE_EXE_LINKER_FLAGS=/errorlimit:0 || exit /b 1
rem TM_JOBS=<n>: at most n compilers at a time (little memory).
set J=
if defined TM_JOBS set J=-j %TM_JOBS%
cmake --build build -- -k 0 %J%
