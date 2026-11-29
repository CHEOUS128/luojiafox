@echo off
setlocal
chcp 65001 >nul
call "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\VsDevCmd.bat" -no_logo -arch=amd64
if errorlevel 1 exit /b 1
cmake --build "%~dp0..\build-stage" --target whuga-core-quality-test -j 2
if errorlevel 1 exit /b 1
"%~dp0..\build-stage\whuga-core-quality-test.exe"
if errorlevel 1 exit /b 1
cmake --build "%~dp0..\build-stage" --target whuga-probability-mapping-test -j 2
if errorlevel 1 exit /b 1
"%~dp0..\build-stage\whuga-probability-mapping-test.exe"
exit /b %errorlevel%
