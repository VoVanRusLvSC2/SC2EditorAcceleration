@echo off
cd /d "%~dp0"
start "" ".venv\Scripts\pythonw.exe" -X utf8 compare_windows.py --cutscenes
