@echo off
rem Copyright 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord https://discord.gg/f2k4etQpSM, see LICENSE-SCRAPYARD.md
rem Build the ps3recomp runtime (..\ps3recomp next to this repo) with clang-cl + Ninja.
rem Usage: tools\dev\build_runtime.bat [extra cmake args]
rem Profile-guided like build_game.bat: AUTO = with build\pgo\ppu.profdata if present, GEN = record one, OFF.
if not defined TM_PGO set TM_PGO=AUTO
set PGO_DATA=%~dp0..\..\build\pgo\ppu.profdata
set PGO_DATA=%PGO_DATA:\=/%
set PGO_FLAGS=
if "%TM_PGO%"=="GEN" set PGO_FLAGS= -fprofile-generate
if "%TM_PGO%"=="AUTO" if exist "%PGO_DATA%" set PGO_FLAGS= -fprofile-use=%PGO_DATA% -Wno-profile-instr-out-of-date -Wno-profile-instr-unprofiled
echo runtime profile-guided build: %TM_PGO%%PGO_FLAGS%
set PATH=C:\Program Files (x86)\Microsoft Visual Studio\Installer;%PATH%
set VS=
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VS=%%i
if not defined VS (echo Visual Studio Build Tools with C++ are not installed.& exit /b 1)
call "%VS%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul
set PATH=C:\Program Files\LLVM\bin;C:\Program Files\CMake\bin;%LOCALAPPDATA%\Microsoft\WinGet\Links;%PATH%
rem The makers' SDKs for DLSS, FSR and XeSS, when tools\get_dlss.py has fetched them.
set DLSS=
if exist "%~dp0..\..\sdk\dlss\include\nvsdk_ngx.h" set DLSS=%~dp0..\..\sdk\dlss
set DLSS=%DLSS:\=/%
set FSR=
if exist "%~dp0..\..\sdk\fsr\upscalers\include\ffx_upscale.h" set FSR=%~dp0..\..\sdk\fsr
set FSR=%FSR:\=/%
set XESS=
if exist "%~dp0..\..\sdk\xess\include\xess\xess_d3d12.h" set XESS=%~dp0..\..\sdk\xess
set XESS=%XESS:\=/%
rem SDL 3 for the controllers (tools\get_sdl3.py); without it only Xbox ones work.
python "%~dp0..\get_sdl3.py" || echo SDL 3 is missing: only Xbox controllers will work.
set SDL3=
if exist "%~dp0..\..\sdk\sdl3\include\SDL3\SDL.h" set SDL3=%~dp0..\..\sdk\sdl3
set SDL3=%SDL3:\=/%
set RT=%~dp0..\..\..\ps3recomp
if exist "%~dp0..\..\ps3recomp\tools" set RT=%~dp0..\..\ps3recomp
cd /d "%RT%" || exit /b 1
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_C_FLAGS_RELEASE=/O2 /Ob2 /DNDEBUG /arch:AVX2 -ffp-contract=off%PGO_FLAGS%" "-DCMAKE_CXX_FLAGS_RELEASE=/O2 /Ob2 /DNDEBUG /arch:AVX2 -ffp-contract=off%PGO_FLAGS%" -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl "-DDLSS_SDK=%DLSS%" "-DFSR_SDK=%FSR%" "-DXESS_SDK=%XESS%" "-DSDL3_SDK=%SDL3%" %* || exit /b 1
rem TM_JOBS=<n>: at most n compilers at a time (little memory).
set J=
if defined TM_JOBS set J=-j %TM_JOBS%
cmake --build build -- -k 0 %J%
