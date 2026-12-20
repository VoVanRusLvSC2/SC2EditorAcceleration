@echo off
setlocal
if not defined SC2_V23_HOME set "SC2_V23_HOME=L:\SC2_Acceleration\P279\0.23\preview"
set "SC2_V18_HOME=%SC2_V23_HOME%"
set "SC2_BUILD19=1"
set "SC2_BUILD20=1"
set "SC2_BUILD21=1"
set "SC2_BUILD22=1"
set "SC2_BUILD23=1"
call "%~dp0native.cmd" %*
exit /b %errorlevel%
