import json
from unittest.mock import Mock

import pytest

from agent.main import PulseAgent
from agent.preferences import Preferences, load


def make_agent(tmp_path):
    port = Mock()
    port.status.return_value = {"connected": True}
    return PulseAgent(serial=port, preferences=Preferences(tmp_path / "settings.json"))


def send(agent, **fields):
    agent._handle_serial_message({"v": 1, "source": "device", "type": "display_setting",
                                  "payload": {"profile": 0, "key": "brightness", "value": 70, **fields}})


def test_display_settings_persist_and_are_isolated_by_profile(tmp_path):
    agent = make_agent(tmp_path)
    prefs = agent.preferences
    send(agent)
    send(agent, key="light", value=True)
    assert load(prefs.path)["Trabajo"]["brightness"] == 70
    assert agent.serial.send.call_args.args[1]["settings"]["light"]
    prefs.save({"profile": "Silencioso"})
    agent.codex_activity.publish("working")
    send(agent, value=20)  # late request for previous profile
    snap = agent.get_snapshot()
    assert snap["settings"]["brightness"] == 40
    assert snap["activity"]["codex"]["state"] == "working"
    assert not snap["activity"]["codex"]["event"]
    prefs.save({"profile": "Trabajo"})
    assert prefs.current["brightness"] == 70
    assert agent.get_snapshot()["activity"]["codex"]["event"]


def test_deck_cannot_supply_targets_or_change_host_settings(tmp_path):
    agent = make_agent(tmp_path)
    for fields in ({"value": 0}, {"value": True}, {"value": 120}, {"key": "profile", "value": 1},
                   {"key": "opencode", "value": 5}, {"key": "apps", "value": {"calc": "x.exe"}},
                   {"key": []}, {"key": "light", "value": 1}, {"args": "x"}, {"profile": False}):
        send(agent, **fields)
    agent.touch_diagnostic = True
    send(agent)
    assert not agent.preferences.path.exists()


def test_settings_recover_and_keep_local_paths_off_usb(tmp_path):
    agent = make_agent(tmp_path)
    p = agent.preferences
    p.path.write_text('{"Trabajo":{"brightness":0,"opencode":-5},"apps":{"calc":"cmd /c test"}}')
    assert load(p.path)["Trabajo"]["brightness"] == 100
    assert not load(p.path)["apps"]
    p.path.write_text("{")
    assert load(p.path)["Trabajo"]["opencode"] == 5
    p.save({"apps": {"calc": str(tmp_path / "private.exe")}})
    assert "private" not in json.dumps(agent.get_snapshot())
    with pytest.raises(ValueError):
        p.save({"apps": {"new_app": str(tmp_path / "test.exe")}})
    assert load(p.path) == p.data
