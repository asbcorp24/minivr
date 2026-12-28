#!/usr/bin/env python3
"""Static regression checks for the Ubuntu native-server deployment."""
import json
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SERVER = ROOT / "server-native"
installer = (SERVER / "scripts" / "install.sh").read_text(encoding="utf-8")
service = (SERVER / "systemd" / "minivr.service").read_text(encoding="utf-8")
sync = (SERVER / "scripts" / "sync_site_apply_windows.py").read_text(encoding="utf-8")
config = json.loads((SERVER / "config.example.json").read_text(encoding="utf-8"))

for version in ("22.04", "24.04"):
    assert version in installer, f"Ubuntu {version} is not declared supported"

assert "x86_64|aarch64" in installer

for package in ("libcpp-httplib-dev", "libsqlite3-dev", "libssl-dev",
                "libcrypt-dev", "nlohmann-json3-dev", "libboost-system-dev",
                "python3", "ca-certificates"):
    assert package in installer, f"Missing Ubuntu dependency: {package}"

for required in ("web/*.html", "web/assets", "web/native",
                 "sync_site_apply_windows.py", "sync_site_windows.py",
                 "APP_DIR=/opt/minivr-server", '"$APP_DIR/config.json"'):
    assert required in installer, f"Ubuntu package omits {required}"

for key, value in {
    "database": "/var/lib/minivr/minivr.sqlite",
    "schema": "/opt/minivr-server/schema.sql",
    "media_root": "/srv/minivr/public",
    "voice_dir": "/var/lib/minivr/voice",
    "web_index": "/opt/minivr-server/web/index.html",
}.items():
    assert config.get(key) == value, f"Unexpected Ubuntu config {key}: {config.get(key)}"

assert "ExecStart=/opt/minivr-server/minivr-server /opt/minivr-server/config.json" in service
assert "ReadWritePaths=/var/lib/minivr /srv/minivr/public" in service
assert "User=minivr" in service and "ProtectSystem=strict" in service

assert "data_dir = database.parent" in sync
assert 'lock_path = data_dir / "site-sync.lock"' in sync
assert 'data_dir / "backups"' in sync

# The installed UI sync must use the merge worker that preserves local accounts,
# rather than the legacy full snapshot importer that replaces users and groups.
assert "CONTENT_TABLES" in sync
assert "'users'" not in sync.split("CONTENT_TABLES =", 1)[1].split(")", 1)[0]
assert "sync_site.py /usr/local/bin/minivr-sync" not in installer

print("Ubuntu installer, systemd service and one-way sync checks OK")


# Storage reporting is installed with web/*.html and restricted to teachers.
storage = (SERVER / "src" / "main.cpp").read_text(encoding="utf-8")
stats_page = (SERVER / "web" / "statistics.html").read_text(encoding="utf-8")
classroom = (SERVER / "web" / "classroom.html").read_text(encoding="utf-8")
assert 'server.Get("/api/storage-stats"' in storage
stats_handler = storage.split("void storageStats(", 1)[1].split("void setup(", 1)[0]
assert 'auth(r)["role"]=="teacher"' in stats_handler
assert 'std::try_to_lock' in stats_handler
assert 'fs::space(path,ec)' in stats_handler
assert 'fs::is_symlink(st)' in stats_handler
assert 'seen.insert(path)' in stats_handler
assert 'fetch(\'/api/storage-stats\'' in stats_page
assert '/statistics' in classroom


# Local Caddy HTTPS support: public root certificate only, authenticated teacher routes,
# same-origin WSS proxy, and a packaged setup page.
https = (SERVER / "web" / "https.html").read_text(encoding="utf-8")
caddyfile = (SERVER / "caddy" / "Caddyfile.example").read_text(encoding="utf-8")
main = (SERVER / "src" / "main.cpp").read_text(encoding="utf-8")
classroom_js = (SERVER / "web" / "assets" / "classroom.js").read_text(encoding="utf-8")
assert 'server.Get("/api/caddy/status"' in main
assert 'server.Get("/api/caddy/root.crt"' in main
assert 'auth(r)["role"]=="teacher"' in main
assert 'PEM_read_bio_X509' in main and 'PRIVATE KEY' in main
assert 'Content-Disposition' in main
assert 'r.get_header_value("X-Forwarded-Proto")=="https"' in main
assert 'info.ws_path' in classroom_js and "wss:" in classroom_js
assert 'reverse_proxy 127.0.0.1:8081' in caddyfile
assert 'reverse_proxy 127.0.0.1:8080' in caddyfile
assert 'tls internal' in caddyfile
assert 'api/caddy/root.crt' in https
assert 'root.key' in https and 'caddy_root_cert' in https
assert 'HTTPS / Сертификат' in (SERVER / "web" / "classroom.html").read_text(encoding="utf-8")


# The HTTPS entry point must be discoverable from the local Radxa landing page,
# and an existing installation must have a safe deploy path for its copied web files.
home = (SERVER / "web" / "index.html").read_text(encoding="utf-8")
deploy = (SERVER / "scripts" / "deploy-local.sh").read_text(encoding="utf-8")
assert 'href="/https">HTTPS / СЕРТИФИКАТ</a>' in home
assert "APP_DIR" in deploy and 'web/*.html' in deploy
assert 'config.json' in deploy and 'systemctl restart' in deploy
assert "config.json" not in deploy.split('install -o root -g root -m 0644 web/*.html', 1)[-1].split('echo "[4/4]', 1)[0]
assert 'cd "$SERVER_DIR"' in deploy.split('echo "[2/4]', 1)[0]
assert 'install -o root -g root -m 0755 build/minivr-server' in deploy
subprocess.run(["sh", "-n", str(SERVER / "scripts" / "deploy-local.sh")], check=True)


# A teacher must be able to assign the first tour while the group has no lesson yet.
classroom_js = (SERVER / "web" / "assets" / "classroom.js").read_text(encoding="utf-8")
assert "if((!state&&action!=='assign')||busy)return;" in classroom_js
assert "const payload={action,...data};if(state?.lesson)payload.lesson=state.lesson;" in classroom_js
