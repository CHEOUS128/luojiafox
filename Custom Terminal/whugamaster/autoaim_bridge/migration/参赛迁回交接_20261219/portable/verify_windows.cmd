@echo off
setlocal
if "%~1"=="" exit /b 2
call "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\VsDevCmd.bat" -no_logo -arch=amd64
if errorlevel 1 exit /b 1
pushd "%~dp0" || exit /b 1
if not exist "..\_verify" mkdir "..\_verify"
cl /nologo /std:c++17 /EHsc /utf-8 /W4 /Fo:"..\_verify\reference_cli.obj" /Fe:"..\_verify\reference_cli.exe" reference_cli.cpp
if errorlevel 1 goto failed
node verify_reference.cjs "%~1" "..\_verify\reference_cli.exe" "..\_verify\reference-parity.json"
if errorlevel 1 goto failed
popd
exit /b 0
:failed
popd
exit /b 1
