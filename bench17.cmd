@echo off
setlocal
if not defined SC2_V17_HOME set "SC2_V17_HOME=L:\SC2_Acceleration\P279\stable"
"%~dp0.venv\Scripts\python.exe" -X utf8 -B "%~dp0bench17.py" %*
exit /b %errorlevel%
