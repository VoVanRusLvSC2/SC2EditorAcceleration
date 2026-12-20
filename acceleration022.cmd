@echo off
setlocal
if not defined SC2_V22_HOME set "SC2_V22_HOME=L:\SC2_Acceleration\P279\0.22\preview"
"%SC2_V22_HOME%\acceleration022.exe" %*
exit /b %errorlevel%
