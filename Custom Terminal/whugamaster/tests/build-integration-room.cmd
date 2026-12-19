@echo off
setlocal
pushd "%~dp0.." || exit /b 1
set "TEST_CSC=%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
if not exist "%TEST_CSC%" set "TEST_CSC=%WINDIR%\Microsoft.NET\Framework\v4.0.30319\csc.exe"
if not exist whugamaster.next.exe (
  echo Missing current whugamaster.next.exe. Build the intended game version first.
  popd
  exit /b 1
)
"%TEST_CSC%" /nologo /target:exe /platform:anycpu /optimize+ /codepage:65001 ^
  /reference:System.dll /reference:System.Core.dll /reference:System.Web.Extensions.dll ^
  /out:whugamaster.integration-test.exe tests\IntegrationRoom.cs
set "TEST_RESULT=%errorlevel%"
popd
exit /b %TEST_RESULT%
