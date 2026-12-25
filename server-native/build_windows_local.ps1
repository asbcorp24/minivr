param(
  [switch]$InstallMSYS2,
  [switch]$Clean
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$serverDir = Join-Path $repoRoot 'server-native'

# Keep the native server's viewer runtime in sync with the website implementation.
$syncScript = Join-Path $serverDir 'tools\sync_site_assets.py'
$python = Get-Command py.exe -ErrorAction SilentlyContinue
if ($python) {
  & $python.Source -3 $syncScript
} else {
  $python = Get-Command python.exe -ErrorAction SilentlyContinue
  if (-not $python) { throw 'Python 3 is required to synchronize website assets. Install Python or add py.exe to PATH.' }
  & $python.Source $syncScript
}
if ($LASTEXITCODE -ne 0) { throw 'Website asset synchronization failed.' }

$msysRoot = 'C:\msys64'
$bash = Join-Path $msysRoot 'usr\bin\bash.exe'
$cygpath = Join-Path $msysRoot 'usr\bin\cygpath.exe'
Write-Host ''
Write-Host 'MiniVR Server - Windows x64 build' -ForegroundColor Cyan
Write-Host "Project: $serverDir"
if (-not (Test-Path $bash)) {
  if (-not $InstallMSYS2) {
    Write-Host 'MSYS2 was not found at C:\msys64.' -ForegroundColor Yellow
    Write-Host 'Install MSYS2 from https://www.msys2.org/ or run:'
    Write-Host '.\build_windows_local.ps1 -InstallMSYS2'
    exit 2
  }
  if (-not (Get-Command winget.exe -ErrorAction SilentlyContinue)) { throw 'winget was not found. Install MSYS2 manually from https://www.msys2.org/.' }
  Write-Host 'Installing MSYS2 using winget...' -ForegroundColor Yellow
  & winget.exe install --id MSYS2.MSYS2 --exact --silent --accept-package-agreements --accept-source-agreements
  if ($LASTEXITCODE -ne 0 -and -not (Test-Path $bash)) { throw 'MSYS2 installation failed. Install it manually and rerun this script.' }
}
if (-not (Test-Path $bash)) { throw "MSYS2 bash was not found: $bash" }
if (-not (Test-Path $cygpath)) { throw "MSYS2 cygpath was not found: $cygpath" }
$msysPath = (& $cygpath -u $serverDir).Trim()
if ($LASTEXITCODE -ne 0 -or -not $msysPath) { throw 'Could not convert the project path to an MSYS2 path.' }
$msysPath = $msysPath.Replace("'", "'\''")
$cleanCommand = if ($Clean) { 'rm -rf build-windows' } else { ':' }
$command = @'
set -e
export PATH=/ucrt64/bin:/usr/bin:$PATH
cd '__MSYS_PATH__'
echo '[1/3] Installing required UCRT64 packages...'
pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-boost mingw-w64-ucrt-x86_64-openssl mingw-w64-ucrt-x86_64-sqlite3 mingw-w64-ucrt-x86_64-nlohmann-json mingw-w64-ucrt-x86_64-pkgconf
__CLEAN_COMMAND__
echo '[2/3] Configuring CMake...'
cmake -S . -B build-windows -G Ninja -DCMAKE_BUILD_TYPE=Release
echo '[3/3] Building MiniVR server...'
cmake --build build-windows --parallel
'@
$command = $command.Replace('__MSYS_PATH__', $msysPath).Replace('__CLEAN_COMMAND__', $cleanCommand)
$env:MSYSTEM = 'UCRT64'
$env:CHERE_INVOKING = '1'
$env:MINGW_PREFIX = '/ucrt64'
Write-Host 'Starting build. The first run may take several minutes...' -ForegroundColor Cyan
& $bash -lc $command
$buildExitCode = $LASTEXITCODE
if ($buildExitCode -ne 0) { Write-Host "Build failed with exit code $buildExitCode." -ForegroundColor Red; exit $buildExitCode }
$exe = Join-Path $serverDir 'build-windows\minivr-server.exe'
if (-not (Test-Path $exe)) { throw "Build command completed, but executable was not found: $exe" }
Copy-Item -LiteralPath $exe -Destination (Join-Path $serverDir 'minivr-server.exe') -Force
Write-Host ''
Write-Host 'BUILD SUCCEEDED' -ForegroundColor Green
Write-Host "Executable: $exe" -ForegroundColor Green
Write-Host "Package executable: $(Join-Path $serverDir 'minivr-server.exe')" -ForegroundColor Green
Write-Host 'See WINDOWS.md for deployment and configuration instructions.'