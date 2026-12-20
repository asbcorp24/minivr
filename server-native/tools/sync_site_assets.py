#!/usr/bin/env python3
"""Synchronize the native server's static viewer runtime from the website assets.

The website is the source of truth for panorama rendering, education, audio guide,
stereo tasks, spherical drawing, music and their dependencies. Native-only
classroom/student page controllers are preserved as thin transport adapters.
"""
from __future__ import annotations

import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "public" / "assets"
DEST = Path(__file__).resolve().parents[1] / "web" / "assets"
PRESERVE = {"classroom.js", "student.js"}
REQUIRED = (
    "viewer.js",
    "viewer.css",
    "education-player.js",
    "education-stereo.js",
    "classroom-ink.js",
    "classroom-voice.js",
    "tour-audio-guide.js",
    "stereo-hotspot-viewer.js",
    "music-player.js",
)

def main() -> int:
    if not SOURCE.is_dir():
        raise SystemExit(f"Website assets directory not found: {SOURCE}")
    DEST.mkdir(parents=True, exist_ok=True)
    copied = 0
    for source in SOURCE.rglob("*"):
        if not source.is_file():
            continue
        relative = source.relative_to(SOURCE)
        if len(relative.parts) == 1 and relative.name in PRESERVE:
            continue
        target = DEST / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, target)
        copied += 1
    missing = [name for name in REQUIRED if not (DEST / name).is_file()]
    if missing:
        raise SystemExit("Required website viewer assets are missing: " + ", ".join(missing))
    print(f"[ASSETS] Website runtime synchronized: {copied} files")
    print(f"[ASSETS] Source: {SOURCE}")
    print(f"[ASSETS] Destination: {DEST}")
    print("[ASSETS] Preserved native classroom.js and student.js adapters")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
