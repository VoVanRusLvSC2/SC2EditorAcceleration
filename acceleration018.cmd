@echo off
setlocal
set "APP=%~dp0acceleration018.exe"
if not exist "%APP%" set "APP=L:\SC2_Acceleration\P279\0.18\cpu\native018\acceleration018.exe"
if defined SC2_V18_HOME set "APP=%SC2_V18_HOME%\acceleration018.exe"
"%APP%" %*
exit /b %errorlevel%
