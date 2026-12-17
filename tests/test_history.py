import json
from datetime import date, datetime, timedelta

from agent.history import UsageHistory, display_limits


def test_peaks_survive_reset_and_restart_without_saving_snapshot(tmp_path):
    path = tmp_path / "history.json"
    history = UsageHistory(path)
    day = date(2026, 12, 31)
    history.record({"primary": {"used_percent": 82}, "secondary": {"used_percent": 31},
                    "other": "private"}, day)
    history.record({"primary": {"used_percent": 4}, "secondary": {"used_percent": 39}}, day)
    assert json.loads(path.read_text()) == {"2026-12-31": [82, 39]}
    next_day = day + timedelta(days=1)
    restored = UsageHistory(path)
    restored.record({"primary": {"used_percent": 0}}, next_day)
    assert restored.series(next_day, 0) == [None]*5 + [82, 0]
    assert restored.series(next_day, 1) == [None]*5 + [39, None]
    restored.record({"secondary": {"used_percent": 100}}, day + timedelta(days=7))
    assert set(json.loads(path.read_text())) == {"2027-01-01", "2027-01-07"}


def test_countdown_uses_offsets_and_does_not_mutate_cache(tmp_path):
    history = UsageHistory(tmp_path / "peaks.json")
    now = datetime.fromisoformat("2026-12-16T23:30:00-05:00")
    data = {"primary": {"used_percent": 70, "resets_at": "2026-12-17T05:00:00+00:00"},
            "secondary": None}
    history.record(data, now.date())
    first = display_limits(data, now, history)
    assert first["primary"]["reset_seconds"] == 1800
    assert first["primary"]["peaks"][-1] == 70
    assert first["secondary"] is None
    later = display_limits(data, now + timedelta(minutes=31), history)
    assert later["primary"]["reset_seconds"] == 0
    assert later["primary"]["peaks"][-2:] == [70, None]
    assert set(data["primary"]) == {"used_percent", "resets_at"}


def test_corrupt_or_unwritable_history_preserves_live_data(tmp_path):
    path = tmp_path / "peaks.json"
    path.write_text("{broken")
    history = UsageHistory(path)
    day = date(2026, 12, 16)
    history.path = path / "not-a-directory.json"
    sample = {"secondary": {"used_percent": 90, "resets_at": None}}
    history.record(sample, day)
    assert history.series(day, 1)[-1] == 90
    history.path = path
    history.record(sample, day)
    assert UsageHistory(path).series(day, 1)[-1] == 90
