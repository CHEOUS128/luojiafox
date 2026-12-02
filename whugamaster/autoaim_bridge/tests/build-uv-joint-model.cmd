@echo off
setlocal
chcp 65001 >nul
call "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\VsDevCmd.bat" -no_logo -arch=amd64
if errorlevel 1 exit /b 1
if not exist "%~dp0..\build-research-uv-joint-model" mkdir "%~dp0..\build-research-uv-joint-model"
cl /nologo /std:c++17 /O2 /EHsc /utf-8 /bigobj /I"%~dp0.." /I"%~dp0..\_deps\eigen-3.4.0" /Fo"%~dp0..\build-research-uv-joint-model\uv_joint_model_test.obj" /Fe"%~dp0..\build-research-uv-joint-model\uv_joint_model_test.exe" "%~dp0uv_joint_model_test.cpp"
if errorlevel 1 exit /b 1
"%~dp0..\build-research-uv-joint-model\uv_joint_model_test.exe"
exit /b %errorlevel%
