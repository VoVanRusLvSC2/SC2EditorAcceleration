@echo off
setlocal
cd /d "%~dp0"
if exist "%~dp0.venv\pyvenv.cfg" if exist "%~dp0.venv\Scripts\pythonw.exe" (
  start "" "%~dp0.venv\Scripts\pythonw.exe" -X utf8 "%~dp0panel.py" %*
  exit /b
)
start "" pyw -3.13 -X utf8 "%~dp0panel.py" %*
