param(
  [switch]$InstallMSYS2,
  [switch]$Clean
)
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$serverDir = Join-Path $repoRoot 'server-native'
$msysRoot = 'C:\msys64'
$bash = Join-Path $msysRoot 'usr\bin\bash.exe'
Write-Host ''
Write-Host 'MiniVR Server — Windows x64 build' -ForegroundColor Cyan
Write-Host "Project: $serverDir"
if (-not (Test-Path $bash)) {
  if (-not $InstallMSYS2) {
    Write-Host 'MSYS2 UCRT64 не найден: C:\msys64' -ForegroundColor Yellow
    Write-Host 'Установите MSYS2 с https://www.msys2.org/ либо запустите:'
    Write-Host '.\build_windows_local.ps1 -InstallMSYS2'
    exit 2
  }
  if (-not (Get-Command winget.exe -ErrorAction SilentlyContinue)) { throw 'winget не найден. Установите MSYS2 вручную с https://www.msys2.org/.' }
  Write-Host 'Устанавливаю MSYS2 через winget...' -ForegroundColor Yellow
  & winget.exe install --id MSYS2.MSYS2 --exact --silent --accept-package-agreements --accept-source-agreements
  if ($LASTEXITCODE -ne 0 -and -not (Test-Path $bash)) { throw 'Не удалось установить MSYS2 через winget.' }
}
if (-not (Test-Path $bash)) { throw "Не найден bash: $bash. Проверьте путь установки MSYS2." }
$msysPath = (& (Join-Path $msysRoot 'usr\bin\cygpath.exe') -u $serverDir).Trim()
if ($LASTEXITCODE -ne 0 -or -not $msysPath) { throw 'Не удалось преобразовать путь проекта для MSYS2.' }
$msysPath = $msysPath.Replace("'", "'\''")
$cleanArg = if ($Clean) { 'rm -rf build-windows' } else { ':' }
$command = @"
set -e
export PATH=/ucrt64/bin:/usr/bin:`$PATH
cd '$msysPath'
echo '[1/3] Installing/checking build dependencies...'
pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-toolchain mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-boost mingw-w64-ucrt-x86_64-cpp-httplib mingw-w64-ucrt-x86_64-openssl mingw-w64-ucrt-x86_64-sqlite3 mingw-w64-ucrt-x86_64-nlohmann-json mingw-w64-ucrt-x86_64-libxcrypt mingw-w64-ucrt-x86_64-pkgconf
$cleanArg
echo '[2/3] Configuring CMake...'
cmake -S . -B build-windows -G Ninja -DCMAKE_BUILD_TYPE=Release
echo '[3/3] Compiling...'
cmake --build build-windows --parallel
"@
$env:MSYSTEM = 'UCRT64'; $env:CHERE_INVOKING = '1'; $env:MINGW_PREFIX = '/ucrt64'
Write-Host 'Запускаю сборку. Первое выполнение может занять несколько минут...' -ForegroundColor Cyan
& $bash -lc $command
if ($LASTEXITCODE -ne 0) { Write-Host "Сборка завершилась с ошибкой (код $LASTEXITCODE)." -ForegroundColor Red; exit $LASTEXITCODE }
$exe = Join-Path $serverDir 'build-windows\minivr-server.exe'
if (-not (Test-Path $exe)) { throw "Сборка завершилась, но EXE не найден: $exe" }
Write-Host ''
Write-Host 'СБОРКА УСПЕШНА' -ForegroundColor Green
Write-Host "EXE: $exe" -ForegroundColor Green
Write-Host 'Для запуска сервера подготовьте config.json и каталог данных согласно WINDOWS.md.'
