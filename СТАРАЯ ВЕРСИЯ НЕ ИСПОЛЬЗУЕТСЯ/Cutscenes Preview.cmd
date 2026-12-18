@echo off
setlocal
cd /d "%~dp0"
if not exist "bin\SC2EditorCatalog.dll" exit /b 1
set "SC2_V14_ASSETS=1"
start "" "SC2 Editor Acceleration.exe"
