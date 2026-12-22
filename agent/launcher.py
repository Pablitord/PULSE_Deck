"""Windows app launcher. The USB peer can select an ID, never a command."""
from __future__ import annotations

import json
import queue
import threading
import time
from collections import deque
from pathlib import Path
from typing import Callable

APPS = {a["id"]: a for a in json.loads(Path(__file__).with_name("apps.json").read_text("utf-8"))}


def open_app(app_id: str, overrides=None) -> None:
    import pythoncom
    from win32com.shell import shell, shellcon

    target = (overrides or {}).get(app_id, APPS[app_id]["target"])
    if Path(target).is_absolute():
        if not Path(target).is_file():
            raise FileNotFoundError(target)
    else:
        target = "shell:AppsFolder\\" + target
    pythoncom.CoInitialize()
    try:
        item, _ = shell.SHParseDisplayName(target, 0)
        shell.ShellExecuteEx(
            fMask=(shellcon.SEE_MASK_INVOKEIDLIST | shellcon.SEE_MASK_FLAG_NO_UI |
                   shellcon.SEE_MASK_FLAG_DDEWAIT),
            lpIDList=item, nShow=1,
        )
    finally:
        pythoncom.CoUninitialize()


class Launcher:
    """Keep Shell calls off the serial reader. No replay after a disconnect."""

    def __init__(self, serial, opener: Callable[[str], None] = open_app):
        self.serial = serial
        self.opener = opener
        self.pending = queue.Queue(maxsize=1)
        self.recent = deque(maxlen=32)
        self.last_tap = float("-inf")
        self.last_connection = None

    def _reply(self, request_id, result):
        self.serial.send("launch_result", {"request_id": request_id, "result": result})

    def submit(self, payload: dict) -> None:
        request_id = payload.get("request_id")
        app = payload.get("app")
        if type(request_id) is not int or not 0 < request_id <= 0xFFFFFFFF:
            return
        if (not isinstance(app, str) or app not in APPS or
                set(payload) != {"request_id", "app"}):
            self._reply(request_id, "unknown")
            return
        if self.last_connection != self.serial.connection_id:
            self.recent.clear()
            self.last_connection = self.serial.connection_id
        if request_id in self.recent:
            return
        self.recent.append(request_id)
        now = time.monotonic()
        if now - self.last_tap < 0.45 or not self.pending.empty():
            self._reply(request_id, "busy")
            return
        self.last_tap = now
        self.pending.put_nowait((request_id, app, now, self.serial.connection_id))

    def run(self, stop: threading.Event) -> None:
        while not stop.is_set():
            try:
                request_id, app, when, connection = self.pending.get(timeout=0.25)
            except queue.Empty:
                continue
            if stop.is_set() or connection != self.serial.connection_id or not self.serial.connected:
                continue
            if time.monotonic() - when > 2:
                self._reply(request_id, "busy")
                continue
            try:
                self.opener(app)
                result = "accepted"
            except Exception:
                result = "failed"
            if connection == self.serial.connection_id:
                self._reply(request_id, result)
