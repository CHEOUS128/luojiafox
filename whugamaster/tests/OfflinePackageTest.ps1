param(
    [Parameter(Mandatory=$true)][string]$Archive,
    [Parameter(Mandatory=$true)][string]$OutputDirectory,
    [string]$Node = 'node',
    [int]$Port = 47864
)
$ErrorActionPreference = 'Stop'
$sourceGame = Split-Path -Parent $PSScriptRoot
$Archive = (Resolve-Path -LiteralPath $Archive).Path
if (Test-Path -LiteralPath $OutputDirectory) { throw 'Use a new output directory; existing evidence is never removed.' }
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$OutputDirectory = (Resolve-Path -LiteralPath $OutputDirectory).Path
$archiveHash = (Get-FileHash -LiteralPath $Archive -Algorithm SHA256).Hash.ToLowerInvariant()
$pinnedManifest = Join-Path $sourceGame 'runtime-package.json'
$pinned = Get-Content -LiteralPath $pinnedManifest -Raw -Encoding UTF8 | ConvertFrom-Json
if ($pinned.sha256 -ne $archiveHash) { throw 'The real source-checkout manifest does not pin this QQ package.' }
Expand-Archive -LiteralPath $Archive -DestinationPath (Join-Path $OutputDirectory 'unpacked')
$packageRoot = Join-Path $OutputDirectory 'unpacked\whugamaster'
$manifest = Get-Content -LiteralPath (Join-Path $packageRoot 'package-manifest.json') -Raw -Encoding UTF8 | ConvertFrom-Json
foreach ($item in $manifest.files) {
    $file = Get-Item -LiteralPath (Join-Path $packageRoot $item.path)
    if ($file.Length -ne $item.bytes -or (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant() -ne $item.sha256) {
        throw ('Package content mismatch: ' + $item.path)
    }
}
$criticalFiles = @('whugamaster.exe', 'arena/buildings-v1.json', 'arena/game-cup-static.mesh', 'autoaim_bridge/bin/whuga-autoaim-game.exe')
foreach ($relative in $criticalFiles) {
    if ((Get-FileHash -LiteralPath (Join-Path $sourceGame $relative)).Hash -ne (Get-FileHash -LiteralPath (Join-Path $packageRoot $relative)).Hash) {
        throw ('Packaged runtime differs from the verified working copy: ' + $relative)
    }
}
$rooms = @()
foreach ($mode in @('outpost','league','duel')) {
    $roomProcess = $null
    try {
        if (Get-NetTCPConnection -LocalPort $Port -State Listen -ErrorAction SilentlyContinue) { throw ('Test port is already occupied: ' + $Port) }
        $seats = if ($mode -eq 'league') { '4' } else { '2' }
        $roomProcess = Start-Process -FilePath (Join-Path $packageRoot 'whugamaster.exe') -ArgumentList @('--serve','--port',"$Port",'--mode',$mode,'--seats',$seats) -WorkingDirectory $packageRoot -WindowStyle Hidden -PassThru
        $url = 'http://127.0.0.1:' + $Port
        $deadline = [DateTime]::UtcNow.AddSeconds(30)
        $info = $null
        do {
            if ($roomProcess.HasExited) { throw ('Packaged host exited: ' + $mode) }
            try { $info = Invoke-RestMethod -Uri ($url + '/api/info') -TimeoutSec 2 } catch { Start-Sleep -Milliseconds 200 }
        } while (!$info -and [DateTime]::UtcNow -lt $deadline)
        if (!$info -or $info.mode -ne $mode) { throw ('Packaged room was not ready: ' + $mode) }
        $listener = Get-NetTCPConnection -LocalPort $Port -State Listen -ErrorAction Stop
        if ($roomProcess.HasExited -or @($listener | Where-Object OwningProcess -ne $roomProcess.Id).Count) { throw 'The responding room is not the packaged process launched by this test.' }
        if ($mode -eq 'outpost') {
            & $Node (Join-Path $PSScriptRoot 'BuildingBrowserSmoke.cjs') $url (Join-Path $OutputDirectory 'browser')
            if ($LASTEXITCODE -ne 0) { throw 'Packaged normal page / existing worker smoke failed.' }
        }
        $rooms += [pscustomobject]@{mode=$mode;passed=$true;seats=$info.room.seats;browserAndWorkerChecked=($mode -eq 'outpost')}
    } finally {
        if ($roomProcess) {
            if (!$roomProcess.HasExited) { Stop-Process -Id $roomProcess.Id }
            $roomProcess.Dispose()
        }
    }
    $Port++
}
# Exercise source-checkout resource import separately. It may copy only assets
# and DLLs, never the source sentinel or the existing host executable.
$importRoot = Join-Path $OutputDirectory 'source-import'
New-Item -ItemType Directory -Path (Join-Path $importRoot 'tools') -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $sourceGame 'tools\prepare_runtime.ps1') -Destination (Join-Path $importRoot 'tools\prepare_runtime.ps1')
Copy-Item -LiteralPath (Join-Path $sourceGame 'whugamaster.exe') -Destination (Join-Path $importRoot 'whugamaster.exe')
[IO.File]::WriteAllText((Join-Path $importRoot 'source-sentinel.txt'),'source files must remain unchanged')
Copy-Item -LiteralPath $pinnedManifest -Destination (Join-Path $importRoot 'runtime-package.json')
& powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $importRoot 'tools\prepare_runtime.ps1') -Archive $Archive
if ($LASTEXITCODE -ne 0) { throw 'Local QQ package resource import failed.' }
if ([IO.File]::ReadAllText((Join-Path $importRoot 'source-sentinel.txt')) -ne 'source files must remain unchanged') { throw 'Importer changed the source sentinel.' }
foreach ($relative in $criticalFiles) {
    if ($relative -eq 'autoaim_bridge/bin/whuga-autoaim-game.exe') {
        if (Test-Path -LiteralPath (Join-Path $importRoot $relative)) { throw 'Importer unexpectedly copied a worker EXE.' }
        continue
    }
    if ((Get-FileHash -LiteralPath (Join-Path $sourceGame $relative)).Hash -ne (Get-FileHash -LiteralPath (Join-Path $importRoot $relative)).Hash) { throw ('Imported resource mismatch: ' + $relative) }
}
$result = [ordered]@{passed=$true;archive=$Archive;sha256=$archiveHash;bytes=(Get-Item -LiteralPath $Archive).Length;manifestFilesVerified=$manifest.files.Count;runtimeCriticalFilesMatch=$true;rooms=$rooms;sourceImportPassed=$true;headless=$true;freshDirectory=$packageRoot;crossComputerTested=$false;cleanOperatingSystemTested=$false;note='Two local browser seats; packaged normal R worker startup/response only, no new accuracy experiment. No visible desktop automation.'}
$result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $OutputDirectory 'package-test.json') -Encoding UTF8
$result | ConvertTo-Json -Depth 8
