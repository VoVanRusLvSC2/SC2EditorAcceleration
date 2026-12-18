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
rc /nologo /d CATALOG_DLL /fo .work\catalog.res versions.rc || exit /b 1
rc /nologo /fo .work\accelerator.res versions.rc || exit /b 1
rem Keep compiler-generated symbols independent of the checkout path for both DLLs.
cl /nologo /experimental:deterministic /pathmap:"%CD%=C:\src" /utf-8 /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /DSC2_GRID16 /DSC2_INDEX14 /DSC2_SCENE15 /DSC2_ASSET_PREVIEW /LD catalog_controls.cpp .work\catalog.res /Fobin\catalog_controls.obj /Febin\SC2EditorCatalog.dll /link /Brepro user32.lib comctl32.lib gdi32.lib || exit /b 1
rem Stabilize compiler-generated OpenMP names across checkout paths.
cl /nologo /experimental:deterministic /pathmap:"%CD%=C:\src" /utf-8 /std:c++17 /EHsc /O2 /openmp /MT /LD accelerator.cpp .work\accelerator.res /Fobin\accelerator.obj /Febin\SC2EditorAccelerator.dll /link /Brepro d3d11.lib d3dcompiler.lib || exit /b 1

call compile-launchers-v10.cmd --package || exit /b 1
