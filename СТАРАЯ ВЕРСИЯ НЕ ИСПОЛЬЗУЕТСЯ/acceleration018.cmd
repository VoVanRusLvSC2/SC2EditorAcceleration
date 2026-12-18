@echo off
setlocal
"%~dp0.venv\Scripts\python.exe" -X utf8 -B "%~dp0acceleration018.py" %*
exit /b %errorlevel%
