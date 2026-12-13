@echo off
setlocal
cd /d "%~dp0"
if "%~1"=="" exit /b 2
set "SRC=%~f1"
if not exist "%SRC%\src\StormLib.h" exit /b 3
if not exist "%SRC%\LICENSE" exit /b 3
for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
if not defined VSROOT exit /b 4
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "OUT=%~dp0.work\archive-x64"
cmake -G Ninja -S "%SRC%" -B "%OUT%" -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON -DSTORM_UNICODE=ON -DSTORM_USE_BUNDLED_LIBRARIES=ON -DSTORM_BUILD_TESTS=OFF -DSTORM_SKIP_INSTALL=ON -DCMAKE_SHARED_LINKER_FLAGS_RELEASE="/INCREMENTAL:NO /Brepro" || exit /b 1
cmake --build "%OUT%" --parallel 4 || exit /b 1
if not exist "%OUT%\StormLib.dll" exit /b 5
echo Built .work\archive-x64\StormLib.dll
