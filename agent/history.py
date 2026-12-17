"""Seven local calendar days of Codex peaks. Never persist monitor snapshots."""
from __future__ import annotations

import json
import math
from datetime import date, datetime, timedelta
from pathlib import Path

FIELDS = ("primary", "secondary")
DEFAULT_PATH = Path(__file__).resolve().parents[1] / ".pulse" / "codex-peaks.json"


def _dates(today: date) -> list[str]:
    return [(today - timedelta(days=n)).isoformat() for n in range(6, -1, -1)]


class UsageHistory:
    def __init__(self, path: Path = DEFAULT_PATH):
        self.path = path
        self.days = {}
        self._retry = False
        try:
            saved = json.loads(path.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            return
        if isinstance(saved, dict):
            for key, row in saved.items():
                if (isinstance(row, list) and len(row) == 2 and
                        all(v is None or type(v) is int and 0 <= v <= 100 for v in row)):
                    self.days[key] = row

    def record(self, data: dict, today: date) -> None:
        """Single writer (Codex monitor). Readers always see a complete set."""
        keys = _dates(today)
        days = {k: self.days[k] for k in keys if k in self.days}
        peaks = list(days.get(keys[-1], [None, None]))
        for i, field in enumerate(FIELDS):
            value = (data.get(field) or {}).get("used_percent")
            if type(value) in (int, float) and 0 <= value <= 100:
                peaks[i] = max(peaks[i] or 0, int(value + 0.5))
        if peaks != [None, None]:
            days[keys[-1]] = peaks
        if days == self.days and not self._retry:
            return
        self.days = days
        try:
            self.path.parent.mkdir(parents=True, exist_ok=True)
            tmp = self.path.with_suffix(".tmp")
            tmp.write_text(json.dumps(days), encoding="utf-8")
            tmp.replace(self.path)
            self._retry = False
        except OSError:
            self._retry = True  # Keep live readings available, retry on the next poll.

    def series(self, today: date, index: int) -> list[int | None]:
        days = self.days
        return [days.get(k, (None, None))[index] for k in _dates(today)]


def display_limits(data: dict, now: datetime, history: UsageHistory | None) -> dict:
    """Build a fresh wire copy so a countdown never modifies cached readings."""
    result = data.copy()
    for i, field in enumerate(FIELDS):
        limit = data.get(field)
        if not isinstance(limit, dict):
            continue
        row = result[field] = limit.copy()
        if history:
            row["peaks"] = history.series(now.date(), i)
        try:
            reset = datetime.fromisoformat(limit["resets_at"])
            row["reset_seconds"] = max(0, math.ceil((reset - now).total_seconds()))
        except (KeyError, TypeError, ValueError):
            pass
    return result
