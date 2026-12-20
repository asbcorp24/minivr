@echo off
setlocal
chcp 65001 >nul
cd /d "%~dp0.."
where python >nul 2>nul || (echo Python 3 not found. Install Python and add it to PATH.& exit /b 1)
python tools\sync_site_assets.py
if errorlevel 1 exit /b %errorlevel%
where cmake >nul 2>nul || (echo CMake not found. Open the MSYS2 UCRT64 shell or install CMake.& exit /b 1)
where ninja >nul 2>nul || (echo Ninja not found. Install ninja in MSYS2 UCRT64.& exit /b 1)
if not defined MSYSTEM (echo Run this script from the MSYS2 UCRT64 environment.& exit /b 1)
if /I not "%MSYSTEM%"=="UCRT64" (echo This build expects MSYS2 UCRT64.& exit /b 1)
cmake -S . -B build-windows -G Ninja -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 exit /b %errorlevel%
cmake --build build-windows --parallel
exit /b %errorlevel%
