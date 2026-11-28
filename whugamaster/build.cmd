@echo off
setlocal
pushd "%~dp0" || exit /b 1
set "CSC=%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
set "FIELD="
for /d %%D in ("..\luojiamaster\*") do if exist "%%~fD\resources\rmuc-2027-field.png" set "FIELD=%%~fD\resources\rmuc-2027-field.png"
if not defined FIELD (
  echo Missing luojiamaster map. Build from the complete repository.
  popd
  exit /b 1
)
if not exist "%CSC%" set "CSC=%WINDIR%\Microsoft.NET\Framework\v4.0.30319\csc.exe"
if not exist "%CSC%" (
  echo The Windows .NET Framework 4 compiler is missing.
  popd
  exit /b 1
)
for %%F in ("%FIELD%") do set "RMASSETS=%%~dpF"
"%CSC%" /nologo /target:winexe /platform:anycpu /optimize+ /codepage:65001 /out:whugamaster.build.exe ^
  /reference:System.dll /reference:System.Core.dll /reference:System.Drawing.dll ^
  /reference:System.Windows.Forms.dll /reference:System.Web.Extensions.dll ^
  /resource:"%FIELD%",field.png /resource:"%RMASSETS%rmul-2027-3v3-base.png",league-field.png /resource:"%RMASSETS%zcool.ttf",match-font.ttf ^
  /resource:web\index.html,index.html /resource:web\style.css,style.css /resource:web\game.js,game.js ^
  /resource:web\venue-hall.js,venue-hall.js /resource:web\arena-render.js,arena-render.js /resource:web\match-hud.js,match-hud.js ^
  src\*.cs
if errorlevel 1 goto failed
move /y whugamaster.build.exe whugamaster.exe >nul
if errorlevel 1 goto failed
echo Built whugamaster.exe
popd
exit /b 0
:failed
echo Build failed. If the game is open, close its room window before rebuilding.
popd
exit /b 1
