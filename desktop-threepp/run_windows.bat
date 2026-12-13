@echo off
setlocal
cd /d "%~dp0"
if not exist "build\Release\MiniVRThreePP.exe" (
 call build_windows.bat
 if errorlevel 1 exit /b 1
)
if defined CMAKE_PREFIX_PATH set "PATH=%CMAKE_PREFIX_PATH%\bin;%PATH%"
if not defined CMAKE_PREFIX_PATH for /d %%Q in ("C:\Qt\6.*") do for %%M in (msvc2022_64 msvc2019_64) do if exist "%%Q\%%M\bin\Qt6Core.dll" set "PATH=%%Q\%%M\bin;%PATH%"
"build\Release\MiniVRThreePP.exe" %*
if errorlevel 1 pause
