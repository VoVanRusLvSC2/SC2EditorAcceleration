@echo off
setlocal
cd /d "%~dp0"
if not exist ".work\temp" mkdir ".work\temp"
set "TEMP=%~dp0.work\temp"
set "TMP=%TEMP%"
for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
if not defined VSROOT exit /b 2
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cl /nologo /utf-8 /std:c++17 /EHsc /O2 /MT /W4 /UNDEBUG /DUNICODE /D_UNICODE /I. test_catalog.cpp /Fo.work\test_catalog.obj /Fe.work\test_catalog.exe /link user32.lib comctl32.lib gdi32.lib || exit /b 1
set "SC2_ACCEL_PARALLEL_CATALOG=0"
py -3.11 -c "import subprocess;subprocess.run(['.work/test_catalog.exe'],timeout=60,check=True)" || exit /b 1
set "SC2_ACCEL_PARALLEL_CATALOG=1"
py -3.11 -c "import subprocess;subprocess.run(['.work/test_catalog.exe'],timeout=60,check=True)" || exit /b 1
set "SC2_ACCEL_PARALLEL_CATALOG=0"
if not "%1"=="--bench" exit /b 0
cl /nologo /utf-8 /std:c++17 /EHsc /O2 /MT /W4 /UNDEBUG /DUNICODE /D_UNICODE /I. bench_catalog.cpp /Fo.work\bench_catalog.obj /Fe.work\bench_catalog.exe /link user32.lib comctl32.lib gdi32.lib || exit /b 1
py -3.11 -c "import subprocess;subprocess.run(['.work/bench_catalog.exe'],timeout=240,check=True)"
exit /b %errorlevel%
