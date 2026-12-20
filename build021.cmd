@echo off
setlocal
if not defined SC2_V21_HOME set "SC2_V21_HOME=L:\SC2_Acceleration\P279\0.21\preview"
set "SC2_V18_HOME=%SC2_V21_HOME%"
set "SC2_BUILD19=1"
set "SC2_BUILD20=1"
set "SC2_BUILD21=1"
call "%~dp0native.cmd" %*
exit /b %errorlevel%
