#!/bin/sh
set -eu

SERVER_DIR="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
cd "$SERVER_DIR"

if [ "$(id -u)" -ne 0 ]; then
    echo "Запустите установщик через sudo:"
    echo "  sudo sh server-native/scripts/install.sh"
    exit 1
fi

if [ ! -r /etc/os-release ]; then
    echo "Не удалось определить дистрибутив Linux." >&2
    exit 1
fi
. /etc/os-release
if [ "${ID:-}" != ubuntu ]; then
    echo "Этот установщик предназначен для Ubuntu 22.04/24.04. Обнаружено: ${PRETTY_NAME:-unknown}" >&2
    exit 1
fi
case "${VERSION_ID:-}" in
    22.04|24.04) ;;
    *) echo "Поддерживаются Ubuntu 22.04 LTS и 24.04 LTS. Обнаружена версия: ${VERSION_ID:-unknown}" >&2; exit 1 ;;
esac

case "$(uname -m)" in
    x86_64|aarch64) ;;
    *) echo "Поддерживаются архитектуры x86_64 и aarch64. Обнаружена: $(uname -m)" >&2; exit 1 ;;
esac

export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y software-properties-common
add-apt-repository -y universe
apt-get update
apt-get install -y \
    build-essential cmake pkg-config \
    libcpp-httplib-dev libsqlite3-dev libssl-dev libcrypt-dev \
    nlohmann-json3-dev libboost-system-dev \
    python3 python3-pymysql sqlite3 ca-certificates

echo "[1/5] Сборка MiniVR native server..."
sh scripts/build.sh

echo "[2/5] Подготовка системного пользователя и каталогов..."
if ! id minivr >/dev/null 2>&1; then
    useradd --system --home-dir /var/lib/minivr --shell /usr/sbin/nologin minivr
fi

APP_DIR=/opt/minivr-server
DATA_DIR=/var/lib/minivr
MEDIA_DIR=/srv/minivr/public
CONFIG_DIR=/etc/minivr

install -d -o root -g root -m 0755 "$APP_DIR" "$APP_DIR/web" "$APP_DIR/web/assets" "$APP_DIR/web/native" "$APP_DIR/scripts"
install -d -o minivr -g minivr -m 0750 "$DATA_DIR" "$DATA_DIR/voice" "$DATA_DIR/backups"
install -d -o minivr -g minivr -m 0755 "$MEDIA_DIR" "$MEDIA_DIR/uploads" "$MEDIA_DIR/tiles"
install -d -o root -g root -m 0755 "$CONFIG_DIR"

