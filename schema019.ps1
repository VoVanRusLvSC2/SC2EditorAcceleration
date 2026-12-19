# Restore immutable P1005 test inputs from local research history.
param(
    [string]$Repository = 'E:\SK2\Decompilator Blizzards\IDA\SC2Editor-RecoveredCpp',
    [string]$Destination = 'L:\SC2_Acceleration\P279\0.19'
)
$ErrorActionPreference = 'Stop'
$versions = [ordered]@{
    '983a694e' = 'fc0f5abd0128226f4a6fc6570ad041ba868bbbc8a885183a1669de0a7e32c80b'
    'ff3a6b4d' = '1fc496dae45c45f74bdf53c1e80b15eb8020cd1804f7d934e403aa65f50b91da'
}
$null = [IO.Directory]::CreateDirectory($Destination)
foreach ($version in $versions.Keys) {
    $target = Join-Path $Destination "schema-$version.csv"
    if (Test-Path -LiteralPath $target) {
        if ((Get-FileHash -LiteralPath $target).Hash -ne $versions[$version]) {
            throw "Unexpected snapshot in $target. Select a separate destination."
        }
        Write-Output "Verified $target"
        continue
    }
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = 'git.exe'
    $start.WorkingDirectory = $Repository
    $start.Arguments = "show $version" + ':Reports/P994-P1005/SCHEMA_FIELDS.csv'
    $start.CreateNoWindow = $true
    $start.UseShellExecute = $false
    $start.RedirectStandardOutput = $true
    $process = [Diagnostics.Process]::Start($start)
    $snapshot = [IO.MemoryStream]::new()
    try {
        $process.StandardOutput.BaseStream.CopyTo($snapshot)
        $process.WaitForExit()
        $snapshot.Position = 0
        if ($process.ExitCode -ne 0 -or (Get-FileHash -InputStream $snapshot).Hash -ne $versions[$version]) {
            throw "Cannot verify local snapshot $version"
        }
        $file = [IO.File]::Open($target, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
        try {
            $snapshot.WriteTo($file)
            $file.Flush($true)
        } finally { $file.Dispose() }
        Write-Output "Restored $target"
    } finally {
        $snapshot.Dispose()
        $process.Dispose()
    }
}
