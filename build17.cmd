@echo off
setlocal
cd /d "%~dp0"
if not defined SC2_V17_HOME set "SC2_V17_HOME=L:\SC2_Acceleration\P279"
if not defined SC2_RESEARCH set "SC2_RESEARCH=E:\SK2\Decompilator Blizzards\IDA\SC2Editor-RecoveredCpp\Shared\Research"
set "OUT=%SC2_V17_HOME%\bin"
if not exist "%OUT%" mkdir "%OUT%" || exit /b 1
set "TEMP=%OUT%"
set "TMP=%OUT%"
for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
if not defined VSROOT exit /b 2
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "FLAGS=/nologo /utf-8 /std:c++17 /EHsc /O2 /MT /W4 /WX /DUNICODE /D_UNICODE"
cl %FLAGS% /I"%SC2_RESEARCH%" replay17.cpp /Fo"%OUT%\replay17.obj" /Fe"%OUT%\replay17.exe" || exit /b 1
