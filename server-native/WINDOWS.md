# MiniVR Native Server on Windows

This is the Windows x64 build of the same C++20 server used on Linux. It shares the SQLite schema, HTTP API, WebSocket protocol and media layout; it is not a second implementation.

## Build (MSYS2 UCRT64)

Install MSYS2, open the **UCRT64** shell and run:

```bash
pacman -Syu
pacman -S --needed base-devel mingw-w64-ucrt-x86_64-toolchain mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-boost mingw-w64-ucrt-x86_64-cpp-httplib mingw-w64-ucrt-x86_64-openssl mingw-w64-ucrt-x86_64-sqlite3 mingw-w64-ucrt-x86_64-nlohmann-json mingw-w64-ucrt-x86_64-libxcrypt mingw-w64-ucrt-x86_64-pkgconf
```

From the repository root, in the same UCRT64 shell:

```bash
cmd.exe /c server-native\\scripts\\build_windows.bat
```

The executable is `server-native/build-windows/minivr-server.exe`. The build script first runs `tools/sync_site_assets.py` to copy the website's current panorama, education, audio-guide, stereo and drawing runtime into `web/assets` (the native classroom/student transport adapters are preserved).

## Prepare a portable server folder

Copy `minivr-server.exe`, its required runtime DLLs, `schema.sql`, `web/`, and the public assets from `public/assets/` into one folder. Copy `config.windows.example.json` as `config.json`, then adjust paths if you move the folder. The setup script creates the data/media directories and a first config:

```powershell
Set-ExecutionPolicy -Scope Process Bypass
.\setup_windows.ps1 -OpenFirewall
```

Run `start_windows.bat`. The server listens on TCP 8080 (HTTP) and 8081 (WebSocket) by default. Open `http://127.0.0.1:8080/` locally; clients on the same private LAN use the host's LAN IP. Set the Windows network profile to Private before opening firewall access.

## Data layout

- `data/minivr.sqlite` — SQLite database
- `data/voice/` — teacher voice messages
- `public/uploads/` — panorama images and other uploaded media
- `public/tiles/` — panorama tile sets
- `web/` — bundled native web interface

Import a compatible SQLite snapshot from the Linux/site sync workflow while the server is stopped. Back up the database and media together. Do not replace an active SQLite database.

## Optional auto-start

`setup_windows.ps1 -AddStartupTask` registers a per-user logon task. This is a console launcher, **not** a Windows service; closing its console stops the server. A true service wrapper and graphical management console are follow-up work.

## Security

The native server is intended for a trusted private LAN. Do not expose ports 8080/8081 to the public internet. The setup script only adds inbound firewall rules to the Private profile. Keep the SQLite database private: it contains user password hashes.

## Compatibility note

The Windows build still needs a real Windows build-and-run test against the same imported SQLite snapshot and Android/Quest clients before being treated as production-ready. Linux remains unchanged.

## Graphical control panel

Run `open-control-panel.bat` in the install directory to open the local PowerShell WinForms dashboard. It shows process/listener status, local IPv4 addresses and the web URL; it can start, stop and restart the server, open the viewer, edit configuration and open data/media folders. Standard output and errors are written to `logs/`. The panel is local to the Windows desktop and is not exposed to LAN clients. It manages a normal process, not a Windows service.

## Build on a Windows PC

Open `server-native\\build_windows_local.bat` to build using MSYS2 installed at `C:\\msys64`. To let the script install MSYS2 through winget if it is missing, run:

```powershell
.\\server-native\\build_windows_local.ps1 -InstallMSYS2
```

The script installs the UCRT64 compiler and required libraries with pacman, configures CMake/Ninja and compiles Release x64. It also synchronizes the website's current viewer/education assets before building, so Python 3 (`py.exe` or `python.exe`) must be installed and available in `PATH`. Output: `server-native\\build-windows\\minivr-server.exe`. Use `-Clean` to rebuild from a clean build directory. Internet access is required for the first dependency installation. If MSYS2 is in a different folder, change `$msysRoot` near the top of the script.
