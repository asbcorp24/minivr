"""Local settings, outside the repository. Secrets are stored as plaintext."""
import json
import os
import tempfile
from pathlib import Path

SETTINGS_PATH = Path(os.environ.get("LOCALAPPDATA") or (Path.home() / ".config")) / "MiniVR" / "description-editor.json"

def load_settings():
    try:
        data = json.loads(SETTINGS_PATH.read_text(encoding="utf-8"))
    except FileNotFoundError:
        return {}
    if not isinstance(data, dict):
        raise ValueError("Invalid settings file")
    return {k: v for k, v in data.items() if isinstance(v, str)}

def save_settings(**updates):
    data = load_settings()
    data.update(updates)
    SETTINGS_PATH.parent.mkdir(parents=True, exist_ok=True)
    fd, name = tempfile.mkstemp(prefix=".settings-", dir=SETTINGS_PATH.parent)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            json.dump(data, f, ensure_ascii=False, indent=2)
        os.replace(name, SETTINGS_PATH)
    finally:
        if os.path.exists(name):
            os.unlink(name)
    return SETTINGS_PATH
