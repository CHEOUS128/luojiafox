@echo off
setlocal
chcp 65001 >nul
pushd "%~dp0" || exit /b 1
set "HIT_NODE="
for /f "delims=" %%N in ('where node 2^>nul') do if not defined HIT_NODE set "HIT_NODE=%%N"
if not defined HIT_NODE for /f "delims=" %%N in ('powershell.exe -NoProfile -Command "(Get-AppxPackage -Name OpenAI.CodexPrimaryRuntime*).InstallLocation"') do if exist "%%N\dependencies\node\bin\node.exe" set "HIT_NODE=%%N\dependencies\node\bin\node.exe"
if not defined HIT_NODE (
  echo 本机需要 Node.js 才能运行开发验收；日常开房和队友浏览器不需要。
  pause
  popd
  exit /b 1
)
set "HIT_OUT=%LOCALAPPDATA%\luojiafox\whugamaster\hit-acceptance-%RANDOM%-%RANDOM%"
mkdir "%HIT_OUT%" || goto failed
echo 正在真实游戏逻辑中各发出1000颗虚拟弹丸，对比相同的全速往返轨迹。
echo 这里不打开房间，不连接原有对局；识别输入使用可见四角。
"%HIT_NODE%" tests\HitRateBenchmark.cjs --tracking=baseline --no-motion-gate --controller-file=tests\fixtures\aim-control-v4.cjs --motion=fullspeed-reversal --distance=5 --shots=100 --runs=10 --seed=4001 --split=test "--directory=%HIT_OUT%\baseline" "--report=%HIT_OUT%\baseline.json" "--jsonl=%HIT_OUT%\baseline.jsonl" > "%HIT_OUT%\baseline.log" 2>&1
if errorlevel 1 goto failed
"%HIT_NODE%" tests\HitRateBenchmark.cjs --tracking=baseline --motion-gate --controller-file=web\aim-control.js --motion=fullspeed-reversal --distance=5 --shots=100 --runs=10 --seed=4001 --split=test "--directory=%HIT_OUT%\candidate" "--report=%HIT_OUT%\candidate.json" "--jsonl=%HIT_OUT%\candidate.jsonl" > "%HIT_OUT%\candidate.log" 2>&1
if errorlevel 1 goto failed
powershell.exe -NoProfile -Command "$a=Get-Content -LiteralPath (Join-Path $env:HIT_OUT 'baseline.json') -Raw | ConvertFrom-Json; $b=Get-Content -LiteralPath (Join-Path $env:HIT_OUT 'candidate.json') -Raw | ConvertFrom-Json; Write-Host ('旧跟踪/旧镜头：{0}/{1}，命中率 {2:P1}' -f $a.hits,$a.totalShots,$a.hitRate); Write-Host ('本轮版本：{0}/{1}，命中率 {2:P1}' -f $b.hits,$b.totalShots,$b.hitRate)"
echo 完整逐发数据及条件保存在：%HIT_OUT%
pause
popd
exit /b 0
:failed
echo 验收未完成，请查看 %HIT_OUT% 中的日志，不能把此次结果记为通过。
pause
popd
exit /b 1
