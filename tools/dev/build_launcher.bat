@echo off
rem Copyright 2026 AdeebMark (Scrapyard Engine). All rights reserved: no copying without permission, which must be asked for first on our Discord https://discord.gg/f2k4etQpSM, see LICENSE-SCRAPYARD.md
rem Build build\ScrapyardEngine.exe, the launcher (launcher\, needs no game files).
rem The first time it fetches Microsoft's WebView2 SDK (a header and a library, BSD licence) into build\webview2.
setlocal
cd /d "%~dp0..\.." || exit /b 1
set V=1.0.4443.33
set H=a570cb0767db31c525040c4f889aa32cedbd71ff92d5fc2e0e98b85f9530d44b
set W=build\webview2\%V%
if not exist "%W%\build\native\include\WebView2.h" (
  mkdir "%W%" 2>nul
  curl -sSfL -o "%W%\sdk.zip" https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/%V% || exit /b 1
  certutil -hashfile "%W%\sdk.zip" SHA256 | findstr /i /c:"%H%" >nul || (echo The download is not the expected file.& del "%W%\sdk.zip" & exit /b 1)
  "%SystemRoot%\System32\tar.exe" -xf "%W%\sdk.zip" -C "%W%" build/native/include build/native/x64 LICENSE.txt || exit /b 1
  del "%W%\sdk.zip"
)
set VS=
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VS=%%i
if not defined VS (echo Visual Studio Build Tools with C++ are not installed.& exit /b 1)
call "%VS%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 >nul
set PATH=C:\Program Files\LLVM\bin;%PATH%
if not exist build\launcher mkdir build\launcher
rc /nologo /I launcher /fo build\launcher\launcher.res launcher\launcher.rc || exit /b 1
rem Linked by Microsoft's linker: with lld the same code is taken for "Gen:Variant.Lazy" by Bitdefender and those that use its engine (2026-12-27).
clang-cl /nologo -fuse-ld=link /std:c++20 /EHsc /O2 /MT /W3 /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS -Wno-unused-value -Wno-missing-field-initializers ^
  /imsvc "%W%\build\native\include" /Fobuild\launcher\ launcher\main.cpp launcher\backend.cpp launcher\update.cpp launcher\account.cpp launcher\map_plan.cpp launcher\car_picture.cpp launcher\poster.cpp launcher\profiles.cpp launcher\bench.cpp src\arena_map.cpp src\tm_inflate.cpp build\launcher\launcher.res ^
  /Fe:build\ScrapyardEngine.exe /link /SUBSYSTEM:WINDOWS "%W%\build\native\x64\WebView2LoaderStatic.lib" ^
  user32.lib gdi32.lib ole32.lib shell32.lib shlwapi.lib advapi32.lib bcrypt.lib dwmapi.lib version.lib winhttp.lib crypt32.lib || exit /b 1
echo Built build\ScrapyardEngine.exe
