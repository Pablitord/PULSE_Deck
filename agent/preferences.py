"""Local profile store. Only the display subset is shared over USB."""
from __future__ import annotations

import json
import os
import tempfile
import threading
from copy import deepcopy
from pathlib import Path

if __package__:
    from .launcher import APPS
else:
    from launcher import APPS

FILE = Path(__file__).resolve().parents[1] / ".pulse" / "settings.json"
PROFILES = ("Trabajo", "Silencioso", "Diagnóstico")
ACCENTS = ("Azul", "Violeta", "Turquesa", "Coral")
OPTIONS = {
    "brightness": tuple(range(10, 101, 10)),
    "light": (False, True), "accent": tuple(range(len(ACCENTS))),
    "symbols": (True, False), "motion": (True, False), "home": (True, False),
    "idle": (0, 1, 3, 5, 10, 15, 30), "banner": (3, 5, 8, 12, 15),
    "alerts": (True, False), "opencode": (5, 8, 10, 15), "codex": (30, 60, 120, 300),
}
BASE = {k: values[0] for k, values in OPTIONS.items()}
BASE.update(brightness=100, idle=3, banner=8, codex=60)
DEFAULTS = (BASE, dict(BASE, brightness=40, alerts=False, motion=False, idle=1, accent=1),
            dict(BASE, idle=0, codex=30, banner=12, accent=2))
DISPLAY = ("brightness", "light", "accent", "symbols", "motion", "home", "idle", "banner", "alerts")
TOUCH = ("brightness", "light", "accent")


def valid(key, value):
    choices = OPTIONS.get(key, ())
    return bool(choices) and type(value) is type(choices[0]) and value in choices


def valid_target(key, value):
    return (key in APPS and isinstance(value, str) and 0 < len(value) <= 512
            and Path(value).is_absolute() and value.lower().endswith(".exe")
            and not value.startswith(("\\\\", "//")) and not any(c in value for c in '"\r\n\0'))


def load(path=FILE):
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        data = {}
    if not isinstance(data, dict):
        data = {}
    active = data.get("profile")
    profiles = {}
    for i, name in enumerate(PROFILES):
        saved = data.get(name)
        profiles[name] = DEFAULTS[i].copy()
        if isinstance(saved, dict):
            profiles[name].update({k: v for k, v in saved.items() if valid(k, v)})
    apps = data.get("apps")
    profiles["apps"] = {k: v for k, v in apps.items() if valid_target(k, v)} if isinstance(apps, dict) else {}
    profiles["profile"] = active if active in PROFILES else PROFILES[0]
    return profiles


class Preferences:
    """Publish complete immutable-by-convention copies to monitor threads."""

    def __init__(self, path=FILE):
        self.path = path
        self.lock = threading.Lock()
        self.data = load(path)

    @property
    def current(self):
        data = self.data
        return data[data["profile"]]

    def display(self):
        data = self.data
        name = data["profile"]
        return {"profile": PROFILES.index(name), **{k: data[name][k] for k in DISPLAY}}

    def save(self, changes):
        # One writer in the tray, shared by USB and the configuration window.
        with self.lock:
            data = deepcopy(self.data)
            for key, value in changes.items():
                if key in PROFILES and all(valid(k, v) for k, v in value.items()):
                    data[key].update(value)
                elif key == "profile" and value in PROFILES:
                    data[key] = value
                elif key == "apps" and all(valid_target(k, v) for k, v in value.items()):
                    data[key] = value.copy()
                else:
                    raise ValueError("Ajuste no válido")
            if data == self.data:
                return
            self.path.parent.mkdir(parents=True, exist_ok=True)
            with tempfile.NamedTemporaryFile(dir=self.path.parent, delete=False) as f:
                temp = Path(f.name)
            try:
                temp.write_text(json.dumps(data, indent=2, ensure_ascii=False), encoding="utf-8")
                os.replace(temp, self.path)
            finally:
                temp.unlink(missing_ok=True)
            self.data = data

    def from_deck(self, payload):
        if set(payload) != {"profile", "key", "value"}:
            return
        i, key, value = payload["profile"], payload["key"], payload["value"]
        if type(i) is not int or i != PROFILES.index(self.data["profile"]):
            return
        if key in TOUCH and valid(key, value):
            self.save({PROFILES[i]: {key: value}})
