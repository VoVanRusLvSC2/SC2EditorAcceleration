@echo off
setlocal
cd /d "%~dp0"
if not exist ".work" mkdir ".work"
for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "OPTIONS=/nologo /utf-8 /std:c++17 /EHsc /O2 /MT /W4 /UNDEBUG /DUNICODE /D_UNICODE /I. /DSC2_V12_PAIRS"
cl %OPTIONS% bench_v11_shapes_local.cpp /Fo.work\shapes12.obj /Fe.work\shapes11.exe /link user32.lib comctl32.lib gdi32.lib || exit /b 1
cl %OPTIONS% /DSC2_V13_BASELINE bench_v13_assets.cpp /Fo.work\old13.obj /Fe.work\old13.exe /link user32.lib comctl32.lib gdi32.lib || exit /b 1
cl %OPTIONS% bench_v13_assets.cpp /Fo.work\new13.obj /Fe.work\new13.exe /link user32.lib comctl32.lib gdi32.lib || exit /b 1
cl %OPTIONS% bench_v11_shapes.cpp /Fo.work\stock13.obj /Fe.work\shapes10.exe /link user32.lib comctl32.lib gdi32.lib || exit /b 1
