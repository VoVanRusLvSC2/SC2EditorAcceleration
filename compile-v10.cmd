@echo off
setlocal
cd /d "%~dp0"
if not exist ".work\temp" mkdir ".work\temp"
set "TEMP=%~dp0.work\temp"
set "TMP=%TEMP%"
for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
if not defined VSROOT exit /b 2
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%~1\catalog_controls.h" exit /b 3
if "%~3"=="" exit /b 4
set "V10_TRIAL="
if not "%~4"=="" set "V10_TRIAL=/DSC2_V10_TRIAL=%~4"
if not "%~5"=="" set "V10_TRIAL=%V10_TRIAL% /DSC2_GRID_TRIAL=%~5"
if "%~6"=="6" set "V10_TRIAL=%V10_TRIAL% /DSC2_TEST_V6"
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 /utf-8 /UNDEBUG /DUNICODE /D_UNICODE /DV9_FINAL /I"%~1" %V10_TRIAL% "%~2" /Fo.work\%~3.obj /Fe.work\%~3.exe /link user32.lib comctl32.lib gdi32.lib || exit /b 1
