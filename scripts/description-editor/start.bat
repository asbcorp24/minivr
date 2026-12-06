@echo off
cd /d "%~dp0"
if not exist .venv\Scripts\python.exe py -3 -m venv .venv
if errorlevel 1 goto fail
echo [1/3] Installing editor and audio dependencies...
.venv\Scripts\python.exe -m pip install -r requirements.txt
if errorlevel 1 goto fail
echo [2/3] Installing depth generation dependencies...
.venv\Scripts\python.exe -m pip install -r requirements-depth.txt
if errorlevel 1 goto fail
echo [3/3] Starting MiniVR editor...
.venv\Scripts\python.exe editor.py
if errorlevel 1 goto fail
exit /b 0
:fail
echo Installation or startup failed. Check the error above.
echo For depth dependencies, Python 3.11 or 3.12 is recommended.
pause
exit /b 1
