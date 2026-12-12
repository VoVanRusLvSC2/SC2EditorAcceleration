"""Optional machine-local dependency paths, overridden by the environment."""
import json
import os
from pathlib import Path

ROOT = Path(__file__).resolve().parent
GAME = Path(os.getenv("SC2_INSTALL", r"C:\Program Files (x86)\StarCraft II"))


def dependency_path(name, default):
    if os.environ.get(name):
        return Path(os.environ[name])
    try:
        paths = json.loads((ROOT / ".work/local-paths.json").read_text("utf-8-sig"))
    except FileNotFoundError:
        return default
    return Path(paths[name]) if paths.get(name) else default
