param([string]$Source="sdk")
$ErrorActionPreference="Stop"
$root=$PSScriptRoot
$relative="check-"+[guid]::NewGuid().ToString("N")
$work=Join-Path $root ".work"
$check=Join-Path $work $relative
$prepare=Join-Path $root "setup-window-toolkit.ps1"
$revision='ecda0a7d777634f474ecf89a512b96b46df5f423'
function New-ToolkitFixture([string]$Name,[string]$Commit) {
    $target=Join-Path $check $Name
    git clone --quiet --local --no-checkout (Join-Path $work $Source) $target
    if($LASTEXITCODE){throw "Local Toolkit clone failed"}
    git -C $target checkout --quiet $Commit
    if($LASTEXITCODE){throw "Fixture revision unavailable"}
}
function Test-ToolkitRefusal([string]$Name,[string]$File,[string]$Expected) {
    $path=Join-Path (Join-Path $check $Name) $File
    Add-Content -LiteralPath $path -Value '// local test edit'
    $hash=(Get-FileHash -LiteralPath $path).Hash
    try {
        & $prepare -Checkout "$relative/$Name" -PrepareOnly
        throw "Unexpected acceptance"
    } catch {
        if($_.Exception.Message -notlike "*$Expected*"){throw}
    }
    if((Get-FileHash -LiteralPath $path).Hash -ne $hash){throw "Local edit changed"}
    Write-Output "preserved $Name $File"
}
Write-Output $check
New-ToolkitFixture clean $revision
& $prepare -Checkout "$relative/clean" -PrepareOnly
$graphics=(Get-FileHash "$check/clean/src/graphics_bridge.cpp").Hash
if($graphics -ne '0ac2eb56ba61c13aa8377c336dc45cfaf71c64d22f5927964003fa5a94a2dd5a'){throw "Unexpected patched graphics source"}
& $prepare -Checkout "$relative/clean" -PrepareOnly
git -C "$check/clean" apply --reverse --check "$root/toolkit-window-start.patch"
if($LASTEXITCODE -or (Get-FileHash "$check/clean/src/graphics_bridge.cpp").Hash -ne $graphics){throw "Second run failed"}
Write-Output "clean and repeated patch OK"
Test-ToolkitRefusal clean "src/catalog_controls.h" "Existing catalog header differs"
New-ToolkitFixture wrong $revision
# A private commit using the complete local tree works even for a filtered SDK clone.
$wrong=Join-Path $check 'wrong'
$other=git -C $wrong -c user.name=Fixture -c user.email=fixture@example.invalid commit-tree 'HEAD^{tree}' -p HEAD -m 'Compatibility test'
if($LASTEXITCODE -or -not $other -or $other -eq $revision){throw 'Cannot prepare incompatible revision'}
git -C $wrong checkout --quiet --detach $other
if($LASTEXITCODE -or (git -C $wrong rev-parse HEAD) -ne $other){throw 'Revision switch failed'}
Test-ToolkitRefusal wrong "src/graphics_bridge.cpp" "Unexpected Toolkit revision"
Write-Output "OK"
