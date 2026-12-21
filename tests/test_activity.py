"""Only synthetic events; no live API, prompt, conversation or serial port."""
import json
import os
from datetime import date, datetime, timezone
from unittest.mock import Mock

import pytest

from agent.activity import CodexActivity, OpenCodeActivity
from agent.main import PulseAgent


@pytest.fixture
def clock(monkeypatch):
    now = [1_800_000_000]
    monkeypatch.setattr("agent.activity.time.time", lambda: now[0])
    return now


def test_active_never_inherits_previous_success(clock):
    a = OpenCodeActivity()
    session = {"id": "a", "outcome": "succeeded",
               "time": {"busy": clock[0]*1000, "idle": (clock[0]-10)*1000}}
    api = Mock(return_value=[])
    a.observe(session, set(), api)
    assert a.view()["state"] == "idle" and not a.view()["event"]
    a.observe(session, {"a"}, api)
    event = a.view()["event"]
    assert event and a.view()["state"] == "working"
    clock[0] += 6
    a.observe(session, {"a"}, api)
    assert a.view() == {"state": "working", "event": event, "elapsed": 6}
    clock[0] += 10
    a.observe(session, {"a"}, api)
    assert not a.view()["event"]
    clock[0] += 35
    assert a.view()["state"] == "unknown"
    a.observe(session, set(), api)
    assert a.view()["state"] == "idle"


@pytest.mark.parametrize(("outcome", "phase"), [
    ("succeeded", "done"), ("failed", "failed"), ("interrupted", "interrupted"),
])
def test_explicit_fresh_outcome_only(clock, outcome, phase):
    a = OpenCodeActivity()
    session = {"id": "a", "outcome": outcome,
               "time": {"busy": clock[0]*1000, "idle": (clock[0]+2)*1000}}
    clock[0] += 3
    a.observe(session, set(), None)
    assert a.view()["state"] == phase and a.view()["elapsed"] == 2
    assert a.view()["event"] and not a.view(False)["event"]
    clock[0] += 181
    a.observe(session, set(), None)
    assert a.view()["state"] == "idle"


def test_attention_uses_session_scoped_endpoints(clock):
    a = OpenCodeActivity()
    session = {"id": "a"}
    api = Mock(side_effect=[[], [{"sessionID": "a", "id": "f", "title": "secret"}],
                            [{"sessionID": "a", "id": "p"}]])
    a.observe(session, {"a"}, api)
    assert a.view()["state"] == "input" and "secret" not in str(a.view())
    a.observe(session, {"a"}, api)
    assert a.view()["state"] == "approval"
    assert [c.args[0] for c in api.call_args_list] == [
        "/api/session/a/permission", "/api/session/a/form", "/api/session/a/permission"]


def test_pending_items_in_another_active_session_are_scoped(clock):
    a = OpenCodeActivity()
    session = {"id": "a", "time": {"busy": clock[0] * 1000}}
    def api(path, timeout_s=0):
        if path.endswith("/form"):
            return [{"sessionID": "b", "id": "form-b"}]
        return []
    a.observe(session, {"a", "b"}, api)
    assert a.view()["state"] == "input"
    a.observe(session, {"a"}, api)
    assert a.view()["state"] == "working"


def test_codex_only_tails_new_envelopes_and_handles_split_lines(tmp_path, clock):
    root = tmp_path / "sessions"
    a = CodexActivity(root)
    a.poll()
    assert a.view()["state"] == "unknown"
    path = root / date.today().strftime("%Y/%m/%d") / "rollout-1.jsonl"
    path.parent.mkdir(parents=True)

    def event(kind, offset=0, envelope="event_msg"):
        ts = datetime.fromtimestamp(clock[0]+offset, timezone.utc).isoformat()
        return (json.dumps({"timestamp": ts, "type": envelope,
                            "payload": {"type": kind, "text": "private"}})+"\n").encode()

    path.write_bytes(event("task_started", -60)+event("task_complete", -10))
    a.poll()
    assert a.view()["state"] == "idle"
    start = event("task_started")
    with path.open("ab") as stream:
        stream.write(start[:40])
    a.poll()
    assert not a.view()["event"]
    with path.open("ab") as stream:
        stream.write(start[40:]+event("task_complete", envelope="response_item"))
    a.poll()
    assert a.view()["state"] == "working"
    clock[0] += 9
    with path.open("ab") as stream:
        stream.write(event("turn_aborted")+event("task_complete"))
    a.poll()
    assert a.view()["state"] == "interrupted" and a.view()["elapsed"] == 9
    assert set(a.view()) == {"state", "elapsed", "event"}


def test_codex_ordinal_recovers_only_open_turn_at_startup(tmp_path, clock):
    path = tmp_path / date.today().strftime("%Y/%m/%d") / "rollout-cli.jsonl"
    path.parent.mkdir(parents=True)

    def event(n, kind, offset):
        ts = datetime.fromtimestamp(clock[0]+offset, timezone.utc).isoformat()
        return json.dumps({"timestamp": ts, "ordinal": n, "type": "event_msg",
                           "payload": {"type": kind}}) + "\n"

    history = event(1, "task_started", -90) + "x"*530000 + "\n" + event(2, "task_complete", -70)
    path.write_text(history)
    os.utime(path, (clock[0], clock[0]))
    a = CodexActivity(tmp_path)
    a.poll()
    assert a.view()["state"] == "idle" and not a.view()["event"]
    path.write_text(history + event(3, "task_started", -30))
    os.utime(path, (clock[0], clock[0]))
    a = CodexActivity(tmp_path)
    a.poll()
    assert a.view()["state"] == "working" and a.view()["elapsed"] == 30
    with path.open("a") as f:
        f.write(event(4, "task_complete", 0))
    a.poll()
    assert a.view()["state"] == "done" and a.view()["elapsed"] == 30


def test_diagnostic_never_announces_tasks():
    agent = PulseAgent()
    agent.codex_activity.publish("working", "private-ID")
    agent.touch_diagnostic = True
    snapshot = agent.get_snapshot()["activity"]
    assert not snapshot["codex"]["event"]
    assert "private-ID" not in str(snapshot)
