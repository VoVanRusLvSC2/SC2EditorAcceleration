@echo off
setlocal
if not defined SC2_V19_HOME set "SC2_V19_HOME=L:\SC2_Acceleration\P279\0.19\preview-walk"
"%SC2_V19_HOME%\acceleration019.exe" %*
exit /b %errorlevel%
