@echo off
setlocal
chcp 65001 >nul
if "%~1"=="" exit /b 2
set "VERIFY_OUT=%~2"
if not defined VERIFY_OUT set "VERIFY_OUT=%TEMP%\luojiafox-layout-verify"
if not exist "%VERIFY_OUT%" mkdir "%VERIFY_OUT%"
if errorlevel 1 exit /b 1
call "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\VsDevCmd.bat" -no_logo -arch=amd64
if errorlevel 1 exit /b 1
set "HANDOFF=%~dp0参赛迁回交接_20261219"
cl /nologo /std:c++17 /EHsc /utf-8 /FItuple /I"%HANDOFF%\A1\candidate\autoaim\my_lf_INF_20261025" /I"%~1\2026_infantry\autoaim\my_lf_INF_20261025" /I"%~1\Custom Terminal\whugamaster\autoaim_bridge\_deps\eigen-3.4.0" /I"C:\Users\CH\Downloads\opencv\build\include" /Fo:"%VERIFY_OUT%\slot_contract.obj" /Fe:"%VERIFY_OUT%\slot_contract.exe" "%HANDOFF%\A1\slot_contract_test.cpp"
if errorlevel 1 exit /b 1
"%VERIFY_OUT%\slot_contract.exe" > "%VERIFY_OUT%\A1-slot-current.json"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /W4 /Fo:"%VERIFY_OUT%\reference_cli.obj" /Fe:"%VERIFY_OUT%\reference_cli.exe" "%HANDOFF%\portable\reference_cli.cpp"
if errorlevel 1 exit /b 1
node "%HANDOFF%\portable\verify_reference.cjs" "%~1\Custom Terminal" "%VERIFY_OUT%\reference_cli.exe" "%VERIFY_OUT%\reference-parity.json"
exit /b %errorlevel%
