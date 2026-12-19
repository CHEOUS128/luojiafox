@echo off
setlocal
chcp 65001 >nul
call "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\VsDevCmd.bat" -no_logo -arch=amd64
if errorlevel 1 exit /b 1
set VSLANG=1033
set "RESEARCH_RUNTIME=%~dp0bin-research-intercept-next"
if not "%~1"=="" set "RESEARCH_RUNTIME=%~f1"
cmake -S "%~dp0." -B "%~dp0build-research-intercept" -G Ninja -DCMAKE_BUILD_TYPE=Release -DWHUGA_RESEARCH_INTERCEPT=ON -DWHUGA_RESEARCH_GEOMETRY=OFF -DWHUGA_RESEARCH_MEASUREMENT=OFF "-DGAME_RUNTIME_DIR=%RESEARCH_RUNTIME%"
if errorlevel 1 exit /b 1
cmake --build "%~dp0build-research-intercept" --target whuga-autoaim-game whuga-intercept-model-test -j 2
exit /b %errorlevel%
