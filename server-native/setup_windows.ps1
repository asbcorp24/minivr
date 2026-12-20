param(
  [string]$InstallDir = "$env:ProgramData\MiniVR Server",
  [switch]$OpenFirewall,
  [switch]$AddStartupTask
)
$ErrorActionPreference = 'Stop'
$source = Split-Path -Parent $MyInvocation.MyCommand.Path
New-Item -ItemType Directory -Force -Path $InstallDir, (Join-Path $InstallDir 'data'), (Join-Path $InstallDir 'data\voice'), (Join-Path $InstallDir 'public\uploads'), (Join-Path $InstallDir 'public\tiles') | Out-Null
$files = @('minivr-server.exe','config.windows.example.json','schema.sql','start_windows.bat')
foreach ($name in $files) {
  $candidate = Join-Path $source $name
  if (Test-Path $candidate) {
    $target = if ($name -eq 'config.windows.example.json') { Join-Path $InstallDir 'config.example.json' } else { Join-Path $InstallDir $name }
    Copy-Item $candidate $target -Force
  }
}
$webSource = Join-Path $source 'web'
if (Test-Path $webSource) { Copy-Item $webSource (Join-Path $InstallDir 'web') -Recurse -Force }
$assetsSource = Join-Path (Split-Path -Parent $source) 'public\assets'
if (Test-Path $assetsSource) { Copy-Item $assetsSource (Join-Path $InstallDir 'web\assets') -Recurse -Force }
$panelSource = Join-Path $source 'control-panel.ps1'
if (Test-Path $panelSource) { Copy-Item $panelSource (Join-Path $InstallDir 'control-panel.ps1') -Force }
$launcherSource = Join-Path $source 'open-control-panel.bat'
if (Test-Path $launcherSource) { Copy-Item $launcherSource (Join-Path $InstallDir 'open-control-panel.bat') -Force }
$configPath = Join-Path $InstallDir 'config.json'
if (-not (Test-Path $configPath)) {
  $config = Get-Content (Join-Path $InstallDir 'config.example.json') -Raw | ConvertFrom-Json
  $config.database = (Join-Path $InstallDir 'data\minivr.sqlite').Replace('\\','/')
  $config.schema = (Join-Path $InstallDir 'schema.sql').Replace('\\','/')
  $config.media_root = (Join-Path $InstallDir 'public').Replace('\\','/')
  $config.voice_dir = (Join-Path $InstallDir 'data\voice').Replace('\\','/')
  $config.web_index = (Join-Path $InstallDir 'web\index.html').Replace('\\','/')
  $config | ConvertTo-Json -Depth 8 | Set-Content -Encoding UTF8 $configPath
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
Write-Host 'Run start_windows.bat to start the server. This launcher runs in the logged-in user session; it is not a Windows service.'
