@echo off
chcp 65001 >nul
py -3 "%~dp0sync_site_windows.py" --output "%~dp0..\backup" --delay 20 %*
pause
