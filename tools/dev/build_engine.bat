@echo off
rem Copyright 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord https://discord.gg/f2k4etQpSM, see LICENSE-SCRAPYARD.md
rem The engine alone, for the download (src\code_link.h): build_engine\twistedmetal.exe. No game code in it. Then: python tools\make_kit.py
rem Needs a translated game once (src\recomp\ppu_recomp.h) for its declarations.
set PATH=C:\Program Files (x86)\Microsoft Visual Studio\Installer;%PATH%
set VS=
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VS=%%i
if not defined VS (echo Visual Studio Build Tools with C++ are not installed.& exit /b 1)
call "%VS%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul
set PATH=C:\Program Files\LLVM\bin;C:\Program Files\CMake\bin;%LOCALAPPDATA%\Microsoft\WinGet\Links;%PATH%
cd /d "%~dp0..\.." || exit /b 1
cmake -S . -B build_engine -G Ninja -DTM_ENGINE_ONLY=ON -DTM_PGO=OFF -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DTM_REGION=UK -DCMAKE_EXE_LINKER_FLAGS=/errorlimit:0 || exit /b 1
cmake --build build_engine -- -k 0
