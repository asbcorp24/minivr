@echo off
setlocal EnableExtensions
cd /d "%~dp0"
chcp 65001 >nul
rem Optional argument: path to Qt kit (example C:\Qt\6.8.3\msvc2022_64)
if not "%~1"=="" set "QT_ROOT=%~1"
if not defined QT_ROOT if defined Qt6_DIR for %%I in ("%Qt6_DIR%\..\..\..") do set "QT_ROOT=%%~fI"
if not defined QT_ROOT if exist C:\Qt\ for /f "delims=" %%V in ('dir /b /ad /o-n C:\Qt 2^>nul') do if not defined QT_ROOT if exist "C:\Qt\%%V\msvc2022_64\lib\cmake\Qt6\Qt6Config.cmake" set "QT_ROOT=C:\Qt\%%V\msvc2022_64"
if not defined QT_ROOT set /p "QT_ROOT=Enter Qt MSVC 2022 x64 kit directory: "
set "QT_ROOT=%QT_ROOT:"=%"
if not exist "%QT_ROOT%\lib\cmake\Qt6\Qt6Config.cmake" (
 echo Qt kit not found. Install Qt 6.7+ MSVC 2022 64-bit and Qt Multimedia.
 goto fail
)
if not exist "%QT_ROOT%\bin\windeployqt.exe" goto fail
if not exist "%QT_ROOT%\plugins\imageformats\qwebp.dll" (
 echo Missing WebP plugin. Open Qt MaintenanceTool and install Qt Image Formats for the selected Qt kit.
 goto fail
)
set "PATH=%QT_ROOT%\bin;%PATH%"
where cmake.exe >nul 2>&1
if errorlevel 1 (
 echo CMake 3.24+ is required. Install CMake or add it to PATH.
 goto fail
)
echo Building MiniVR with Qt: "%QT_ROOT%"
cmake -S . -B build-windows -G "Visual Studio 17 2022" -A x64 "-DCMAKE_PREFIX_PATH=%QT_ROOT%"
if errorlevel 1 goto fail
cmake --build build-windows --config Release --parallel
if errorlevel 1 goto fail
if not exist "build-windows\Release\MiniVR.exe" goto fail
if not exist "dist\MiniVR" mkdir "dist\MiniVR"
if errorlevel 1 goto fail
copy /y "build-windows\Release\MiniVR.exe" "dist\MiniVR\MiniVR.exe" >nul
if errorlevel 1 goto fail
"%QT_ROOT%\bin\windeployqt.exe" --release --compiler-runtime "dist\MiniVR\MiniVR.exe"
if errorlevel 1 goto fail
echo.
if not exist "dist\MiniVR\imageformats\qwebp.dll" (
 echo WebP plugin was not deployed.
 goto fail
)
start "" /wait "dist\MiniVR\MiniVR.exe" --check-image-formats
if errorlevel 1 goto fail
echo Build complete: "%CD%\dist\MiniVR\MiniVR.exe"
echo Keep the complete dist\MiniVR folder with its DLLs and plugins.
pause
exit /b 0
:fail
echo.
echo Build failed. Check errors above and install Visual Studio 2022 C++ desktop workload, Windows SDK, CMake and Qt.
echo If changing Qt kits, remove build-windows before rebuilding.
pause
exit /b 1
