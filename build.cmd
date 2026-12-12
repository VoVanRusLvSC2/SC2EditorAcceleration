@echo off
setlocal
cd /d "%~dp0"
if not exist ".work\temp" mkdir ".work\temp"
set "TEMP=%~dp0.work\temp"
set "TMP=%TEMP%"
for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
if not defined VSROOT exit /b 2
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist bin mkdir bin
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /LD catalog_controls.cpp /Fobin\catalog_controls.obj /Febin\SC2EditorCatalog.dll /link user32.lib comctl32.lib || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /openmp /MT /LD accelerator.cpp /Fobin\accelerator.obj /Febin\SC2EditorAccelerator.dll /link d3d11.lib d3dcompiler.lib || exit /b 1

"%SystemRoot%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /target:winexe /platform:x64 /reference:System.Windows.Forms.dll /out:SC2EditorAccelerator.exe Launcher.cs || exit /b 1
"%SystemRoot%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /target:winexe /platform:x64 /reference:System.Windows.Forms.dll /define:FAST_EDITOR /out:"SC2 Editor Acceleration.exe" Launcher.cs || exit /b 1
"%SystemRoot%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /target:winexe /platform:x64 /reference:System.Windows.Forms.dll /define:FAST_EDITOR,WARM_START /out:"SC2 Editor Warm Start.exe" Launcher.cs || exit /b 1
