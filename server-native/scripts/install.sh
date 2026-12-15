#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
test "$(id -u)" = 0 || { echo "Run with sudo"; exit 1; }
apt-get update
apt-get install -y build-essential cmake pkg-config libcpp-httplib-dev libsqlite3-dev libssl-dev libcrypt-dev nlohmann-json3-dev libboost-system-dev python3-pymysql sqlite3
sh scripts/build.sh
id minivr >/dev/null 2>&1 || useradd --system --home-dir /var/lib/minivr --shell /usr/sbin/nologin minivr
install -d /opt/minivr-server /etc/minivr /srv/minivr/public/uploads /srv/minivr/public/tiles
install -d -o minivr -g minivr -m 0750 /var/lib/minivr /var/lib/minivr/voice
install -m 0755 build/minivr-server /opt/minivr-server/
install -m 0644 schema.sql /opt/minivr-server/
install -d /opt/minivr-server/web
install -m 0644 web/index.html web/classroom.html web/viewer.html web/tour.html /opt/minivr-server/web/
install -d /opt/minivr-server/web/native /opt/minivr-server/web/assets
install -m 0644 web/native/*.js /opt/minivr-server/web/native/
# Only public static assets, never PHP source.
(cd ../public/assets && find . -type f ! -name '*.php' -exec install -D -m 0644 '{}' '/opt/minivr-server/web/assets/{}' \;)
test -f /etc/minivr/server.json || install -m 0644 config.example.json /etc/minivr/server.json
install -m 0644 systemd/minivr.service /etc/systemd/system/
install -m 0755 scripts/sync_site.py /usr/local/bin/minivr-sync
systemctl daemon-reload
echo "Import database and media, configure group_id, then systemctl enable --now minivr"
