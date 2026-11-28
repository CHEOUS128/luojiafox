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
for %%T in (BodyTest GameTest SeasonTest) do (
  "%CSC%" /nologo /optimize+ /codepage:65001 /r:System.Core.dll /r:System.Web.Extensions.dll "/out:%TESTOUT%\%%T.exe" src\ArcadeBody.cs src\ArenaTerrain.cs src\Game.cs src\SeasonRules.cs tests\%%T.cs || goto failed
)
"%TESTOUT%\BodyTest.exe" || goto failed
"%TESTOUT%\GameTest.exe" "%CUP%" || goto failed
"%TESTOUT%\SeasonTest.exe" "%LEAGUE%" "%CUP%" || goto failed
del /q "%TESTOUT%\BodyTest.exe" "%TESTOUT%\GameTest.exe" "%TESTOUT%\SeasonTest.exe"
rmdir "%TESTOUT%"
popd
exit /b 0
:usage
echo Usage: tests\verify.cmd league.mesh light.mesh
:failed
popd
exit /b 1
