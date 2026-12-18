param([string]$Checkout="sdk",[switch]$PrepareOnly)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$work=Join-Path $root '.work'
$repo=[IO.Path]::GetFullPath((Join-Path $work $Checkout))
if(-not $repo.StartsWith(($work+'\'),[StringComparison]::OrdinalIgnoreCase)){throw 'Checkout must be under .work'}
$revision='ecda0a7d777634f474ecf89a512b96b46df5f423'
$env:TEMP=Join-Path $work 'temp'
$env:TMP=$env:TEMP
New-Item $env:TEMP -ItemType Directory -Force | Out-Null
if(-not (Test-Path $repo)){
    git clone --quiet --no-checkout https://github.com/VoVanRusLvSC2/SC2EditorToolkit.git $repo
    if($LASTEXITCODE){throw 'Cannot clone Toolkit'}
    git -C $repo checkout --quiet $revision
}
if((git -C $repo rev-parse HEAD) -ne $revision){throw 'Unexpected Toolkit revision'}
$patch=Join-Path $root 'toolkit-window-start.patch'
$header=Join-Path $repo 'src/catalog_controls.h'
$source=Join-Path $root 'catalog_controls.h'
if((Test-Path $header) -and ((Get-FileHash $header).Hash -ne (Get-FileHash $source).Hash)){
    throw 'Existing catalog header differs. Use a fresh -Checkout directory.'
}
git -C $repo apply --reverse --check $patch 2>$null
if($LASTEXITCODE){
    git -C $repo apply --check $patch
    if($LASTEXITCODE){throw 'Toolkit source differs from the expected revision'}
    git -C $repo apply $patch
    if($LASTEXITCODE){throw 'Cannot apply the module-start patch'}
}
if(-not (Test-Path $header)){Copy-Item -LiteralPath $source -Destination $header}
if($PrepareOnly){return}
& (Join-Path $repo 'build.ps1') -Python (Get-Command python).Source -WithVulkan
if($LASTEXITCODE){throw 'Toolkit build failed'}
& (Join-Path $repo 'scripts\install-mpqcli.ps1')
