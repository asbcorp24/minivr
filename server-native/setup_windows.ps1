param(
  [string]$InstallDir = "",
  [switch]$OpenFirewall,
  [switch]$AddStartupTask
)
$ErrorActionPreference = 'Stop'
$source = Split-Path -Parent $MyInvocation.MyCommand.Path
if ([string]::IsNullOrWhiteSpace($InstallDir)) { $InstallDir = Join-Path $env:ProgramData 'MiniVR Server' }
$InstallDir = [System.IO.Path]::GetFullPath($InstallDir)
New-Item -ItemType Directory -Force -Path $InstallDir, (Join-Path $InstallDir 'data'), (Join-Path $InstallDir 'data\voice'), (Join-Path $InstallDir 'public\uploads'), (Join-Path $InstallDir 'public\tiles') | Out-Null
$exeCandidates = @((Join-Path $source 'minivr-server.exe'), (Join-Path $source 'build-windows\minivr-server.exe'))
$exeSource = $exeCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $exeSource) { throw 'minivr-server.exe not found. Run build_windows_local.ps1 first.' }
Copy-Item $exeSource (Join-Path $InstallDir 'minivr-server.exe') -Force
$files = @('config.windows.example.json','schema.sql','start_windows.bat')
foreach ($name in $files) {
  $candidate = Join-Path $source $name
  if (-not (Test-Path $candidate)) { throw "Required server file is missing: $candidate" }
  $target = if ($name -eq 'config.windows.example.json') { Join-Path $InstallDir 'config.example.json' } else { Join-Path $InstallDir $name }
  Copy-Item $candidate $target -Force
}
foreach ($folder in @('scripts','tools')) {
  $folderSource = Join-Path $source $folder
  if (Test-Path $folderSource) { $folderTarget = Join-Path $InstallDir $folder; New-Item -ItemType Directory -Force -Path $folderTarget | Out-Null; Copy-Item (Join-Path $folderSource '*') $folderTarget -Recurse -Force }
}
$webSource = Join-Path $source 'web'
if (Test-Path $webSource) { $webTarget = Join-Path $InstallDir 'web'; New-Item -ItemType Directory -Force -Path $webTarget | Out-Null; Copy-Item (Join-Path $webSource '*') $webTarget -Recurse -Force }
$assetsSource = Join-Path (Split-Path -Parent $source) 'public\assets'
if (Test-Path $assetsSource) { $assetTarget = Join-Path $InstallDir 'web\assets'; New-Item -ItemType Directory -Force -Path $assetTarget | Out-Null; Copy-Item (Join-Path $assetsSource '*') $assetTarget -Recurse -Force }
$panelSource = Join-Path $source 'control-panel.ps1'
if (Test-Path $panelSource) { Copy-Item $panelSource (Join-Path $InstallDir 'control-panel.ps1') -Force }
$launcherSource = Join-Path $source 'open-control-panel.bat'
if (Test-Path $launcherSource) { Copy-Item $launcherSource (Join-Path $InstallDir 'open-control-panel.bat') -Force }
$configPath = Join-Path $InstallDir 'config.json'
if (-not (Test-Path $configPath)) {
  $config = Get-Content (Join-Path $InstallDir 'config.example.json') -Raw | ConvertFrom-Json
  $config.database = 'data/minivr.sqlite'
  $config.schema = 'schema.sql'
  $config.media_root = 'public'
  $config.voice_dir = 'data/voice'
  $config.web_index = 'web/index.html'
  $config | ConvertTo-Json -Depth 8 | Set-Content -Encoding UTF8 $configPath
} else {
  # Convert paths created by older setup scripts to portable paths when they match this folder.
  $relativePaths = @{ database = 'data/minivr.sqlite'; schema = 'schema.sql'; media_root = 'public'; voice_dir = 'data/voice'; web_index = 'web/index.html' }
  $changed = $false
  foreach ($key in $relativePaths.Keys) {
    $expected = [System.IO.Path]::GetFullPath((Join-Path $InstallDir $relativePaths[$key]))
    $current = [string]$config.$key
    if ($current) {
      try { if ([System.IO.Path]::IsPathRooted($current)) { $resolved = [System.IO.Path]::GetFullPath($current) } else { $resolved = [System.IO.Path]::GetFullPath((Join-Path $InstallDir $current)) } } catch { $resolved = $current }
      if ($resolved -ieq $expected) { $config.$key = $relativePaths[$key]; $changed = $true }
    }
  }
  if ($changed) { $config | ConvertTo-Json -Depth 8 | Set-Content -Encoding UTF8 $configPath }
}
# On a fresh installation, create the first teacher and their default group.
# The native server checks for an existing teacher, so upgrades never reset accounts.
$teacherState = & $exeSource --has-teacher $configPath
if ($LASTEXITCODE -ne 0) { throw 'Не удалось проверить локальную базу MiniVR.' }
if (($teacherState | Select-Object -Last 1).Trim() -ne 'yes') {
  Write-Host ''
  Write-Host 'Первоначальная настройка локального преподавателя'
  do { $teacherLogin = (Read-Host 'Логин преподавателя').Trim() } until ($teacherLogin -match '^[A-Za-z0-9_.-]{3,64}
    $rule = "MiniVR Server TCP $port"
    if (-not (Get-NetFirewallRule -DisplayName $rule -ErrorAction SilentlyContinue)) {
      New-NetFirewallRule -DisplayName $rule -Direction Inbound -Action Allow -Protocol TCP -LocalPort $port -Profile Private | Out-Null
    }
  }
}
if ($AddStartupTask) {
  $launcher = Join-Path $InstallDir 'start_windows.bat'
  $action = New-ScheduledTaskAction -Execute 'cmd.exe' -Argument "/c `"$launcher`"" -WorkingDirectory $InstallDir
  $trigger = New-ScheduledTaskTrigger -AtLogOn
  Register-ScheduledTask -TaskName 'MiniVR Server' -Action $action -Trigger $trigger -Description 'Start MiniVR LAN server at user logon' -Force | Out-Null
}
Write-Host "MiniVR server files prepared in: $InstallDir"
Write-Host "Edit config.json, place the site database in data\minivr.sqlite and media in public\uploads and public\tiles."
if (-not (Get-Command py.exe -ErrorAction SilentlyContinue) -and -not (Get-Command python.exe -ErrorAction SilentlyContinue)) { Write-Warning 'Python 3 is not installed. The server will run, but website synchronization needs Python 3.10+.' }
Write-Host 'All server data and synchronization settings are stored inside this installation folder.'
Write-Host 'Run start_windows.bat to start the server. This launcher runs in the logged-in user session; it is not a Windows service.'
)
  $teacherName = (Read-Host 'ФИО преподавателя').Trim()
  if ([string]::IsNullOrWhiteSpace($teacherName) -or [Text.Encoding]::UTF8.GetByteCount($teacherName) -gt 400) { throw 'Укажите ФИО преподавателя (не более 400 байт).' }
  $groupName = (Read-Host 'Название группы [Основная группа]').Trim()
  if ([string]::IsNullOrWhiteSpace($groupName)) { $groupName = 'Основная группа' }

  $securePassword = Read-Host 'Пароль преподавателя (не менее 10 символов)' -AsSecureString
  $secureConfirm = Read-Host 'Повторите пароль' -AsSecureString
  $ptr1 = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($securePassword)
  $ptr2 = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($secureConfirm)
  try {
    $plainPassword = [Runtime.InteropServices.Marshal]::PtrToStringBSTR($ptr1)
    $confirmPassword = [Runtime.InteropServices.Marshal]::PtrToStringBSTR($ptr2)
  } finally {
    [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($ptr1)
    [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($ptr2)
  }
  $passwordBytes = [Text.Encoding]::UTF8.GetBytes($plainPassword)
  if ($plainPassword -cne $confirmPassword) { throw 'Пароли не совпадают.' }
  if ($passwordBytes.Length -lt 10 -or $passwordBytes.Length -gt 72) { throw 'Пароль должен занимать от 10 до 72 байт в UTF-8.' }

  $salt = New-Object byte[] 16
  $rng = [Security.Cryptography.RandomNumberGenerator]::Create()
  try { $rng.GetBytes($salt) } finally { $rng.Dispose() }
  $derive = [Security.Cryptography.Rfc2898DeriveBytes]::new(
    $passwordBytes, $salt, 310000, [Security.Cryptography.HashAlgorithmName]::SHA256
  )
  try { $derived = $derive.GetBytes(32) } finally { $derive.Dispose() }
  $saltHex = [BitConverter]::ToString($salt).Replace('-', '').ToLowerInvariant()
  $derivedHex = [BitConverter]::ToString($derived).Replace('-', '').ToLowerInvariant()
  $passwordHash = [string]::Concat('pbkdf2_sha256
    $rule = "MiniVR Server TCP $port"
    if (-not (Get-NetFirewallRule -DisplayName $rule -ErrorAction SilentlyContinue)) {
      New-NetFirewallRule -DisplayName $rule -Direction Inbound -Action Allow -Protocol TCP -LocalPort $port -Profile Private | Out-Null
    }
  }
}
if ($AddStartupTask) {
  $launcher = Join-Path $InstallDir 'start_windows.bat'
  $action = New-ScheduledTaskAction -Execute 'cmd.exe' -Argument "/c `"$launcher`"" -WorkingDirectory $InstallDir
  $trigger = New-ScheduledTaskTrigger -AtLogOn
  Register-ScheduledTask -TaskName 'MiniVR Server' -Action $action -Trigger $trigger -Description 'Start MiniVR LAN server at user logon' -Force | Out-Null
}
Write-Host "MiniVR server files prepared in: $InstallDir"
Write-Host "Edit config.json, place the site database in data\minivr.sqlite and media in public\uploads and public\tiles."
if (-not (Get-Command py.exe -ErrorAction SilentlyContinue) -and -not (Get-Command python.exe -ErrorAction SilentlyContinue)) { Write-Warning 'Python 3 is not installed. The server will run, but website synchronization needs Python 3.10+.' }
Write-Host 'All server data and synchronization settings are stored inside this installation folder.'
Write-Host 'Run start_windows.bat to start the server. This launcher runs in the logged-in user session; it is not a Windows service.'
, '310000', '
    $rule = "MiniVR Server TCP $port"
    if (-not (Get-NetFirewallRule -DisplayName $rule -ErrorAction SilentlyContinue)) {
      New-NetFirewallRule -DisplayName $rule -Direction Inbound -Action Allow -Protocol TCP -LocalPort $port -Profile Private | Out-Null
    }
  }
}
if ($AddStartupTask) {
  $launcher = Join-Path $InstallDir 'start_windows.bat'
  $action = New-ScheduledTaskAction -Execute 'cmd.exe' -Argument "/c `"$launcher`"" -WorkingDirectory $InstallDir
  $trigger = New-ScheduledTaskTrigger -AtLogOn
  Register-ScheduledTask -TaskName 'MiniVR Server' -Action $action -Trigger $trigger -Description 'Start MiniVR LAN server at user logon' -Force | Out-Null
}
Write-Host "MiniVR server files prepared in: $InstallDir"
Write-Host "Edit config.json, place the site database in data\minivr.sqlite and media in public\uploads and public\tiles."
if (-not (Get-Command py.exe -ErrorAction SilentlyContinue) -and -not (Get-Command python.exe -ErrorAction SilentlyContinue)) { Write-Warning 'Python 3 is not installed. The server will run, but website synchronization needs Python 3.10+.' }
Write-Host 'All server data and synchronization settings are stored inside this installation folder.'
Write-Host 'Run start_windows.bat to start the server. This launcher runs in the logged-in user session; it is not a Windows service.'
, $saltHex, '
    $rule = "MiniVR Server TCP $port"
    if (-not (Get-NetFirewallRule -DisplayName $rule -ErrorAction SilentlyContinue)) {
      New-NetFirewallRule -DisplayName $rule -Direction Inbound -Action Allow -Protocol TCP -LocalPort $port -Profile Private | Out-Null
    }
  }
}
if ($AddStartupTask) {
  $launcher = Join-Path $InstallDir 'start_windows.bat'
  $action = New-ScheduledTaskAction -Execute 'cmd.exe' -Argument "/c `"$launcher`"" -WorkingDirectory $InstallDir
  $trigger = New-ScheduledTaskTrigger -AtLogOn
  Register-ScheduledTask -TaskName 'MiniVR Server' -Action $action -Trigger $trigger -Description 'Start MiniVR LAN server at user logon' -Force | Out-Null
}
Write-Host "MiniVR server files prepared in: $InstallDir"
Write-Host "Edit config.json, place the site database in data\minivr.sqlite and media in public\uploads and public\tiles."
if (-not (Get-Command py.exe -ErrorAction SilentlyContinue) -and -not (Get-Command python.exe -ErrorAction SilentlyContinue)) { Write-Warning 'Python 3 is not installed. The server will run, but website synchronization needs Python 3.10+.' }
Write-Host 'All server data and synchronization settings are stored inside this installation folder.'
Write-Host 'Run start_windows.bat to start the server. This launcher runs in the logged-in user session; it is not a Windows service.'
, $derivedHex)
  & $exeSource --bootstrap-teacher $configPath $teacherLogin $teacherName $passwordHash $groupName
  if ($LASTEXITCODE -ne 0) { throw 'Не удалось создать локальную учётную запись преподавателя.' }
  Write-Host "Создан преподаватель: $teacherLogin"
  Remove-Variable plainPassword, confirmPassword, passwordBytes, derived, passwordHash -ErrorAction SilentlyContinue
} else {
  Write-Host 'Локальный преподаватель уже существует — учётные записи сохранены.'
}

