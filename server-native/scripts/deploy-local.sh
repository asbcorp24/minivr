#!/bin/sh
# Deploy an already-built-from-source MiniVR native server to its installed
# directory. Safe for upgrades: config.json, SQLite, voice and panorama data
# are never replaced.
set -eu

SERVER_DIR="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
APP_DIR="${APP_DIR:-/opt/minivr-server}"
SERVICE="${SERVICE:-minivr}"

if [ "$(id -u)" -ne 0 ]; then
    echo "Запустите от root: sudo sh $0" >&2
    echo "Другой каталог установки: sudo APP_DIR=/путь sh $0" >&2
    exit 1
fi
if [ ! -f "$APP_DIR/config.json" ]; then
    echo "Не найден $APP_DIR/config.json. Укажите APP_DIR установленного сервера." >&2
    exit 1
fi
for file in web/index.html web/classroom.html web/https.html; do
    if [ ! -f "$SERVER_DIR/$file" ]; then
        echo "Не найден файл $SERVER_DIR/$file" >&2
        exit 1
    fi
done

echo "[1/4] Сборка MiniVR для текущей системы..."
if [ -n "${SUDO_USER:-}" ] && [ "$SUDO_USER" != root ] && command -v runuser >/dev/null 2>&1; then
    runuser -u "$SUDO_USER" -- sh -c 'cd "$1" && sh scripts/build.sh' sh "$SERVER_DIR"
else
    cd "$SERVER_DIR"
    sh scripts/build.sh
fi

# The build may have run in a runuser subshell, leaving this script in the
# caller's working directory (often the repository root). All deploy paths
# below are relative to server-native, so normalize the working directory.
cd "$SERVER_DIR"

echo "[2/4] Обновление исполняемого файла..."
install -o root -g root -m 0755 build/minivr-server "$APP_DIR/minivr-server"

echo "[3/4] Обновление HTML-страниц и веб-ресурсов..."
install -d -o root -g root -m 0755 "$APP_DIR/web" "$APP_DIR/web/assets" "$APP_DIR/web/native"
install -o root -g root -m 0644 web/*.html "$APP_DIR/web/"
(
    cd web/assets
    find . -type f ! -name '*.php' -exec install -D -o root -g root -m 0644 '{}' "$APP_DIR/web/assets/{}" \;
)
(
    cd web/native
    find . -type f ! -name '*.php' -exec install -D -o root -g root -m 0644 '{}' "$APP_DIR/web/native/{}" \;
)

echo "[4/4] Перезапуск локального сервера..."
if command -v systemctl >/dev/null 2>&1 && systemctl list-unit-files "${SERVICE}.service" --no-legend 2>/dev/null | grep -q "${SERVICE}.service"; then
    systemctl restart "$SERVICE"
    systemctl --no-pager --full status "$SERVICE" || true
else
    echo "Служба ${SERVICE}.service не найдена."
    echo "Перезапустите MiniVR вручную, остановив старый процесс и запустив обновлённый сервер."
fi

echo
echo "Обновление завершено. Конфигурация и пользовательские данные сохранены."
echo "Проверьте: http://<IP-Radxa>:8080/ и страницу /https."
