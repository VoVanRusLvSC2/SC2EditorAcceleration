@echo off
"%~dp0.venv\Scripts\python.exe" -X utf8 -B "%~dp0bench17.py" %*
exit /b %errorlevel%
