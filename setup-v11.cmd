@echo off
setlocal
cd /d "%~dp0"
set "ENV=%~dp0.venv"
if exist "%ENV%\Scripts\python.exe" goto verify
py -3.13 -c "import struct,tkinter; assert struct.calcsize('P')==8" || exit /b 1
py -3.13 -m venv "%ENV%" || exit /b 1
:verify
"%ENV%\Scripts\python.exe" -c "import sys,tkinter; assert sys.version_info[:2]==(3,13) and sys.maxsize>2**32 and sys.prefix!=sys.base_prefix" || exit /b 1
"%ENV%\Scripts\python.exe" -m pip --disable-pip-version-check install --only-binary=:all: -r "%~dp0requirements.txt" || exit /b 1
"%ENV%\Scripts\python.exe" -B -X utf8 -c "import tkinter,win32gui,win32job,comtypes,PIL;print('Python 3.13 x64 ready')"
exit /b %errorlevel%
