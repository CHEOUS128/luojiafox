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
echo 正在真实游戏逻辑中运行里程碑02的十组条件；可能需要数分钟。
echo 这里不打开房间，不连接原有对局；识别输入使用可见四角。
echo 先按现行弹丸规则运行两套镜头各10000发，再用相同旧镜头复跑旧规则10000发。
echo 这三万发区分镜头改动与物理规则效果；不保证新版镜头一定更高。
"%HIT_NODE%" tests\MilestoneHitSuite.cjs --inherit-motion --shots=100 --runs=10 --jobs=3 --seed=62001 "--output=%HIT_OUT%\current-rule" > "%HIT_OUT%\current-rule.log" 2>&1
if errorlevel 1 goto failed
"%HIT_NODE%" tests\MilestoneHitSuite.cjs --variant=baseline --shots=100 --runs=10 --jobs=3 --seed=62001 "--output=%HIT_OUT%\old-rule" > "%HIT_OUT%\old-rule.log" 2>&1
if errorlevel 1 goto failed
"%HIT_NODE%" tests\CompareHitReports.cjs "%HIT_OUT%\old-rule\baseline.jsonl" "%HIT_OUT%\current-rule\baseline.jsonl" "%HIT_OUT%\physics-comparison.json" --physics-rule-comparison > "%HIT_OUT%\physics-comparison.log" 2>&1
if errorlevel 1 goto failed
powershell.exe -NoProfile -Command "$s=Get-Content -LiteralPath (Join-Path $env:HIT_OUT 'current-rule\summary.json') -Raw | ConvertFrom-Json; $p=Get-Content -LiteralPath (Join-Path $env:HIT_OUT 'physics-comparison.json') -Raw | ConvertFrom-Json; Write-Host ('现行规则旧镜头：{0}/{1}，命中率 {2:P2}' -f $s.variants.baseline.hits,$s.variants.baseline.shots,$s.variants.baseline.hitRate); Write-Host ('现行规则本轮镜头：{0}/{1}，命中率 {2:P2}' -f $s.variants.candidate.hits,$s.variants.candidate.shots,$s.variants.candidate.hitRate); Write-Host ('同镜头物理规则效果：{0:P2} 到 {1:P2}；不算纯算法收益' -f $p.beforeRate,$p.afterRate)"
echo 完整逐发数据及条件保存在：%HIT_OUT%
pause
popd
exit /b 0
:failed
echo 验收未完成，请查看 %HIT_OUT% 中的日志，不能把此次结果记为通过。
pause
popd
exit /b 1
