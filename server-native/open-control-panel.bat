@echo off
chcp 65001 >nul
set "INSTALL=%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%INSTALL%control-panel.ps1" -InstallDir "%INSTALL%"
