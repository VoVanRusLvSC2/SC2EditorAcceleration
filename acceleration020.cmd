@echo off
setlocal
if not defined SC2_V20_HOME set "SC2_V20_HOME=L:\SC2_Acceleration\P279\0.20\preview"
"%SC2_V20_HOME%\acceleration020.exe" %*
exit /b %errorlevel%
