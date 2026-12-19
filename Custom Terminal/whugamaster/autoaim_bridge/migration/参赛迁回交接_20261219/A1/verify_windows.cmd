@echo off
setlocal
if "%~1"=="" exit /b 2
call "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\VsDevCmd.bat" -no_logo -arch=amd64
if errorlevel 1 exit /b 1
pushd "%~dp0" || exit /b 1
if not exist "..\_verify" mkdir "..\_verify"
cl /nologo /std:c++17 /EHsc /utf-8 /FItuple /I"candidate\autoaim\my_lf_INF_20261025" /I"%~1\autoaim\my_lf_INF_20261025" /I"%~1\whugamaster\autoaim_bridge\_deps\eigen-3.4.0" /I"C:\Users\CH\Downloads\opencv\build\include" /Fo:"..\_verify\slot_contract.obj" /Fe:"..\_verify\slot_contract.exe" slot_contract_test.cpp
if errorlevel 1 goto failed
"..\_verify\slot_contract.exe" > "..\_verify\A1-slot-current.json"
if errorlevel 1 goto failed
popd
exit /b 0
:failed
popd
exit /b 1
