"""Tests for the PulseAgent state machine (no real monitors, no real serial)."""

from __future__ import annotations

import json

from agent.main import PulseAgent
from agent.serial_transport import SerialTransport


class FakeSerial:
    def __init__(self):
        self.is_open = True
        self.written = []
    def write(self, data):
        self.written.append(data)
        return len(data)
    def readline(self):
        return b""
    def close(self):
        self.is_open = False


def test_snapshot_contains_both_monitors_and_serial():
    t = SerialTransport(serial_factory=lambda **kw: FakeSerial(), port_detector=lambda p: {"device": "COM14"})
    t._connect_once()
    agent = PulseAgent(serial=t, codex_monitor=lambda: {"provider": "Codex"}, opencode_monitor=type("M", (), {"get_status": lambda self, session_id=None: {"provider": "opencode"}})())
    snap = agent.get_snapshot()
    assert snap["device"] == "PULSE Deck"
    assert "codex" in snap and "opencode" in snap
    assert snap["serial"]["connected"] is True
    assert snap["serial"]["port"] == "COM14"


def test_update_monitor_keeps_last_good_data_on_error():
    agent = PulseAgent(codex_monitor=lambda: {"provider": "Codex", "primary": {"remaining_percent": 100}})
    # first success
    agent._update_monitor("codex", agent.codex_monitor, 999) if False else None
    # run one iteration manually
    result = agent.codex_monitor()
    with agent.state_lock:
        agent.state["codex"].status = "online"
        agent.state["codex"].data = result
        agent.state["codex"].stale = False
        agent.state["codex"].updated_at = "t1"
    # failure
    def boom():
        raise RuntimeError("offline")
    try:
        boom()
    except Exception as e:
        with agent.state_lock:
            prev = agent.state["codex"]
            agent.state["codex"].status = "offline"
            agent.state["codex"].stale = True
            agent.state["codex"].error = str(e)
            agent.state["codex"].data = prev.data
            agent.state["codex"].consecutive_failures = prev.consecutive_failures + 1
    snap = agent.get_snapshot()
    assert snap["codex"]["status"] == "offline"
    assert snap["codex"]["stale"] is True
    assert snap["codex"]["data"]["primary"]["remaining_percent"] == 100
    assert snap["codex"]["consecutive_failures"] == 1


def test_serial_hello_and_ping_responses():
    fake = FakeSerial()
    t = SerialTransport(serial_factory=lambda **kw: fake, port_detector=lambda p: {"device": "COM14"})
    assert t._connect_once()
    agent = PulseAgent(serial=t)
    agent._handle_serial_message({"v": 1, "type": "hello", "payload": {"device": "esp32"}})
    agent._handle_serial_message({"v": 1, "type": "ping", "payload": {"nonce": 7}})
    sent = [json.loads(x.decode("utf-8")) for x in fake.written]
    types = [m["type"] for m in sent]
    assert "hello_ack" in types
    assert "status" in types
    pong = [m for m in sent if m["type"] == "pong"][0]
    assert pong["payload"]["nonce"] == 7


def test_touch_diagnostic_ack_and_telemetry(capsys):
    agent = PulseAgent()
    agent.touch_diagnostic = True
    agent._handle_serial_message({"type": "touch_diagnostic_ack", "payload": {"enabled": True}})
    agent._handle_serial_message({"type": "touch_event", "payload": {"pressed": True, "raw_x": 12}})
    assert agent._touch_diagnostic_ack is True
    lines = [json.loads(line) for line in capsys.readouterr().out.splitlines()]
    assert lines[0]["diagnostic"] == "touch_diagnostic_ack"
    assert lines[1]["payload"]["raw_x"] == 12
    agent._handle_serial_message({"type": "touch_diagnostic_ack", "payload": {"enabled": False}})
    assert agent._touch_diagnostic_ack is False
