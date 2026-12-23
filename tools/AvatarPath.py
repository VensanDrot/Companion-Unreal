"""Use an explicit local model or the last Companion desktop selection."""
import json
import os
from pathlib import Path
import re


def selected_model():
    if os.getenv("COMPANION_AVATAR"):
        path = Path(os.environ["COMPANION_AVATAR"]).resolve()
    else:
        folder = Path(os.environ["LOCALAPPDATA"]) / "Companion/characters/default/avatars"
        library = json.loads((folder / "library.json").read_text(encoding="utf-8-sig"))
        key = library["active"]
        if not re.fullmatch("[0-9a-fA-F]{64}", key):
            raise ValueError("Invalid saved model ID")
        entry = next(m for m in library["models"] if m["id"] == key)
        path = folder / (key + (".glb" if entry["format"] == "GLB" else ".vrm"))
    if not path.is_file() or path.suffix.lower() not in {".vrm", ".glb"}:
        raise ValueError("Choose a local .vrm or .glb using COMPANION_AVATAR")
    return path
