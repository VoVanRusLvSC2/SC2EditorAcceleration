@echo off
setlocal
if not defined SC2_V23_HOME set "SC2_V23_HOME=L:\SC2_Acceleration\P279\0.23\preview"
"%SC2_V23_HOME%\acceleration023.exe" %*
exit /b %errorlevel%
