@echo off
setlocal
chcp 65001 >nul
if not defined VSCMD_VER call "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\VsDevCmd.bat" -no_logo -arch=amd64
if errorlevel 1 exit /b 1
set "BUILD=%TEMP%\luojiafox-2027-host-checks"
if not "%~1"=="" set "BUILD=%~1"
set "OPENCV_BUILD=%OPENCV_ROOT%"
if not defined OPENCV_BUILD set "OPENCV_BUILD=%OpenCV_DIR%"
if not "%~2"=="" set "OPENCV_BUILD=%~2"
if not defined OPENCV_BUILD if exist "%USERPROFILE%\Downloads\opencv\build\OpenCVConfig.cmake" set "OPENCV_BUILD=%USERPROFILE%\Downloads\opencv\build"
if not defined OPENCV_BUILD (
    echo OpenCV is required. Pass its build directory as argument 2 or set OPENCV_ROOT.
    exit /b 2
)
if not exist "%OPENCV_BUILD%\OpenCVConfig.cmake" (
    echo Missing OpenCVConfig.cmake in "%OPENCV_BUILD%".
    exit /b 2
)
for %%I in ("%~dp0..\..\..\..\..") do set "REPO=%%~fI"
set "PREPARE=%REPO%\Custom Terminal\whugamaster\autoaim_bridge\prepare-dependencies.ps1"
set "DEPS=%LUOJIAFOX_DEPENDENCY_ROOT%"
if not defined DEPS set "DEPS=%REPO%\Custom Terminal\whugamaster\autoaim_bridge\_deps"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%PREPARE%" -DependencyRoot "%DEPS%" -SkipJson
if errorlevel 1 exit /b 1
cmake -S "%~dp0." -B "%BUILD%/." -G Ninja -DCMAKE_BUILD_TYPE=Release "-DOpenCV_DIR=%OPENCV_BUILD%/." "-DLUOJIAFOX_DEPENDENCY_ROOT=%DEPS%/."
if errorlevel 1 exit /b 1
cmake --build "%BUILD%" -j 2
if errorlevel 1 exit /b 1
set "PATH=%OPENCV_RUNTIME_DIR%;%OPENCV_BUILD%\x64\vc17\bin;%OPENCV_BUILD%\x64\vc16\bin;%OPENCV_BUILD%\bin;%PATH%"
"%BUILD%\infantry2027-host-checks.exe" "%~dp0..\..\configs\standard3.yaml"
exit /b %errorlevel%
