@echo off
setlocal
"%~dp0.venv\Scripts\python.exe" -X utf8 -B "%~dp0bench018.py" %*
exit /b %errorlevel%
