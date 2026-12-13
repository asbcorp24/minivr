@echo off
setlocal
cd /d "%~dp0"
if not exist "build\Release\MiniVRThreePP.exe" (
 call build_windows.bat
 if errorlevel 1 exit /b 1
)
set "QT_BIN="
if exist "build\qt-bin.txt" set /p "QT_BIN="<"build\qt-bin.txt"
if defined QT_BIN set "PATH=%QT_BIN%;%PATH%"
"build\Release\MiniVRThreePP.exe" %*
if errorlevel 1 pause
