#!/bin/sh
set -eu
cd "$(dirname "$0")"
if [ "$(id -u)" != 0 ]; then
    exec sudo sh "$PWD/sync_linux.sh" "$@"
fi
if [ ! -r /var/lib/minivr-sync/token ]; then
    python3 sync_site.py --setup
fi
exec python3 sync_site.py --jobs 1 --delay 20 "$@"
