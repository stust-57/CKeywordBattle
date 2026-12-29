@echo off
setlocal
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0start-lan.ps1" %*
if errorlevel 1 (
  echo.
  echo C Keyword Battle LAN server failed to start.
  pause
)
endlocal
