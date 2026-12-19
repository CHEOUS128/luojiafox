@echo off
setlocal
pushd "%~dp0.." || exit /b 1
if "%~2"=="" goto usage
set "LEAGUE=%~f1"
set "CUP=%~f2"
if not exist "%LEAGUE%" goto usage
if not exist "%CUP%" goto usage
set "CSC=%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
if not exist "%CSC%" set "CSC=%WINDIR%\Microsoft.NET\Framework\v4.0.30319\csc.exe"
set "TESTOUT=%TEMP%\whuga-game-tests-%RANDOM%-%RANDOM%"
mkdir "%TESTOUT%" || goto failed
for %%T in (BodyTest GameTest SeasonTest ContactTest PingTest SpinTest CupBattleTest CupBuildingRulesTest CupFortressActivationTest CupBuildingAssetTest CupVehicleContactTest ProjectileTest HeatProtectionTest ShotTelemetryTest) do (
  "%CSC%" /nologo /optimize+ /codepage:65001 /r:System.Core.dll /r:System.Web.Extensions.dll /resource:simulation-profile.json,simulation-profile.json /resource:arena\buildings-v1.json,buildings-v1.json "/out:%TESTOUT%\%%T.exe" src\ArcadeBody.cs src\ArenaTerrain.cs src\Game.cs src\GameShotTelemetry.cs src\GameSimulation.cs src\SeasonRules.cs src\VehicleContact.cs src\GamePings.cs src\CupProps.cs src\CupBattle.cs tests\%%T.cs || goto failed
)
"%TESTOUT%\BodyTest.exe" || goto failed
"%TESTOUT%\GameTest.exe" "%CUP%" || goto failed
"%TESTOUT%\SeasonTest.exe" "%LEAGUE%" "%CUP%" || goto failed
"%TESTOUT%\ContactTest.exe" "%LEAGUE%" "%CUP%" || goto failed
"%TESTOUT%\PingTest.exe" "%LEAGUE%" "%CUP%" || goto failed
"%TESTOUT%\SpinTest.exe" "%LEAGUE%" "%CUP%" || goto failed
"%TESTOUT%\CupBattleTest.exe" "%CUP%" || goto failed
"%TESTOUT%\CupBuildingRulesTest.exe" || goto failed
"%TESTOUT%\CupFortressActivationTest.exe" "arena\game-cup-static.mesh" || goto failed
"%TESTOUT%\CupBuildingAssetTest.exe" || goto failed
"%TESTOUT%\CupVehicleContactTest.exe" || goto failed
"%TESTOUT%\ProjectileTest.exe" || goto failed
"%TESTOUT%\HeatProtectionTest.exe" || goto failed
"%TESTOUT%\ShotTelemetryTest.exe" || goto failed
where node >nul 2>nul && (node tests\DrivingEffectsTest.js || goto failed)
where node >nul 2>nul && (node tests\MatchHudParityTest.cjs || goto failed)
where node >nul 2>nul && (node tests\SeatMapTest.cjs || goto failed)
where node >nul 2>nul && (node tests\FieldPingsTest.cjs || goto failed)
where node >nul 2>nul && (node tests\ProjectileVisualTest.cjs || goto failed)
where node >nul 2>nul && (node tests\AutoAimClientTest.cjs || goto failed)
where node >nul 2>nul && (node tests\PostureAimLifecycleTest.cjs || goto failed)
where node >nul 2>nul && (node tests\AimControlTest.cjs || goto failed)
where node >nul 2>nul && (node tests\PlanRateControlTest.cjs || goto failed)
where node >nul 2>nul && (node tests\ReticleHudTest.cjs || goto failed)
where node >nul 2>nul && (node tests\AimQualityTest.cjs || goto failed)
where node >nul 2>nul && (node tests\HitBenchmarkClockTest.cjs || goto failed)
where node >nul 2>nul && (node tests\HitBenchmarkMotionTest.cjs || goto failed)
del /q "%TESTOUT%\ShotTelemetryTest.exe" "%TESTOUT%\HeatProtectionTest.exe" "%TESTOUT%\ProjectileTest.exe" "%TESTOUT%\CupBattleTest.exe" "%TESTOUT%\CupBuildingRulesTest.exe" "%TESTOUT%\CupFortressActivationTest.exe" "%TESTOUT%\CupBuildingAssetTest.exe" "%TESTOUT%\CupVehicleContactTest.exe" "%TESTOUT%\SpinTest.exe" "%TESTOUT%\ContactTest.exe" "%TESTOUT%\PingTest.exe" "%TESTOUT%\BodyTest.exe" "%TESTOUT%\GameTest.exe" "%TESTOUT%\SeasonTest.exe"
rmdir "%TESTOUT%"
popd
exit /b 0
:usage
echo Usage: tests\verify.cmd league.mesh light.mesh
:failed
popd
exit /b 1
