param([string]$DependencyRoot = (Join-Path $PSScriptRoot '_deps'), [switch]$SkipJson)
$ErrorActionPreference = 'Stop'
$dependencyRoot = [IO.Path]::GetFullPath($DependencyRoot)
function Get-DependencyHash([string]$Path) {
    $stream = [IO.File]::OpenRead($Path)
    $algorithm = [Security.Cryptography.SHA256]::Create()
    try { return [BitConverter]::ToString($algorithm.ComputeHash($stream)).Replace('-','') }
    finally { $algorithm.Dispose(); $stream.Dispose() }
}
Add-Type -AssemblyName System.IO.Compression.FileSystem
$archives = Join-Path $dependencyRoot 'archives'
New-Item -ItemType Directory -Path $archives -Force | Out-Null
$downloads = @(
    @{ Name='eigen-3.4.0.zip'; Url='https://gitlab.com/libeigen/eigen/-/archive/3.4.0/eigen-3.4.0.zip'; Sha256='EBA3F3D414D2F8CBA2919C78EC6DAAB08FC71BA2BA4AE502B7E5D4D99FC02CDA' },
    @{ Name='yaml-cpp-0.8.0.zip'; Url='https://github.com/jbeder/yaml-cpp/archive/refs/tags/0.8.0.zip'; FallbackUrl='https://codeload.github.com/jbeder/yaml-cpp/zip/refs/tags/0.8.0'; Sha256='334E80AB7B52E14C23F94E041C74BAB0742F2281AAD55F66BE2F19F4B7747071' },
    @{ Name='json-3.11.3.hpp'; Url='https://raw.githubusercontent.com/nlohmann/json/v3.11.3/single_include/nlohmann/json.hpp'; Sha256='9BEA4C8066EF4A1C206B2BE5A36302F8926F7FDC6087AF5D20B417D0CF103EA6' }
)
if ($SkipJson) { $downloads = @($downloads | Where-Object { $_.Name -ne 'json-3.11.3.hpp' }) }
foreach ($item in $downloads) {
    $destination = Join-Path $archives $item.Name
    if (-not (Test-Path -LiteralPath $destination) -or (Get-DependencyHash $destination) -ne $item.Sha256) {
        $temporary = $destination + '.' + [Guid]::NewGuid().ToString('N') + '.download'
        try {
            $downloaded = $false
            $sources = @($item.Url)
            if ($item.FallbackUrl) { $sources += $item.FallbackUrl }
            foreach ($source in $sources) {
                try {
                    if (Get-Command curl.exe -ErrorAction SilentlyContinue) {
                        & curl.exe --fail --location --retry 1 --connect-timeout 15 --max-time 120 --output $temporary $source
                        if ($LASTEXITCODE -ne 0) { throw ('Dependency download failed: ' + $item.Name) }
                    } else {
                        $ProgressPreference = 'SilentlyContinue'
                        Invoke-WebRequest -Uri $source -OutFile $temporary -UseBasicParsing -TimeoutSec 120
                    }
                    $downloaded = $true
                    break
                } catch {
                    if ($source -eq $sources[-1]) { throw }
                    Write-Output ('Primary source unavailable; trying the official archive endpoint for ' + $item.Name)
                }
            }
            if (-not $downloaded) { throw ('Dependency download failed: ' + $item.Name) }
            if ((Get-DependencyHash $temporary) -ne $item.Sha256) {
                throw ('Dependency checksum mismatch: ' + $item.Name)
            }
            Move-Item -LiteralPath $temporary -Destination $destination -Force
        } finally {
            if (Test-Path -LiteralPath $temporary) { Remove-Item -LiteralPath $temporary }
        }
    }
}
if (-not (Test-Path -LiteralPath (Join-Path $dependencyRoot 'eigen-3.4.0/Eigen/Dense'))) {
    [IO.Compression.ZipFile]::ExtractToDirectory((Join-Path $archives 'eigen-3.4.0.zip'), $dependencyRoot)
}
if (-not (Test-Path -LiteralPath (Join-Path $dependencyRoot 'yaml-cpp-0.8.0/include/yaml-cpp/yaml.h'))) {
    [IO.Compression.ZipFile]::ExtractToDirectory((Join-Path $archives 'yaml-cpp-0.8.0.zip'), $dependencyRoot)
}
if (-not $SkipJson) {
    $jsonRoot = Join-Path $dependencyRoot 'json/nlohmann'
    New-Item -ItemType Directory -Path $jsonRoot -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $archives 'json-3.11.3.hpp') -Destination (Join-Path $jsonRoot 'json.hpp') -Force
}
Write-Output 'Fixed local game-worker dependencies verified. No system packages were installed.'
