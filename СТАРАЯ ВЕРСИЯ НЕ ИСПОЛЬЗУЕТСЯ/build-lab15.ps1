# Private fixture only. Give the worker its own catalog switch so the
# unmodified release DLL can run with the launcher's normal variables.
$ErrorActionPreference='Stop'
$root=Join-Path $PSScriptRoot '.work\sdk-lab15'
if(Test-Path $root){throw 'Use a fresh lab directory'}
Copy-Item -Recurse -LiteralPath (Join-Path $PSScriptRoot '..\.work\sdk-launch-v7') -Destination $root
$header=Join-Path $root 'src\catalog_controls.h'
$source=Get-Content -LiteralPath $header -Raw
if(!$source.Contains('L"SC2_ACCEL_CATALOG"')){throw 'Wrong worker version'}
$source.Replace('L"SC2_ACCEL_CATALOG"','L"SC2_LAB_BUILTIN"') | Set-Content -NoNewline -Encoding utf8 -LiteralPath $header
. (Join-Path $root 'scripts\toolchain.ps1')
Push-Location (Join-Path $root 'bin-release')
try {
    $inputs=@('src\bridge.cpp','vendor\minhook\src\buffer.c','vendor\minhook\src\hook.c','vendor\minhook\src\trampoline.c','vendor\minhook\src\hde\hde64.c') | ForEach-Object {Join-Path $root $_}
    & $compiler /nologo /utf-8 /W4 /std:c++17 /EHsc /O2 /MT /DUNICODE /D_UNICODE /LD @inputs /Fe:SC2NativeBridge.dll
    if($LASTEXITCODE){throw 'Bridge build failed'}
}finally{Pop-Location}
