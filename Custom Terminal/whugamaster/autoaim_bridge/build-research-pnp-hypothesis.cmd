@echo off
setlocal
chcp 65001 >nul
call "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\VsDevCmd.bat" -no_logo -arch=amd64
if errorlevel 1 exit /b 1
set VSLANG=1033
cmake -S "%~dp0." -B "%~dp0build-research-pnp-hypothesis" -G Ninja -DCMAKE_BUILD_TYPE=Release -DWHUGA_RESEARCH_PNP_HYPOTHESIS=ON -DWHUGA_RESEARCH_OBSERVATION=OFF -DWHUGA_RESEARCH_UV=OFF -DWHUGA_RESEARCH_UV_IMM=OFF -DWHUGA_RESEARCH_GEOMETRY=OFF -DWHUGA_RESEARCH_INTERCEPT=OFF -DWHUGA_RESEARCH_MEASUREMENT=OFF "-DGAME_RUNTIME_DIR=%~dp0bin-research-pnp-hypothesis"
if errorlevel 1 exit /b 1
cmake --build "%~dp0build-research-pnp-hypothesis" --target whuga-autoaim-game -j 2
exit /b %errorlevel%
