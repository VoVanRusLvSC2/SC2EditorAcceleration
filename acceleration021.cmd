@echo off
setlocal
if not defined SC2_V21_HOME set "SC2_V21_HOME=L:\SC2_Acceleration\P279\0.21\preview"
"%SC2_V21_HOME%\acceleration021.exe" %*
exit /b %errorlevel%