echo "[3/5] Установка сервера, веб-интерфейса и синхронизации..."
install -m 0755 build/minivr-server "$APP_DIR/minivr-server"
install -m 0644 schema.sql "$APP_DIR/schema.sql"
install -m 0644 web/*.html "$APP_DIR/web/"
(
    cd web/assets
    find . -type f ! -name '*.php' -exec install -D -m 0644 '{}' "$APP_DIR/web/assets/{}" \;
)
(
    cd web/native
    find . -type f ! -name '*.php' -exec install -D -m 0644 '{}' "$APP_DIR/web/native/{}" \;
)
install -m 0644 scripts/sync_site_apply_windows.py scripts/sync_site_windows.py "$APP_DIR/scripts/"

# Keep the application tree read-only for the service account; all mutable
# database, token, log, backup, voice and panorama files live outside /opt.
chown root:root "$APP_DIR" "$APP_DIR/minivr-server" "$APP_DIR/schema.sql"
find "$APP_DIR/web" "$APP_DIR/scripts" -type d -exec chmod 0755 '{}' \;
find "$APP_DIR/web" "$APP_DIR/scripts" -type f -exec chmod 0644 '{}' \;

# Preserve the old /etc configuration when upgrading an earlier installation.
if [ ! -f "$APP_DIR/config.json" ]; then
    if [ -f "$CONFIG_DIR/server.json" ]; then
        install -m 0640 "$CONFIG_DIR/server.json" "$APP_DIR/config.json"
    else
        install -m 0640 config.example.json "$APP_DIR/config.json"
    fi
fi
chown root:minivr "$APP_DIR/config.json"
chmod 0640 "$APP_DIR/config.json"

# Migrate only known legacy defaults; keep custom database/media locations.
python3 - "$APP_DIR/config.json" <<'PY'
import json, pathlib, sys
p = pathlib.Path(sys.argv[1])
cfg = json.loads(p.read_text(encoding="utf-8-sig"))
defaults = {
    "database": "/var/lib/minivr/minivr.sqlite",
    "schema": "/opt/minivr-server/schema.sql",
    "media_root": "/srv/minivr/public",
    "voice_dir": "/var/lib/minivr/voice",
    "web_index": "/opt/minivr-server/web/index.html",
}
for key, value in defaults.items():
    if key not in cfg or not cfg[key]:
        cfg[key] = value
legacy = {
    "schema": {"schema.sql", "web/index.html", "/etc/minivr/schema.sql", "/etc/minivr/web/index.html"},
    "media_root": {"public", "/etc/minivr/public"},
    "voice_dir": {"voice", "data/voice", "/etc/minivr/voice"},
    "web_index": {"index.html", "web/index.html", "/etc/minivr/index.html", "/etc/minivr/web/index.html"},
    "database": {"data/minivr.sqlite", "minivr.sqlite", "/etc/minivr/minivr.sqlite"},
}
for key, values in legacy.items():
    if str(cfg.get(key, "")) in values:
        cfg[key] = defaults[key]
p.write_text(json.dumps(cfg, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
PY

# Create the first local teacher during a fresh installation. Existing accounts
# are never overwritten and upgrades do not ask for credentials again.
echo "[3.5/5] Проверка учётной записи преподавателя..."
python3 - "$APP_DIR/minivr-server" "$APP_DIR/config.json" <<'PY'
import getpass, hashlib, re, secrets, subprocess, sys
server, config = sys.argv[1:3]
probe = subprocess.run([server, "--has-teacher", config], check=True, text=True, capture_output=True).stdout.strip()
if probe == "yes":
    print("Преподаватель уже существует — учётные записи сохранены.")
else:
    print("Первоначальная настройка локального преподавателя.")
    while True:
        username = input("Логин преподавателя: ").strip()
        if re.fullmatch(r"[A-Za-z0-9_.-]{3,64}", username):
            break
        print("Логин: 3–64 латинских символа, цифры, точка, дефис или подчёркивание.")
    display_name = input("ФИО преподавателя: ").strip()
    if not display_name or len(display_name.encode("utf-8")) > 400:
        raise SystemExit("Необходимо указать ФИО (не более 400 байт).")
    group_name = input("Название группы [Основная группа]: ").strip() or "Основная группа"
    while True:
        password = getpass.getpass("Пароль преподавателя (не менее 10 символов): ")
        confirm = getpass.getpass("Повторите пароль: ")
        raw = password.encode("utf-8")
        if password != confirm:
            print("Пароли не совпадают.")
        elif not 10 <= len(raw) <= 72:
            print("Пароль должен занимать от 10 до 72 байт в UTF-8.")
        else:
            break
    salt = secrets.token_bytes(16)
    derived = hashlib.pbkdf2_hmac("sha256", raw, salt, 310000, dklen=32)
    encoded = "pbkdf2_sha256$310000$" + salt.hex() + "$" + derived.hex()
    subprocess.run([server, "--bootstrap-teacher", config, username, display_name, encoded, group_name], check=True)
    del password, confirm, raw, derived, encoded

# Atomic media replacement needs write access to directories, not ownership
# of every potentially large panorama file.
find "$MEDIA_DIR" -type d -exec chown minivr:minivr '{}' \;
if [ -f "$DATA_DIR/minivr.sqlite" ]; then chown minivr:minivr "$DATA_DIR/minivr.sqlite"; fi
find "$DATA_DIR" -maxdepth 1 -type f -exec chown minivr:minivr '{}' \;

echo "[4/5] Установка systemd-службы..."
install -m 0644 systemd/minivr.service /etc/systemd/system/minivr.service
systemctl daemon-reload
systemctl enable minivr
if systemctl is-active --quiet minivr; then
    systemctl restart minivr
fi

echo "[5/5] Готово."
echo "Конфигурация: $APP_DIR/config.json"
echo "База данных:  $DATA_DIR/minivr.sqlite"
echo "Панорамы:     $MEDIA_DIR"
echo "Веб-интерфейс: http://<IP-адрес-этого-компьютера>:8080/"
echo
echo "Первый локальный преподаватель и группа созданы во время установки."
echo "Запустите сервер:"
echo "  sudo systemctl start minivr"
echo "Откройте http://<IP-адрес-этого-компьютера>:8080/classroom и войдите преподавателем."
echo "Для загрузки экскурсий создайте токен на основном сайте и нажмите «С сайта»."
echo "Статус: sudo systemctl status minivr"
echo "Лог:    sudo journalctl -u minivr -f"
