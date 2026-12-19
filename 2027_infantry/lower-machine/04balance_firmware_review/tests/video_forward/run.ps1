param([switch]$BuildOnly)
$ErrorActionPreference = 'Stop'
$firmwareRoot = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$buildPath = Join-Path $firmwareRoot 'build/video-forward-host'
$commsPath = Join-Path $firmwareRoot 'src/gimbal/application/communication'
New-Item -ItemType Directory -Path (Join-Path $buildPath 'generated') -Force | Out-Null
$irqText = Get-Content -LiteralPath (Join-Path $commsPath 'remote_control.c') -Raw -Encoding utf8
$irqStart = $irqText.IndexOf('void USART6_IRQHandler(void)')
$irqOpening = $irqText.IndexOf('{', $irqStart)
$irqDepth = 1
$irqEnd = $irqOpening + 1
while ($irqDepth -gt 0) {
    if ($irqText[$irqEnd] -eq '{') { $irqDepth++ }
    if ($irqText[$irqEnd] -eq '}') { $irqDepth-- }
    $irqEnd++
}
$irqText.Substring($irqStart, $irqEnd - $irqStart) | Set-Content -LiteralPath (Join-Path $buildPath 'generated/remote_irq_exact.inc') -Encoding utf8
$uartText = Get-Content -LiteralPath (Join-Path $firmwareRoot 'platform/stm32f407/gimbal/cubemx/Src/usart.c') -Raw
$itText = Get-Content -LiteralPath (Join-Path $firmwareRoot 'platform/stm32f407/gimbal/cubemx/Src/stm32f4xx_it.c') -Raw
$cdcText = Get-Content -LiteralPath (Join-Path $firmwareRoot 'platform/stm32f407/gimbal/cubemx/Src/usbd_cdc_if.c') -Raw
if (-not $uartText.Contains('hdma_usart6_tx.Instance = DMA2_Stream6') -or
    -not $uartText.Contains('__HAL_LINKDMA(uartHandle,hdmatx,hdma_usart6_tx)') -or
    -not $itText.Contains('HAL_DMA_IRQHandler(&hdma_usart6_tx)') -or
    -not $cdcText.Contains('usbd_cdc_receive_handle(Buf, (uint16_t)(*Len))') -or
    ([regex]::Matches($irqText, 'VideoForward_TxCompleteFromISR\(\);')).Count -ne 1) { throw 'Missing actual firmware integration hook' }
$sourceFiles = @('video_forward.c','video_forward.h','video_usb_mux.c','video_usb_mux.h','remote_control.c') | ForEach-Object { Join-Path $commsPath $_ }
$before = @($sourceFiles | Get-FileHash -Algorithm SHA256)
& cmake -S $PSScriptRoot -B $buildPath -G 'Visual Studio 17 2022' -A Win32
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed' }
& cmake --build $buildPath --config Release
if ($LASTEXITCODE -ne 0) { throw 'Host build failed' }
if (-not $BuildOnly) {
    & ctest --test-dir $buildPath -C Release --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw 'Host regression failed' }
}
$after = @($sourceFiles | Get-FileHash -Algorithm SHA256)
if (Compare-Object ($before | ForEach-Object Hash) ($after | ForEach-Object Hash)) { throw 'Source changed during validation' }
$after | Select-Object Path,Hash | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $buildPath 'source_hashes.json') -Encoding utf8
Write-Output 'PASS actual source hashes stable; host HAL/IRQ model only; no flash, device access or official-link measurement'
