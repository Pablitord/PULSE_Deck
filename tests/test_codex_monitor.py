"""Tests for Codex monitor."""

from __future__ import annotations

import io
import json

from agent.codex_monitor import _parse_limit, _result_from_limits, get_codex_limits


class FakeStdin:
    def __init__(self):
        self.writes: list[str] = []
        self.closed = False
    def write(self, s):
        self.writes.append(s)
    def flush(self):
        pass
    def close(self):
        self.closed = True


class FakeStdout(io.StringIO):
    pass


class FakeProcess:
    def __init__(self, lines):
        self.stdin = FakeStdin()
        self.stdout = io.StringIO("".join(lines))
        self.pid = 12345
        self._waited = False
        self._returncode = None
    def poll(self):
        return self._returncode
    def wait(self, timeout=None):
        self._waited = True
        self._returncode = 0
        return 0
    def terminate(self):
        self._returncode = -1
    def kill(self):
        self._returncode = -9


def test_parse_limit_normalizes():
    limit = {"usedPercent": 26.5, "windowDurationMins": 300, "resetsAt": 1760000000}
    parsed = _parse_limit(limit)
    assert parsed["used_percent"] == 26.5
    assert parsed["remaining_percent"] == 73.5
    assert parsed["window_minutes"] == 300
    assert parsed["resets_at"] is not None


def test_parse_limit_none():
    assert _parse_limit(None) is None
    assert _parse_limit({}) is None


def test_weekly_only_is_not_a_five_hour_limit():
    result = _result_from_limits({"rateLimits": {
        "primary": {"usedPercent": 12, "windowDurationMins": 10080},
    }})
    assert result["primary"] is None
    assert result["secondary"]["remaining_percent"] == 88


def test_result_from_limits():
    payload = {
        "rateLimits": {
            "planType": "pro",
            "primary": {"usedPercent": 0, "windowDurationMins": 300, "resetsAt": 1760000000},
            "secondary": {"usedPercent": 74, "windowDurationMins": 10080, "resetsAt": 1760000000},
        }
    }
    out = _result_from_limits(payload)
    assert out["provider"] == "Codex"
    assert out["plan"] == "pro"
    assert out["primary"]["remaining_percent"] == 100.0
    assert out["secondary"]["remaining_percent"] == 26.0


def test_get_codex_limits_reads_app_server(monkeypatch):
    lines = [
        json.dumps({"id": 1, "result": {"userAgent": "codex"}}) + "\n",
        json.dumps({"id": 2, "result": {"rateLimits": {"planType": "pro", "primary": {"usedPercent": 10, "windowDurationMins": 300}, "secondary": {"usedPercent": 20, "windowDurationMins": 10080}}}}) + "\n",
    ]
    fake = FakeProcess(lines)

    monkeypatch.setattr("agent.codex_monitor._codex_command", lambda: ["codex", "app-server"])
    monkeypatch.setattr("agent.codex_monitor.subprocess.Popen", lambda *a, **k: fake)

    data = get_codex_limits(timeout_s=2)
    assert data["plan"] == "pro"
    assert data["primary"]["used_percent"] == 10.0
    # initialize, initialized notification, rateLimits/read
    sent = [json.loads(x) for x in fake.stdin.writes]
    assert sent[0]["method"] == "initialize"
    assert sent[1]["method"] == "initialized"
    assert sent[2]["method"] == "account/rateLimits/read"
    assert fake.stdin.closed is True


def test_get_codex_limits_error_response(monkeypatch):
    lines = [
        json.dumps({"id": 1, "result": {}}) + "\n",
        json.dumps({"id": 2, "error": {"message": "boom"}}) + "\n",
    ]
    fake = FakeProcess(lines)
    monkeypatch.setattr("agent.codex_monitor._codex_command", lambda: ["codex"])
    monkeypatch.setattr("agent.codex_monitor.subprocess.Popen", lambda *a, **k: fake)

    try:
        get_codex_limits(timeout_s=2)
        assert False, "expected error"
    except Exception as e:
        assert "boom" in str(e)
