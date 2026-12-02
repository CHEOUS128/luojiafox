@echo off
setlocal
chcp 65001 >nul
call "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\VsDevCmd.bat" -no_logo -arch=amd64
if errorlevel 1 exit /b 1
if not exist "%~dp0bin" mkdir "%~dp0bin"
cl /nologo /std:c++17 /EHsc /utf-8 /FItuple /I"%~dp0candidate\autoaim\my_lf_INF_20261025" /I"%~dp0..\..\..\..\autoaim\my_lf_INF_20261025" /I"%~dp0..\..\..\autoaim_bridge\_deps\eigen-3.4.0" /I"C:\Users\CH\Downloads\opencv\build\include" /Fo"%~dp0bin\slot_contract_test.obj" /Fe"%~dp0bin\slot_contract_test.exe" "%~dp0slot_contract_test.cpp"
if errorlevel 1 exit /b 1
"%~dp0bin\slot_contract_test.exe" > "%~dp0slot-contract-result.json"
exit /b %errorlevel%
