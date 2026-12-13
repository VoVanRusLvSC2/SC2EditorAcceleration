@echo off
setlocal
cd /d "%~dp0"
rem Only the private lab receives experimental label and capture policies.
call compile-v10.cmd "." "bench_v11_branches.cpp" branches11 || exit /b 1
call compile-v10.cmd "." "bench_v11_branches.cpp" hidden11 26974270 || exit /b 1
call compile-v10.cmd "." "bench_v11_branches.cpp" cached11 26974463 || exit /b 1
call compile-v10.cmd "." "bench_v11_branches.cpp" blocks11 26975038 || exit /b 1
