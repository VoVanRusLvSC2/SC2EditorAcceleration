@echo off
setlocal
if not defined SC2_V19_HOME set "SC2_V19_HOME=L:\SC2_Acceleration\P279\0.19\preview-fill"
set "SC2_V18_HOME=%SC2_V19_HOME%"
set "SC2_BUILD19=1"
call "%~dp0native.cmd" %*
exit /b %errorlevel%
