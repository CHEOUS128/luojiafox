@echo off
setlocal
chcp 65001 >nul
call "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\VsDevCmd.bat" -no_logo -arch=amd64
set VSLANG=1033
if errorlevel 1 exit /b 1
set "GAME_RUNTIME=%~dp0bin"
if not "%~1"=="" set "GAME_RUNTIME=%~f1"
cmake -S "%~dp0." -B "%~dp0build-stage" -G Ninja -DCMAKE_BUILD_TYPE=Release "-DAUTOAIM_ROOT=%~dp0vendor/luojiafox_autoaim" "-DGAME_RUNTIME_DIR=%GAME_RUNTIME%"
if errorlevel 1 exit /b 1
cmake --build "%~dp0build-stage" --target whuga-autoaim-game -j 2
if errorlevel 1 exit /b 1
powershell.exe -ExecutionPolicy Bypass -File "%~dp0record-build.ps1" -BinDirectory "%GAME_RUNTIME%" -BuildDirectory "%~dp0build-stage"
exit /b %errorlevel%
