"""Exercise the serial launch contract without starting real programs."""
import json
import threading

import pytest

from agent.main import PulseAgent
from agent.serial_transport import decode_line


class Port:
    connected = True
    connection_id = 1

    def __init__(self):
        self.results = []
        self.done = threading.Event()

    def send(self, kind, payload):
        self.results.append((kind, payload))
        self.done.set()


def request(**changes):
    payload = {"app": "spotify", "request_id": 42, **changes}
    return decode_line(json.dumps({"v": 1, "type": "launch", "source": "device", "payload": payload}))


@pytest.mark.parametrize("fail", [True, False])
def test_launch_is_asynchronous_and_deduplicated(fail):
    port = Port()
    agent = PulseAgent(serial=port)
    calls = []

    def launch(name):
        calls.append(name)
        if fail:
            raise FileNotFoundError()

    agent.launcher.opener = launch
    agent._handle_serial_message(request())
    agent._handle_serial_message(request())
    assert not calls
    worker = threading.Thread(target=agent.launcher.run, args=(agent.stop_event,))
    worker.start()
    try:
        assert port.done.wait(2)
    finally:
        agent.stop_event.set()
        worker.join(2)
    assert calls == ["spotify"]
    assert port.results == [("launch_result", {"request_id": 42, "result": "failed" if fail else "accepted"})]


def test_reject_paths_commands_and_untrusted_source():
    agent = PulseAgent(serial=Port())
    for message in [request(app=r"C:\test.exe"), request(app="cmd"), request(args="/c echo"),
                    request(app=["spotify"]), request(request_id=True), request(request_id=0),
                    {**request(), "source": "agent"}]:
        agent._handle_serial_message(message)
    agent.touch_diagnostic = True
    agent._handle_serial_message(request())
    assert agent.launcher.pending.empty()


def test_old_connection_cannot_replay_actions():
    port = Port()
    agent = PulseAgent(serial=port)
    agent._handle_serial_message(request())
    port.connection_id += 1
    agent.launcher.opener = lambda app: pytest.fail(f"unexpected launch: {app}")
    worker = threading.Thread(target=agent.launcher.run, args=(agent.stop_event,))
    worker.start()
    try:
        assert not port.done.wait(0.4)
        assert agent.launcher.pending.empty()
    finally:
        agent.stop_event.set()
        worker.join(2)
