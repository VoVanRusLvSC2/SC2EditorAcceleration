@echo off
setlocal
cd /d "%~dp0"
for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
.venv\Scripts\python.exe -X utf8 -c "from pathlib import Path; d=Path('.work/live-native');d.mkdir(exist_ok=True);[(d/p.name).write_bytes(p.read_bytes().replace(b'SC2_ACCEL_CATALOG\x22',b'SC2_LAB_CATALOG\x22')) for p in [*Path('.').glob('catalog*.h'),Path('width_probe_v10.h'),Path('catalog_controls.cpp')]]" || exit /b 1
set "FLAGS="
set "HEADER=live_fill.h"
if "%~1"=="grid" (
    set "HEADER=live_assets.h"
    set "FLAGS=/DSC2_INDEX14 /DSC2_SCENE15 /DSC2_GRID16"
)
if "%~1"=="lazy" (
    set "HEADER=live_assets.h"
    set "FLAGS=/DSC2_INDEX14 /DSC2_SCENE15"
)
if "%~1"=="index" (
    set "HEADER=live_assets.h"
    set "FLAGS=/DSC2_TEST_TREE /DSC2_INDEX14"
)
if "%~1"=="tree" (
    set "HEADER=live_assets.h"
    set "FLAGS=/DSC2_TEST_TREE"
)
if "%~1"=="counts" set "HEADER=live_counts.h"
if "%~1"=="assets" set "HEADER=live_assets.h"
if "%~1"=="traffic" (
    copy /b "live_traffic.h"+"live_assets.h" ".work\traffic.h" >nul || exit /b 1
    set "HEADER=.work\traffic.h"
    set "FLAGS=/DSC2_TRAFFIC"
)
copy /b ".work\live-native\catalog_controls.cpp"+"%HEADER%" ".work\live-native\experiment.cpp" >nul || exit /b 1
.venv\Scripts\python.exe -X utf8 -c "from pathlib import Path;p=Path('.work/live-native/experiment.cpp');p.write_bytes(p.read_bytes().replace(b'SC2_ACCEL_CATALOG\x22',b'SC2_LAB_CATALOG\x22'))" || exit /b 1
cl %FLAGS% /nologo /utf-8 /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /LD .work\live-native\experiment.cpp /Fo.work\live-native\catalog.obj /Fe.work\live-native\ready.dll /link user32.lib comctl32.lib gdi32.lib
