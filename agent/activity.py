"""Transient task notifications. Only phase, elapsed seconds and event number cross USB."""
from __future__ import annotations

import os
import re
import subprocess
import time
from datetime import date, datetime
from pathlib import Path

TERMINAL = {"done", "failed", "interrupted"}
OUTCOMES = {"succeeded": "done", "failed": "failed", "interrupted": "interrupted"}


class Activity:
    """One provider, one writer. Publish immutable samples to the USB thread."""

    def __init__(self):
        self.sample = ("unknown", None, 0, 0, 0, 0)
        self.sequence = int.from_bytes(os.urandom(4), "little")

    def publish(self, phase, key=None, start=0, end=0):
        now = time.time()
        old, old_key, _, _, changed, _ = self.sample
        if (phase, key) != (old, old_key):
            self.sequence = (self.sequence + 1) & 0xffffffff or 1
            changed = now
        self.sample = (phase, key, start, end, changed, now)

    def view(self, enabled=True):
        phase, _, start, end, changed, sampled = self.sample
        now = time.time()
        if not 0 <= now - sampled < 30:
            return {"state": "unknown"}
        if phase in TERMINAL and now - changed > 180:
            return {"state": "idle"}
        elapsed = max(0, int((end or now) - start)) if start else 0
        notify = enabled and phase not in ("idle", "unknown") and 0 <= now-changed < 12
        return {"state": phase, "elapsed": elapsed, "event": self.sequence if notify else 0}


class OpenCodeActivity(Activity):
    def __init__(self):
        super().__init__()
        self.since = time.time()

    def observe(self, session, active, api_get):
        sid = session.get("id")
        stamps = session.get("time") or {}
        start = (stamps.get("busy") or 0) / 1000
        end = (stamps.get("idle") or 0) / 1000
        if sid in active:
            # Pending items are scoped by session; the global list is filtered
            # by the server's working directory and can miss this session.
            for resource, phase in (("permission", "approval"), ("form", "input")):
                for active_id in sorted(active):
                    try:
                        pending = api_get(f"/api/session/{active_id}/{resource}", timeout_s=3)
                    except (RuntimeError, OSError, subprocess.TimeoutExpired):
                        continue
                    if not isinstance(pending, list):
                        continue
                    for item in pending:
                        if not isinstance(item, dict):
                            continue
                        if item.get("sessionID", active_id) != active_id:
                            continue
                        start_for_item = start if active_id == sid else 0
                        self.publish(phase, item.get("id", active_id), start_for_item)
                        return
            # An active session can still carry the previous turn's outcome.
            self.publish("working", (sid, start), start)
            return
        phase = OUTCOMES.get(session.get("outcome"))
        if phase and end >= start and end >= self.since:
            self.publish(phase, (sid, end), start, end)
        else:
            self.publish("idle")


# Match only the envelope at the beginning of a new rollout record. Never
# deserialize messages, tool arguments, or model output into the monitor.
EVENT = re.compile(
    rb'^\s*\{\s*"timestamp"\s*:\s*"([0-9T:.+Z-]+)"\s*,'
    rb'(?:\s*"ordinal"\s*:\s*[0-9]+\s*,)?\s*"type"\s*:\s*"event_msg"'
    rb'\s*,\s*"payload"\s*:\s*\{\s*"type"\s*:\s*"([a-z_]+)"'
)


class CodexActivity(Activity):
    """Recover recent open turns, then tail local CLI event envelopes."""

    def __init__(self, root=None):
        super().__init__()
        self.root = root or Path(os.getenv("CODEX_HOME") or Path.home()/".codex") / "sessions"
        self.since = time.time()
        self.offsets = {}
        self.running = {}
        self.last = None
        self.scan_at = 0
        self.previous_sizes = {}

    def _event(self, path, prefix):
        match = EVENT.match(prefix)
        if not match:
            return
        try:
            stamp = datetime.fromisoformat(match[1].decode("ascii")).timestamp()
        except (ValueError, OverflowError, OSError):
            return
        if stamp < self.since - 6*3600 or stamp > time.time() + 10:
            return
        kind = match[2]
        if kind == b"task_started":
            self.running[path] = stamp
        elif kind in (b"task_complete", b"turn_aborted", b"error", b"task_failed"):
            start = self.running.pop(path, 0)
            # A historical end clears its start without replaying the alert.
            if not start or stamp < self.since or stamp < start:
                return
            phase = {b"task_complete": "done", b"turn_aborted": "interrupted"}.get(kind, "failed")
            if not self.last or stamp >= self.last[0]:
                self.last = (stamp, start, phase)

    def _read(self, path):
        size = path.stat().st_size
        pos, prefix = self.offsets.get(path, (0, b""))
        if size < pos:
            pos, prefix = 0, b""
            self.running.pop(path, None)
        if size == pos:
            return
        with path.open("rb") as stream:
            stream.seek(pos)
            # Drain the snapshot before publishing: a later chunk may close
            # a turn that appeared active in the first chunk.
            while pos < size:
                chunk = stream.read(min(size - pos, 512 * 1024))
                if not chunk:
                    break
                pieces = chunk.split(b"\n")
                for piece in pieces[:-1]:
                    self._event(path, (prefix + piece[:256])[:256])
                    prefix = b""
                prefix = (prefix + pieces[-1][:256])[:256]
                pos += len(chunk)
        self.offsets[path] = (pos, prefix)

    def poll(self):
        if not self.root.is_dir():
            self.publish("unknown")
            return
        now = time.time()
        # Check dormant files once a minute. At startup inspect only a
        # bounded tail of recently updated sessions, including older folders.
        if now >= self.scan_at:
            sizes = {}
            for path in self.root.glob("*/*/*/rollout-*.jsonl"):
                stat = path.stat()
                sizes[path] = stat.st_size
                if stat.st_mtime >= self.since - 300 and path not in self.offsets:
                    pos = self.previous_sizes.get(path, max(0, stat.st_size - 4*1024*1024))
                    self.offsets[path] = (pos, b"")
                elif stat.st_mtime < now-3600 and path not in self.running:
                    self.offsets.pop(path, None)
            self.previous_sizes = sizes
            self.scan_at = now + 60
        today = self.root / date.today().strftime("%Y/%m/%d")
        for path in today.glob("rollout-*.jsonl"):
            self.offsets.setdefault(path, (self.previous_sizes.get(path, 0), b""))
        for path in list(self.offsets):
            try:
                self._read(path)
            except FileNotFoundError:
                self.offsets.pop(path, None)
                self.running.pop(path, None)
        self.running = {p: t for p, t in self.running.items() if now - t < 6*3600}
        if self.running:
            start = max(self.running.values())
            self.publish("working", start, start)
        elif self.last:
            end, start, phase = self.last
            self.publish(phase, end, start, end)
        else:
            self.publish("idle")

    def run(self, stop):
        while not stop.is_set():
            try:
                self.poll()
            except OSError:
                self.publish("unknown")
            stop.wait(3)
