@echo off
setlocal
cd /d "%~dp0"
if not exist "bin\SC2AssetPreview.dll" exit /b 1
set "SC2_ASSET_PREVIEW=1"
start "" "SC2 Editor Acceleration.exe"
