@echo off
setlocal
cd /d "%~dp0"
where cmake >nul 2>&1 || (echo CMake not found. Install CMake and Visual Studio C++ tools. & pause & exit /b 1)
where git >nul 2>&1 || (echo Git not found. & pause & exit /b 1)
if not defined Qt6_DIR if not defined CMAKE_PREFIX_PATH (
 for /d %%Q in ("C:\Qt\6.*") do for %%M in (msvc2022_64 msvc2019_64) do if exist "%%Q\%%M\lib\cmake\Qt6\Qt6Config.cmake" set "CMAKE_PREFIX_PATH=%%Q\%%M"
)
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
 echo Visual Studio Installer not found. Install Visual Studio 2022 Build Tools with Desktop development with C++ and Windows SDK.
 goto fail
)
set "VSROOT="
rem Run vswhere directly; avoid nested cmd.exe quote parsing in FOR /F.
set "VSRESULT=%TEMP%\minivr-vswhere-%RANDOM%-%RANDOM%.txt"
"%VSWHERE%" -latest -products * -version "[17.0,18.0)" -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath > "%VSRESULT%"
if errorlevel 1 (
 del "%VSRESULT%" 2>nul
 echo vswhere failed.
 goto fail
)
set /p "VSROOT="<"%VSRESULT%"
del "%VSRESULT%" 2>nul
if not defined VSROOT (
 echo Visual Studio 2022 C++ tools not found. Install Desktop development with C++.
 goto fail
)
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 goto fail
where cl >nul 2>&1 || goto fail
rem Use a multi-config generator so the executable stays in build\Release.
rem --fresh removes CMakeCache.txt and CMakeFiles, not downloaded dependencies.
cmake --fresh -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_GENERATOR_INSTANCE="%VSROOT%"
if errorlevel 1 goto fail
cmake --build build --config Release --parallel 4
if errorlevel 1 goto fail
set "QT_BIN="
if exist "build\qt-bin.txt" set /p "QT_BIN="<"build\qt-bin.txt"
if not defined QT_BIN goto fail
set "PATH=%QT_BIN%;%PATH%"
"build\Release\MiniVRThreePP.exe" --check-image-formats
if errorlevel 1 goto fail
echo Build successful.
pause
exit /b 0
:fail
echo Build failed. Copy the error above.
pause
exit /b 1
