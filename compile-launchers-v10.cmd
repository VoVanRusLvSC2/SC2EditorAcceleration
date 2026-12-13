@echo off
setlocal
cd /d "%~dp0"
if not exist ".work\temp" mkdir ".work\temp"
set "TEMP=%~dp0.work\temp"
set "TMP=%TEMP%"
if /I "%~1"=="--package" if defined VSCMD_VER goto compiler_ready
for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
if not defined VSROOT exit /b 2
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
:compiler_ready
set "OUT=.work\cpp-launchers"
if /I "%~1"=="--package" set "OUT=."
if not exist "%OUT%" mkdir "%OUT%"
rc /nologo /d LAUNCHER_EXE  /fo .work\classic.res versions.rc || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /utf-8 /DUNICODE /D_UNICODE  Launcher.cpp .work\classic.res /Fo.work\classic.obj /Fe"%OUT%\SC2EditorAccelerator.exe" /link /Brepro shell32.lib user32.lib /SUBSYSTEM:WINDOWS || exit /b 1
rc /nologo /d LAUNCHER_EXE /d FAST_EDITOR /fo .work\fast.res versions.rc || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /utf-8 /DUNICODE /D_UNICODE /DFAST_EDITOR Launcher.cpp .work\fast.res /Fo.work\fast.obj /Fe"%OUT%\SC2 Editor Acceleration.exe" /link /Brepro shell32.lib user32.lib /SUBSYSTEM:WINDOWS || exit /b 1
rc /nologo /d LAUNCHER_EXE /d FAST_EDITOR /d WARM_START /fo .work\warm.res versions.rc || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /utf-8 /DUNICODE /D_UNICODE /DFAST_EDITOR /DWARM_START Launcher.cpp .work\warm.res /Fo.work\warm.obj /Fe"%OUT%\SC2 Editor Warm Start.exe" /link /Brepro shell32.lib user32.lib /SUBSYSTEM:WINDOWS || exit /b 1
