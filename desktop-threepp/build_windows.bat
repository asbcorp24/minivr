@echo off
setlocal
cd /d "%~dp0"
where cmake >nul 2>&1 || (echo CMake not found. Install CMake and Visual Studio C++ tools. & pause & exit /b 1)
where git >nul 2>&1 || (echo Git not found. & pause & exit /b 1)
if not defined Qt6_DIR if not defined CMAKE_PREFIX_PATH (
 for /d %%Q in ("C:\Qt\6.*") do for %%M in (msvc2022_64 msvc2019_64) do if exist "%%Q\%%M\lib\cmake\Qt6\Qt6Config.cmake" set "CMAKE_PREFIX_PATH=%%Q\%%M"
)
cmake -S . -B build -A x64
if errorlevel 1 goto fail
cmake --build build --config Release --parallel 4
if errorlevel 1 goto fail
if defined CMAKE_PREFIX_PATH if exist "%CMAKE_PREFIX_PATH%\bin\windeployqt.exe" "%CMAKE_PREFIX_PATH%\bin\windeployqt.exe" --release --no-translations "build\Release\MiniVRThreePP.exe"
if errorlevel 1 goto fail
echo Build successful.
pause
exit /b 0
:fail
echo Build failed. Copy the error above.
pause
exit /b 1
