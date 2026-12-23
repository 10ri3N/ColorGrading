@echo off
rem build.bat [dll^|node^|window^|track^|panel]  no argument = all
rem Requires Visual Studio (C++) and the Windows SDK
setlocal
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath`) do set VS=%%i
set "PATH=%PATH%;%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
if not exist build mkdir build
set OPT=/nologo /utf-8 /std:c++17 /O2 /W4 /wd4100 /EHsc /MT /DUNICODE /D_UNICODE
if not "%1"=="" if not "%1"=="dll" goto skip_dll
cl %OPT% /LD /MP panel.cpp scope.cpp curve.cpp lut.cpp node.cpp window.cpp qualifier.cpp page.cpp /Fobuild\ /Fe:build\ColorGradePanel.aux2 /link user32.lib gdi32.lib gdiplus.lib comdlg32.lib shlwapi.lib || exit /b 1
:skip_dll
if not "%1"=="" if not "%1"=="node" goto skip_node
cl %OPT% test_node.cpp /Fobuild\ /Fe:build\test_node.exe || exit /b 1
:skip_node
if not "%1"=="" if not "%1"=="window" goto skip_window
cl %OPT% /D_CRT_SECURE_NO_WARNINGS test_window.cpp /Fobuild\ /Fe:build\test_window.exe || exit /b 1
:skip_window
if not "%1"=="" if not "%1"=="track" goto skip_track
cl %OPT% /D_CRT_SECURE_NO_WARNINGS test_track.cpp /Fobuild\ /Fe:build\test_track.exe || exit /b 1
:skip_track
if not "%1"=="" if not "%1"=="panel" goto skip_panel
cl %OPT% test_panel.cpp /Fobuild\ /Fe:build\test_panel.exe /link user32.lib gdi32.lib gdiplus.lib ole32.lib || exit /b 1
:skip_panel
