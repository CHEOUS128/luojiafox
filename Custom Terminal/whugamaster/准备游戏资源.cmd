@echo off
setlocal
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\prepare_runtime.ps1" %*
if errorlevel 1 (
  echo Setup failed. Read the message above; no game source files were changed.
  pause
  exit /b 1
)
pause
