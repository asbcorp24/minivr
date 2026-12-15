#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
test "$(id -u)" = 0 || { echo "Run with sudo"; exit 1; }
apt-get update
apt-get install -y build-essential cmake pkg-config libcpp-httplib-dev libsqlite3-dev libssl-dev libcrypt-dev nlohmann-json3-dev sqlite3
sh scripts/build.sh
id minivr >/dev/null 2>&1 || useradd --system --home-dir /var/lib/minivr --shell /usr/sbin/nologin minivr
install -d /opt/minivr-server /etc/minivr /srv/minivr/public/uploads /srv/minivr/public/tiles
install -d -o minivr -g minivr -m 0750 /var/lib/minivr /var/lib/minivr/voice
install -m 0755 build/minivr-server /opt/minivr-server/
install -m 0644 schema.sql /opt/minivr-server/
test -f /etc/minivr/server.json || install -m 0644 config.example.json /etc/minivr/server.json
install -m 0644 systemd/minivr.service /etc/systemd/system/
systemctl daemon-reload
echo "Import database and media, configure group_id, then systemctl enable --now minivr"
