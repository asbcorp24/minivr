@echo off
chcp 65001 >nul
set "INSTALL=%ProgramData%\MiniVR Server"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%INSTALL%\control-panel.ps1"
