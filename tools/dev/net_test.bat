@echo off
rem Copyright 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord https://discord.gg/f2k4etQpSM, see LICENSE-SCRAPYARD.md
rem The players' network on pretend lines (tools\dev\net_test.cpp), a few seconds. With an argument: what happens, step by step.
cd /d "%~dp0..\.." || exit /b 1
set PATH=C:\Program Files\LLVM\bin;%PATH%
if not exist build mkdir build
clang-cl /nologo /std:c++20 /O2 /EHsc /W3 /D_CRT_SECURE_NO_WARNINGS /I src\net tools\dev\net_test.cpp src\net\ways.cpp src\net\crypt.cpp /Fo:build\ /Fe:build\net_test.exe || exit /b 1
build\net_test.exe %1
