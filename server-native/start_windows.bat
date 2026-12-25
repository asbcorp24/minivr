@echo off
setlocal
chcp 65001 >nul
cd /d "%~dp0"
if not exist config.json (
  echo config.json not found. Run setup_windows.ps1 first.
  pause
  exit /b 1
)
if not exist minivr-server.exe (
  echo minivr-server.exe not found. Build the server or copy the release package here.
  pause
  exit /b 1
)
"%~dp0minivr-server.exe" "%~dp0config.json"
if errorlevel 1 pause
