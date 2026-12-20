#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
python3 tools/sync_site_assets.py
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j "${JOBS:-2}"
