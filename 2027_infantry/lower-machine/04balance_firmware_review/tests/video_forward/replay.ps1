param(
    [Parameter(Mandatory=$true)][string]$InputPackets,
    [Parameter(Mandatory=$true)][string]$OutputDirectory
)
$ErrorActionPreference = 'Stop'
$inputPath = (Resolve-Path -LiteralPath $InputPackets).Path
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$outputPath = (Resolve-Path -LiteralPath $OutputDirectory).Path
$expectedHash = (Get-FileHash -LiteralPath $inputPath -Algorithm SHA256).Hash
$inputBytes = (Get-Item -LiteralPath $inputPath).Length
if ($inputBytes -eq 0 -or $inputBytes % 309 -ne 0) { throw 'Input must contain complete 309-byte frames' }
& (Join-Path $PSScriptRoot 'run.ps1') -BuildOnly
$firmwareRoot = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$executable = Join-Path $firmwareRoot 'build/video-forward-host/Release/dma_host_test.exe'
$results = @()
foreach ($chunk in @(64,1)) {
    $forwardedPath = Join-Path $outputPath "forwarded-$chunk.bin"
    if ($forwardedPath -eq $inputPath) { throw 'Output must not replace input' }
    $messages = & $executable mixed_replay $inputPath $forwardedPath $chunk 2>&1
    if ($LASTEXITCODE -ne 0) { throw "Replay failed: $messages" }
    $messages | Write-Output
    $actualHash = (Get-FileHash -LiteralPath $forwardedPath -Algorithm SHA256).Hash
    if ($actualHash -ne $expectedHash) { throw 'Forwarded bytes differ from frozen input' }
    $results += [pscustomobject]@{chunk_bytes=$chunk;output=$forwardedPath;sha256=$actualHash;messages=@($messages | ForEach-Object ToString)}
}
if ((Get-FileHash -LiteralPath $inputPath -Algorithm SHA256).Hash -ne $expectedHash) { throw 'Input changed during replay' }
[pscustomobject]@{input=$inputPath;input_bytes=$inputBytes;packets=$inputBytes/309;sha256=$expectedHash;
    mode='actual mux/forward sources with host HAL/DMA/IRQ; no hardware';runs=$results} |
    ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $outputPath 'replay-summary.json') -Encoding utf8
