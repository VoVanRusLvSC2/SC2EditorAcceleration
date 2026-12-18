@echo off
setlocal
set "SC2_V11_FIRST_OPEN=1"
if "%~1"=="" (
  start "" "%~dp0SC2 Editor Acceleration.exe"
) else (
  start "" "%~dp0SC2 Editor Acceleration.exe" "%~f1"
)
