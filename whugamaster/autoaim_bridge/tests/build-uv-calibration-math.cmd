@echo off
setlocal
chcp 65001 >nul
call "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\VsDevCmd.bat" -no_logo -arch=amd64
if errorlevel 1 exit /b 1
set VSLANG=1033
set "OPENCV_BUILD=C:\Users\CH\Downloads\opencv\build"
set "PATH=%OPENCV_BUILD%\x64\vc16\bin;%PATH%"
if not exist "%~dp0..\build-research-uv-calibration-math" mkdir "%~dp0..\build-research-uv-calibration-math"
cl /nologo /std:c++17 /O2 /MD /EHsc /utf-8 /bigobj /I"%~dp0.." /I"%~dp0..\_deps\eigen-3.4.0" /I"%OPENCV_BUILD%\include" /Fo"%~dp0..\build-research-uv-calibration-math\uv_calibration_math_test.obj" /Fe"%~dp0..\build-research-uv-calibration-math\uv_calibration_math_test.exe" "%~dp0uv_calibration_math_test.cpp" /link /LIBPATH:"%OPENCV_BUILD%\x64\vc16\lib" opencv_world4120.lib
if errorlevel 1 exit /b 1
"%~dp0..\build-research-uv-calibration-math\uv_calibration_math_test.exe" "%~dp0..\..\..\autoaim\my_lf_INF_20261025\configs\standard3.yaml"
exit /b %errorlevel%
