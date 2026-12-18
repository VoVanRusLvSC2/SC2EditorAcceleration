@echo off
setlocal
cd /d "%~dp0"
if not defined SC2_V18_HOME set "SC2_V18_HOME=L:\SC2_Acceleration\P279\0.18"
set "SC2_V17_HOME=%SC2_V18_HOME%"
call build17.cmd opening018 || exit /b 1
set "SC2_V18_READS=1"
set "SC2_V18_FONT=1"
"%SC2_V18_HOME%\bin\test_grid16.exe" || exit /b 1
"%SC2_V18_HOME%\bin\test_scene15.exe" || exit /b 1