if ($OpenFirewall) {
  foreach ($port in @(8080,8081)) {
    $rule = "MiniVR Server TCP $port"
    if (-not (Get-NetFirewallRule -DisplayName $rule -ErrorAction SilentlyContinue)) {
      New-NetFirewallRule -DisplayName $rule -Direction Inbound -Action Allow -Protocol TCP -LocalPort $port -Profile Private | Out-Null
    }
  }
}
if ($AddStartupTask) {
  $launcher = Join-Path $InstallDir 'start_windows.bat'
  $action = New-ScheduledTaskAction -Execute 'cmd.exe' -Argument "/c `"$launcher`"" -WorkingDirectory $InstallDir
  $trigger = New-ScheduledTaskTrigger -AtLogOn
  Register-ScheduledTask -TaskName 'MiniVR Server' -Action $action -Trigger $trigger -Description 'Start MiniVR LAN server at user logon' -Force | Out-Null
}
Write-Host "MiniVR server files prepared in: $InstallDir"
Write-Host "Edit config.json, place the site database in data\minivr.sqlite and media in public\uploads and public\tiles."
if (-not (Get-Command py.exe -ErrorAction SilentlyContinue) -and -not (Get-Command python.exe -ErrorAction SilentlyContinue)) { Write-Warning 'Python 3 is not installed. The server will run, but website synchronization needs Python 3.10+.' }
Write-Host 'All server data and synchronization settings are stored inside this installation folder.'
Write-Host 'Run start_windows.bat to start the server. This launcher runs in the logged-in user session; it is not a Windows service.'
