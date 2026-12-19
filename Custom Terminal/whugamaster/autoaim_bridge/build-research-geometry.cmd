@echo off
setlocal
chcp 65001 >nul
call "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\VsDevCmd.bat" -no_logo -arch=amd64
if errorlevel 1 exit /b 1
set VSLANG=1033
set "GEOMETRY_RUNTIME=%~dp0bin-research-geometry"
if not "%~1"=="" set "GEOMETRY_RUNTIME=%~f1"
cmake -S "%~dp0." -B "%~dp0build-research-geometry" -G Ninja -DCMAKE_BUILD_TYPE=Release -DWHUGA_RESEARCH_GEOMETRY=ON -DWHUGA_RESEARCH_INTERCEPT=OFF "-DGAME_RUNTIME_DIR=%GEOMETRY_RUNTIME%"
if errorlevel 1 exit /b 1
cmake --build "%~dp0build-research-geometry" --target whuga-autoaim-game -j 2
exit /b %errorlevel%
