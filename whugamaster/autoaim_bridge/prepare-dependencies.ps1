$ErrorActionPreference = 'Stop'
$bridgeRoot = $PSScriptRoot
$dependencyRoot = Join-Path $bridgeRoot '_deps'
$archives = Join-Path $dependencyRoot 'archives'
New-Item -ItemType Directory -Path $archives -Force | Out-Null
$downloads = @(
    @{ Name='eigen-3.4.0.zip'; Url='https://gitlab.com/libeigen/eigen/-/archive/3.4.0/eigen-3.4.0.zip'; Sha256='EBA3F3D414D2F8CBA2919C78EC6DAAB08FC71BA2BA4AE502B7E5D4D99FC02CDA' },
    @{ Name='yaml-cpp-0.8.0.zip'; Url='https://github.com/jbeder/yaml-cpp/archive/refs/tags/0.8.0.zip'; Sha256='334E80AB7B52E14C23F94E041C74BAB0742F2281AAD55F66BE2F19F4B7747071' },
    @{ Name='json-3.11.3.hpp'; Url='https://raw.githubusercontent.com/nlohmann/json/v3.11.3/single_include/nlohmann/json.hpp'; Sha256='9BEA4C8066EF4A1C206B2BE5A36302F8926F7FDC6087AF5D20B417D0CF103EA6' }
)
foreach ($item in $downloads) {
    $destination = Join-Path $archives $item.Name
    if (-not (Test-Path -LiteralPath $destination)) {
        Invoke-WebRequest -Uri $item.Url -OutFile $destination -UseBasicParsing
    }
    if ((Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash -ne $item.Sha256) {
        throw ('Dependency checksum mismatch: ' + $item.Name)
    }
}
if (-not (Test-Path -LiteralPath (Join-Path $dependencyRoot 'eigen-3.4.0/Eigen/Dense'))) {
    Expand-Archive -LiteralPath (Join-Path $archives 'eigen-3.4.0.zip') -DestinationPath $dependencyRoot
}
if (-not (Test-Path -LiteralPath (Join-Path $dependencyRoot 'yaml-cpp-0.8.0/include/yaml-cpp/yaml.h'))) {
    Expand-Archive -LiteralPath (Join-Path $archives 'yaml-cpp-0.8.0.zip') -DestinationPath $dependencyRoot
}
$jsonRoot = Join-Path $dependencyRoot 'json/nlohmann'
New-Item -ItemType Directory -Path $jsonRoot -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $archives 'json-3.11.3.hpp') -Destination (Join-Path $jsonRoot 'json.hpp') -Force
Write-Output 'Fixed local game-worker dependencies verified. No system packages were installed.'
