@echo off
setlocal
cd /d "%~dp0"
if not defined SC2_V18_HOME set "SC2_V18_HOME=L:\SC2_Acceleration\P279\0.18\cpu\native018"
if not defined SC2_RESEARCH set "SC2_RESEARCH=E:\SK2\Decompilator Blizzards\IDA\SC2Editor-RecoveredCpp\Shared\Research"
set "OUT=%SC2_V18_HOME%"
if not exist "%OUT%\bin" mkdir "%OUT%\bin" || exit /b 1
if not exist "%OUT%\obj" mkdir "%OUT%\obj" || exit /b 1
for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
if not defined VSROOT exit /b 2
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "CC=cl /nologo /utf-8 /std:c++17 /EHsc /O2 /MT /W4 /WX /DUNICODE /D_UNICODE /DSC2_V18 /DSC2_V17"
set "VER=018"
set "RCFLAGS="
if defined SC2_BUILD19 (
    set "VER=019"
    set "CC=%CC% /DSC2_V19"
    set "RCFLAGS=/d SC2_V19"
)
if defined SC2_BUILD20 (
    set "VER=020"
    set "CC=%CC% /DSC2_V20"
    set "RCFLAGS=%RCFLAGS% /d SC2_V20"
)
if defined SC2_BUILD21 (
    set "VER=021"
    set "CC=%CC% /DSC2_V21"
    set "RCFLAGS=%RCFLAGS% /d SC2_V21"
)
if defined SC2_BUILD22 (
    set "VER=022"
    set "CC=%CC% /DSC2_V22"
    set "RCFLAGS=%RCFLAGS% /d SC2_V22"
)
if defined SC2_BUILD23 (
    set "VER=023"
    set "CC=%CC% /DSC2_V23"
    set "RCFLAGS=%RCFLAGS% /d SC2_V23"
)
set "NATIVE_LINK=/link /Brepro /MANIFEST:EMBED user32.lib shell32.lib comctl32.lib bcrypt.lib comdlg32.lib gdi32.lib"
if not defined SC2_STORMLIB set "SC2_STORMLIB=%~dp0bin\StormLib.dll"
if exist "%SC2_STORMLIB%" if /i not "%SC2_STORMLIB%"=="%OUT%\bin\StormLib.dll" (
    copy /y "%SC2_STORMLIB%" "%OUT%\bin\StormLib.dll" >nul || exit /b 1
)
set "TEMP=%OUT%\obj"
set "TMP=%TEMP%"
if "%~1"=="fixture" (
    if not exist "%OUT%\fixture\Support64" mkdir "%OUT%\fixture\Support64" || exit /b 1
    %CC% src\fixture.cpp /Fo"%TEMP%\fixture.obj" /Fe"%OUT%\fixture\Support64\SC2Editor_x64.exe" %NATIVE_LINK% || exit /b 1
    exit /b 0
)
if "%~1"=="replay" (
    %CC% /I"%SC2_RESEARCH%" src\catalog\replay018.cpp /Fo"%TEMP%\replay018.obj" /Fe"%OUT%\replay018.exe" || exit /b 1
    exit /b 0
)
if "%~1"=="ownercheck" (
    cl /nologo /utf-8 /std:c++17 /EHsc /Od /MT /W4 /WX /DUNICODE /D_UNICODE /I"%SC2_RESEARCH%" src\ownercheck.cpp /Fo"%TEMP%\ownercheck.obj" /Fe"%OUT%\ownercheck018.exe" %NATIVE_LINK% || exit /b 1
    exit /b 0
)
if "%~1"=="mapcheck" (
    cl /nologo /utf-8 /std:c++17 /EHsc /Od /MT /W4 /WX /DUNICODE /D_UNICODE src\mapcheck.cpp /Fo"%TEMP%\mapcheck.obj" /Fe"%OUT%\mapcheck018.exe" %NATIVE_LINK% || exit /b 1
    exit /b 0
)
if "%~1"=="labelcheck" (
    cl /nologo /utf-8 /std:c++17 /EHsc /Od /MT /W4 /WX /DUNICODE /D_UNICODE src\labelcheck.cpp /Fo"%TEMP%\labelcheck.obj" /Fe"%OUT%\labelcheck018.exe" /link /Brepro || exit /b 1
    exit /b 0
)
if "%~1"=="paralleltest" (
    %CC% src\paralleltest.cpp /Fo"%TEMP%\paralleltest.obj" /Fe"%OUT%\paralleltest018.exe" %NATIVE_LINK% || exit /b 1
    exit /b 0
)
if "%~1"=="sorttest" (
    %CC% src\sorttest.cpp /Fo"%TEMP%\sorttest.obj" /Fe"%OUT%\sorttest018.exe" %NATIVE_LINK% || exit /b 1
    exit /b 0
)
if "%~1"=="modulelab" (
    if not exist "%OUT%\modulelab" mkdir "%OUT%\modulelab" || exit /b 1
    %CC% src\modulelab.cpp /Fo"%TEMP%\modulelab.obj" /Fe"%OUT%\modulelab\SC2Editor_x64.exe" %NATIVE_LINK% || exit /b 1
    exit /b 0
)
if "%~1"=="observer" (
    %CC% /DSC2_GRID16 /DSC2_INDEX14 /DSC2_SCENE15 src\observer.cpp /Fo"%TEMP%\observer.obj" /Fe"%OUT%\observer018.exe" %NATIVE_LINK% || exit /b 1
    exit /b 0
)
if "%~1"=="nodecheck" (
    cl /nologo /utf-8 /std:c++17 /EHsc /Od /MT /W4 /WX /DUNICODE /D_UNICODE /DSC2_V18 /DSC2_V17 /DSC2_INDEX14 /DSC2_SCENE15 src\nodecheck.cpp /Fo"%TEMP%\nodecheck.obj" /Fe"%OUT%\nodecheck018.exe" %NATIVE_LINK% || exit /b 1
    exit /b 0
)
if "%~1"=="treetest" (
    %CC% /DSC2_INDEX14 /DSC2_SCENE15 src\treetest.cpp /Fo"%TEMP%\treetest.obj" /Fe"%OUT%\treetest018.exe" %NATIVE_LINK% || exit /b 1
    exit /b 0
)
if "%~1"=="controlcheck" (
    if not defined SC2_BUILD20 exit /b 2
    %CC% /DSC2_GRID16 /DSC2_INDEX14 /DSC2_SCENE15 src\controlcheck020.cpp /Fo"%TEMP%\controlcheck%VER%.obj" /Fe"%OUT%\controlcheck%VER%.exe" %NATIVE_LINK% || exit /b 1
    exit /b 0
)
if "%~1"=="gridtest" (
    %CC% src\gridtest.cpp /Fo"%TEMP%\gridtest.obj" /Fe"%OUT%\gridtest018.exe" %NATIVE_LINK% || exit /b 1
    exit /b 0
)
if "%~1"=="live" (
    %CC% src\live.cpp /Fo"%TEMP%\live.obj" /Fe"%OUT%\live%VER%.exe" %NATIVE_LINK% ole32.lib oleaut32.lib oleacc.lib uuid.lib dwmapi.lib || exit /b 1
    exit /b 0
)
if "%~1"=="trace" (
    %CC% src\catalog\trace17.cpp /Fo"%TEMP%\trace17.obj" /Fe"%OUT%\trace17.exe" /link /Brepro advapi32.lib || exit /b 1
    exit /b 0
)
if "%~1"=="research" goto research
if "%~1"=="bench" goto test
if "%~1"=="test" goto test
if "%~1"=="gui" goto gui
if "%~1"=="dll" goto dll
%CC% src\cli.cpp /Fo"%TEMP%\cli.obj" /Fe"%OUT%\acceleration%VER%.exe" %NATIVE_LINK% || exit /b 1
if "%~1"=="cli" exit /b 0
:dll
rc /nologo %RCFLAGS% /d SC2_V18 /d SC2_V17 /d CATALOG_DLL /fo "%TEMP%\catalog.res" src\versions.rc || exit /b 1
%CC% /DSC2_GRID16 /DSC2_INDEX14 /DSC2_SCENE15 /DSC2_ASSET_PREVIEW /LD src\catalog\catalog_controls.cpp "%TEMP%\catalog.res" /Fo"%TEMP%\catalog.obj" /Fe"%OUT%\bin\SC2EditorCatalog%VER%.dll" %NATIVE_LINK% /IMPLIB:"%TEMP%\catalog.lib" || exit /b 1
if "%~1"=="dll" exit /b 0
:gui
rc /nologo %RCFLAGS% /d SC2_V18 /d LAUNCHER_EXE /d FAST_EDITOR /fo "%TEMP%\gui.res" src\versions.rc || exit /b 1
%CC% src\panel.cpp "%TEMP%\gui.res" /Fo"%TEMP%\panel.obj" /Fe"%OUT%\SC2 Editor Acceleration.exe" %NATIVE_LINK% /SUBSYSTEM:WINDOWS || exit /b 1
if "%~1"=="gui" exit /b 0
:test
if defined SC2_BUILD19 (
    %CC% src\bench019.cpp /Fo"%TEMP%\bench%VER%.obj" /Fe"%OUT%\bench%VER%.exe" %NATIVE_LINK% || exit /b 1
    exit /b 0
)
%CC% src\bench.cpp /Fo"%TEMP%\bench.obj" /Fe"%OUT%\bench018.exe" %NATIVE_LINK% || exit /b 1
exit /b 0
:research
for %%F in (replay_assets018 replay_activation018 replay_tree018 replay_order018 replay018) do (
    %CC% /I"%SC2_RESEARCH%" src\catalog\%%F.cpp /Fo"%TEMP%\%%F.obj" /Fe"%OUT%\%%F.exe" || exit /b 1
)
