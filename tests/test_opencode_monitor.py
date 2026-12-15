"""Tests for OpenCode monitor (no AI requests, all subprocess mocked)."""

from __future__ import annotations

from agent.opencode_monitor import OpenCodeMonitor


class FakeMonitor(OpenCodeMonitor):
    def __init__(self, responses):
        super().__init__()
        self.responses = list(responses)
        self.calls: list[str] = []

    def _api_get(self, path: str, timeout_s: float = 20.0):
        self.calls.append(path)
        if not self.responses:
            raise AssertionError(f"unexpected call: {path}")
        item = self.responses.pop(0)
        if isinstance(item, Exception):
            raise item
        return item


def sample_models():
    return [
        {
            "providerID": "opencode",
            "id": "big-pickle",
            "name": "Big Pickle",
            "limit": {"context": 200000, "input": 150000},
        }
    ]


def sample_session(updated=100, model_id="big-pickle"):
    return {
        "id": "ses_test1",
        "title": "Test Session",
        "time": {"updated": updated},
        "model": {"providerID": "opencode", "id": model_id, "variant": "default"},
    }


def sample_context(used_input=1000, used_output=200, cache_read=300, cache_write=0):
    return {
        "messages": [
            {
                "type": "assistant",
                "model": {"providerID": "opencode", "id": "big-pickle"},
                "tokens": {
                    "input": used_input,
                    "output": used_output,
                    "cache": {"read": cache_read, "write": cache_write},
                },
            }
        ]
    }


def test_status_idle_when_no_sessions():
    m = FakeMonitor([
        [],  # active
        [],  # sessions
    ])
    out = m.get_status()
    assert out["status"] == "idle"
    assert out["session"] is None
    assert out["quota"] is None
    assert m.calls == ["/api/session/active", "/api/session"]


def test_status_active_session_with_context():
    m = FakeMonitor([
        ["ses_test1"],      # active
        sample_session(),   # session
        sample_models(),    # models
        sample_context(),   # context
    ])
    out = m.get_status()
    assert out["status"] == "active"
    assert out["session"]["id"] == "ses_test1"
    assert out["model"]["name"] == "Big Pickle"
    assert out["context"]["used_tokens"] == 1500
    assert out["context"]["max_tokens"] == 200000
    assert out["context"]["used_percent"] == 0.75
    assert out["context"]["remaining_percent"] == 99.25
    assert out["context"]["estimated"] is True


def test_context_cache_reused_for_same_active_session():
    m = FakeMonitor([
        ["ses_test1"], sample_session(updated=100), sample_models(), sample_context(),
        ["ses_test1"], sample_session(updated=100),  # same session/time/model -> should not fetch model/context
    ])
    out1 = m.get_status()
    out2 = m.get_status()
    assert out1["context"]["used_tokens"] == 1500
    assert out2["context"]["used_tokens"] == 1500
    assert m.calls.count("/api/model") == 1
    assert m.calls.count("/api/session/ses_test1/context") == 1


def test_context_cache_invalidated_when_session_updates():
    m = FakeMonitor([
        ["ses_test1"], sample_session(updated=100), sample_models(), sample_context(100, 0, 0, 0),
        ["ses_test1"], sample_session(updated=101), sample_context(999, 0, 0, 0),  # model catalog cached
    ])
    out1 = m.get_status()
    out2 = m.get_status()
    assert out1["context"]["used_tokens"] == 100
    assert out2["context"]["used_tokens"] == 999
    assert m.calls.count("/api/model") == 1
    assert m.calls.count("/api/session/ses_test1/context") == 2


def test_invalid_session_id_rejected():
    m = FakeMonitor([])
    try:
        m.get_session("../bad")
        assert False, "expected ValueError"
    except ValueError:
        pass


def test_context_ignores_mismatched_model():
    m = FakeMonitor([
        ["ses_test1"],
        sample_session(model_id="big-pickle"),
        sample_models(),
        {"messages": [{"type": "assistant", "model": {"providerID": "opencode", "id": "other"}, "tokens": {"input": 1, "output": 1}}]},
    ])
    out = m.get_status()
    assert out["context"]["used_tokens"] is None
    assert out["context"]["max_tokens"] == 200000
