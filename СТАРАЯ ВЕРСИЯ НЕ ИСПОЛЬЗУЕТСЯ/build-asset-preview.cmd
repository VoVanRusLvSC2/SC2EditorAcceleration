@echo off
setlocal
cd /d "%~dp0"
for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist bin mkdir bin
cl /nologo /utf-8 /std:c++17 /EHsc /O2 /MT /W4 /DUNICODE /D_UNICODE /DSC2_ASSET_PREVIEW /LD catalog_controls.cpp /Fobin\preview.obj /Febin\SC2AssetPreview.dll /link user32.lib comctl32.lib gdi32.lib || exit /b 1
