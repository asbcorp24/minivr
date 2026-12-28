#!/usr/bin/env python3
"""Regression checks for the portable Windows server and one-way site sync."""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SERVER = ROOT / "server-native"

config = json.loads((SERVER / "config.windows.example.json").read_text(encoding="utf-8"))
for key in ("database", "schema", "media_root", "voice_dir", "web_index"):
    assert not Path(config[key]).is_absolute(), f"{key} must be relative to config.json"

main = (SERVER / "src" / "main.cpp").read_text(encoding="utf-8")
assert "fs::absolute(fs::path(argv[bootstrap||checkTeacher?2:1]))" in main
assert "const fs::path base=configFile.parent_path()" in main
assert 'cfg["_app_dir"]=base.string()' in main
assert 'command=(std::system("where py >nul 2>nul")==0?"py -3 ":"python ")' in main

setup = (SERVER / "setup_windows.ps1").read_text(encoding="utf-8")
for required in ("'scripts','tools'", "sync_site_apply_windows.py", "data/minivr.sqlite"):
    if required == "sync_site_apply_windows.py":
        assert (SERVER / "scripts" / required).is_file()
    else:
        assert required in setup

for worker in ("sync_site_apply_windows.py", "sync_site_windows.py"):
    assert (SERVER / "scripts" / worker).is_file(), f"Missing packaged sync worker: {worker}"

start = (SERVER / "start_windows.bat").read_text(encoding="utf-8")
assert '"%~dp0minivr-server.exe" "%~dp0config.json"' in start
panel = (SERVER / "control-panel.ps1").read_text(encoding="utf-8")
assert "param([string]$InstallDir = $PSScriptRoot)" in panel
assert "-ArgumentList ('\"' + $config + '\"')" in panel
launcher = (SERVER / "open-control-panel.bat").read_text(encoding="utf-8")
assert 'set "INSTALL=%~dp0"' in launcher

sync_worker = (SERVER / "scripts" / "sync_site_apply_windows.py").read_text(encoding="utf-8")
assert "transport.snapshot(site, token, snapshot, a.schema)" in sync_worker
assert "transport.media(site, token, media_root, a.delay)" in sync_worker
assert "merge_snapshot(database, snapshot" in sync_worker
assert "CONTENT_TABLES" in sync_worker and "'users'" not in sync_worker.split("CONTENT_TABLES =", 1)[1].split(")", 1)[0]

endpoint = (ROOT / "public" / "api" / "native-sync.php").read_text(encoding="utf-8")
assert "$_SERVER['REQUEST_METHOD']??'')!=='GET'" in endpoint
assert "vr.specdpo.ru → local MiniVR" in (SERVER / "SYNC.md").read_text(encoding="utf-8")
assert "на сайт ничего не отправляется" in (SERVER / "web" / "classroom.html").read_text(encoding="utf-8")

print("portable server package and one-way sync checks OK")


# Optional Caddy certificate path is supported by the portable Windows package.
assert "caddy_root_cert" in config
assert (SERVER / "web" / "https.html").is_file()
assert (SERVER / "caddy" / "Caddyfile.example").is_file()


# A teacher must be able to assign the first tour while the group has no lesson yet.
classroom_js = (SERVER / "web" / "assets" / "classroom.js").read_text(encoding="utf-8")
assert "if((!state&&action!=='assign')||busy)return;" in classroom_js
assert "const payload={action,...data};if(state?.lesson)payload.lesson=state.lesson;" in classroom_js
