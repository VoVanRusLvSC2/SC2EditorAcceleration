@echo off
setlocal
cd /d "%~dp0"
if not defined SC2_V17_HOME set "SC2_V17_HOME=L:\SC2_Acceleration\P279\stable"
if not defined SC2_RESEARCH set "SC2_RESEARCH=E:\SK2\Decompilator Blizzards\IDA\SC2Editor-RecoveredCpp\Shared\Research"
if "%~1"=="audit" set "SC2_V17_HOME=%SC2_V17_HOME%\diagnostic-data"
set "OUT=%SC2_V17_HOME%\bin"
if not exist "%OUT%" mkdir "%OUT%" || exit /b 1
set "TEMP=%OUT%"
set "TMP=%OUT%"
for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
if not defined VSROOT exit /b 2
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "FLAGS=/nologo /utf-8 /std:c++17 /EHsc /O2 /MT /W4 /WX /DUNICODE /D_UNICODE"
set "RCFLAGS="
set "TARGET=SC2EditorCatalog17"
if "%~1"=="assets018" (
    cl %FLAGS% /DSC2_V18 /DSC2_V17 replay_assets018.cpp /Fo"%OUT%\replay_assets018.obj" /Fe"%OUT%\replay_assets018.exe" || exit /b 1
    exit /b 0
)
if "%~1"=="activation018" (
    cl %FLAGS% /DSC2_V18 /I"%SC2_RESEARCH%" replay_activation018.cpp /Fo"%OUT%\replay_activation018.obj" /Fe"%OUT%\replay_activation018.exe" || exit /b 1
    exit /b 0
)
if "%~1"=="display018" (
    git show 677ebf8:display018.h > "%OUT%\display_baseline.h" || exit /b 1
    cl %FLAGS% /DSC2_V18 /I"%OUT%" /I"." replay_display018.cpp /Fo"%OUT%\replay_display018.obj" /Fe"%OUT%\replay_display018.exe" || exit /b 1
    exit /b 0
)
if "%~1"=="order018" (
    cl %FLAGS% /DSC2_V18 /I"%SC2_RESEARCH%" replay_order018.cpp /Fo"%OUT%\replay_order018.obj" /Fe"%OUT%\replay_order018.exe" || exit /b 1
    exit /b 0
)
if "%~1"=="trees018" (
    cl %FLAGS% /I"%SC2_RESEARCH%" replay_tree018.cpp /Fo"%OUT%\replay_tree018.obj" /Fe"%OUT%\replay_tree018.exe" || exit /b 1
    exit /b 0
)
if "%~1"=="cpu018" (
    cl %FLAGS% /DSC2_V18 /I"%SC2_RESEARCH%" replay018.cpp /Fo"%OUT%\replay018.obj" /Fe"%OUT%\replay018.exe" || exit /b 1
    exit /b 0
)
if "%~1"=="opening018" (
    set "FLAGS=%FLAGS% /DSC2_V18"
    set "RCFLAGS=/d SC2_V18"
    set "TARGET=SC2EditorCatalog018"
    goto catalog
)
if "%~1"=="audit" (
    set "FLAGS=%FLAGS% /DSC2_GRID_AUDIT17"
    goto catalog
)
if "%~1"=="tests" goto tests
if "%~1"=="data" goto data
if "%~1"=="replay" goto replay
if "%~1"=="dll" goto catalog
cl %FLAGS% trace17.cpp /Fo"%OUT%\trace17.obj" /Fe"%OUT%\trace17.exe" /link advapi32.lib || exit /b 1
if "%~1"=="trace" exit /b 0
:data
cl %FLAGS% /I"%SC2_RESEARCH%" replay_data17.cpp /Fo"%OUT%\replay_data17.obj" /Fe"%OUT%\replay_data17.exe" || exit /b 1
if "%~1"=="data" exit /b 0
:replay
cl %FLAGS% /I"%SC2_RESEARCH%" replay17.cpp /Fo"%OUT%\replay17.obj" /Fe"%OUT%\replay17.exe" || exit /b 1
if "%~1"=="replay" exit /b 0
:catalog
rc /nologo %RCFLAGS% /d SC2_V17 /d CATALOG_DLL /fo "%OUT%\catalog17.res" versions.rc || exit /b 1
cl %FLAGS% /DSC2_GRID16 /DSC2_INDEX14 /DSC2_SCENE15 /DSC2_ASSET_PREVIEW /DSC2_V17 /LD catalog_controls.cpp "%OUT%\catalog17.res" /Fo"%OUT%\catalog17.obj" /Fe"%OUT%\%TARGET%.dll" /link /Brepro user32.lib comctl32.lib gdi32.lib || exit /b 1
if "%~1"=="dll" exit /b 0
:tests
for %%A in (test_grid16 test_scene15) do (
    cl %FLAGS% /DSC2_V17 %%A.cpp "%OUT%\catalog17.res" /Fo"%OUT%\%%A.obj" /Fe"%OUT%\%%A.exe" /link user32.lib comctl32.lib gdi32.lib || exit /b 1
)
