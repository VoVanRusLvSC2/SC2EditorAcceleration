@echo off
setlocal
cd /d "%~dp0"
if not exist ".work\temp" mkdir ".work\temp"
set "TEMP=%~dp0.work\temp"
set "TMP=%TEMP%"
for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
if not defined VSROOT exit /b 2
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /utf-8 /UNDEBUG /DUNICODE /D_UNICODE /LD bench_map_dll.cpp /Fo.work\maptrial.obj /Fe.work\maptrial.dll /link bcrypt.lib || exit /b 1
