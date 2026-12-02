param([string]$Archive)
$ErrorActionPreference = 'Stop'
$taskRoot = Split-Path -Parent $PSScriptRoot
$manifestPath = Join-Path $taskRoot 'runtime-package.json'
if (!(Test-Path -LiteralPath $manifestPath)) { throw 'runtime-package.json is missing. Pull the complete whugamaster branch.' }
$runtimePackage = Get-Content -LiteralPath $manifestPath -Raw -Encoding UTF8 | ConvertFrom-Json
if (!$Archive) {
    Add-Type -AssemblyName System.Windows.Forms
    $picker = New-Object System.Windows.Forms.OpenFileDialog
    $picker.Title = 'Select the whugamaster ZIP received from your teammate'
    $picker.Filter = 'whugamaster runtime package (*.zip)|*.zip'
    $picker.FileName = [string]$runtimePackage.fileName
    if ($picker.ShowDialog() -ne [System.Windows.Forms.DialogResult]::OK) { Write-Host 'Cancelled; no files changed.'; exit 0 }
    $Archive = $picker.FileName
    $picker.Dispose()
}
$Archive = (Resolve-Path -LiteralPath $Archive).Path
if ((Get-FileHash -LiteralPath $Archive -Algorithm SHA256).Hash.ToLowerInvariant() -ne $runtimePackage.sha256) {
    throw 'The selected ZIP does not match this source version. Obtain the matching QQ package; nothing was installed.'
}
$taskCache = Join-Path $env:LOCALAPPDATA 'luojiafox\whugamaster\package-imports'
New-Item -ItemType Directory -Force -Path $taskCache | Out-Null
$taskExtract = Join-Path $taskCache ('extract-' + [Guid]::NewGuid().ToString('N'))
try {
    Expand-Archive -LiteralPath $Archive -DestinationPath $taskExtract
    $package = Join-Path $taskExtract 'whugamaster'
    $records = (Get-Content -LiteralPath (Join-Path $package 'package-manifest.json') -Raw -Encoding UTF8 | ConvertFrom-Json).files
    $install = @($records | Where-Object { [string]$_.path -match '^(arena/[^/]+\.(mesh|json|md)|autoaim_bridge/bin/[^/]+\.dll)$' })
    foreach ($required in @('arena/buildings-v1.json', 'arena/game-cup-static.mesh', 'arena/light.mesh', 'arena/league.mesh')) {
        if ($required -notin $install.path) { throw ('Required resource missing from package: ' + $required) }
    }
    # Verify every selected resource before copying any into the checkout.
    foreach ($record in $install) {
        $source = Join-Path $package ([string]$record.path)
        if ((Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash.ToLowerInvariant() -ne $record.sha256) { throw ('Package file checksum mismatch: ' + $record.path) }
    }
    foreach ($record in $install) {
        $source = Join-Path $package ([string]$record.path)
        $destination = Join-Path $taskRoot ([string]$record.path)
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $destination) | Out-Null
        Copy-Item -LiteralPath $source -Destination $destination -Force
    }
    Write-Host ('Imported {0} resource and library files from the local QQ package.' -f $install.Count)
    Write-Host 'Ready. Open whugamaster.exe. Source files and the EXE were not replaced. No download or upload was performed.'
} finally {
    if (Test-Path -LiteralPath $taskExtract) {
        $resolved = (Resolve-Path -LiteralPath $taskExtract).Path
        $cacheResolved = (Resolve-Path -LiteralPath $taskCache).Path.TrimEnd('\') + '\'
        if (!$resolved.StartsWith($cacheResolved, [StringComparison]::OrdinalIgnoreCase)) { throw 'Refusing to remove an extraction directory outside the task cache.' }
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
