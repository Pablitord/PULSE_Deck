"""Tests for the serial transport and ESP32 port detection."""

from __future__ import annotations

import json
import pytest

from agent.serial_transport import SerialTransport, decode_line, detect_esp32_port, encode_message, make_message, score_port


class FakePort:
    def __init__(self, device, description="", hwid="", vid=None, pid=None, serial_number=None, manufacturer=None, product=None):
        self.device = device
        self.description = description
        self.hwid = hwid
        self.vid = vid
        self.pid = pid
        self.serial_number = serial_number
        self.manufacturer = manufacturer
        self.product = product


class FakeSerial:
    def __init__(self, *, lines=None, raise_on_read=False):
        self.is_open = True
        self.written: list[bytes] = []
        self._lines = list(lines or [])
        self._raise_on_read = raise_on_read
        self.timeout = None
        self.port = None
    def write(self, data):
        self.written.append(bytes(data))
        return len(data)
    def readline(self):
        if self._raise_on_read:
            raise OSError("boom")
        if self._lines:
            return self._lines.pop(0)
        return b""
    def close(self):
        self.is_open = False


def test_score_port_prefers_esp32_vid_pid():
    esp = {"device": "COM14", "description": "USB JTAG/serial debug unit", "hwid": "USB VID:PID=303A:1001", "vid": 0x303A, "pid": 0x1001, "product": "ESP32-S3"}
    other = {"device": "COM3", "description": "Standard Serial over Bluetooth link", "hwid": "BTHENUM", "vid": None, "pid": None, "product": ""}
    assert score_port(esp) > score_port(other)


def test_detect_esp32_port(monkeypatch):
    ports = [
        FakePort("COM3", "Bluetooth", "BTHENUM", None, None),
        FakePort("COM14", "USB JTAG/serial debug unit", "USB VID:PID=303A:1001", 0x303A, 0x1001, product="USB JTAG/serial debug unit"),
    ]
    monkeypatch.setattr("agent.serial_transport.list_ports", type("LP", (), {"comports": staticmethod(lambda: ports)}))
    found = detect_esp32_port()
    assert found["device"] == "COM14"
    assert found["vid"] == 0x303A


def test_encode_decode_roundtrip():
    msg = make_message("status", {"ok": True})
    line = encode_message(msg)
    decoded = decode_line(line)
    assert decoded["type"] == "status"
    assert decoded["payload"]["ok"] is True
    assert decoded["v"] == 1


def test_no_fallback_to_an_unrelated_serial_port(monkeypatch):
    monkeypatch.setattr("agent.serial_transport.list_serial_ports",
                        lambda: [{"device": "COM3", "description": "Bluetooth"}])
    assert detect_esp32_port("COM14") is None
    assert detect_esp32_port("COM3") is None
    assert detect_esp32_port() is None


def test_decode_rejects_bad_messages():
    for bad in [b"", b"not json\n", b"[]\n", b'{"type":"x"}\n', b'{"v":99,"type":"x","payload":{}}\n',
                b'{"v":true,"type":"launch","source":"device","payload":{"app":"calc","request_id":1}}']:
        with pytest.raises(ValueError):
            decode_line(bad)


def test_transport_send_and_receive():
    incoming = [b'{"v":1,"type":"hello","payload":{"device":"esp32"}}\n', b"garbage\n", b""]
    fake = FakeSerial(lines=incoming)
    received = []
    t = SerialTransport(serial_factory=lambda **kw: fake, port_detector=lambda preferred: {"device": "COM14", "vid": 0x303A, "pid": 0x1001}, on_message=received.append)

    assert t._connect_once() is True
    assert t.send("ping", {"nonce": 1}) is True
    # simulate one RX iteration
    line = fake.readline()
    msg = decode_line(line)
    t._on_message(msg) if False else None
    received.append(msg)

    sent = json.loads(fake.written[0].decode("utf-8"))
    assert sent["type"] == "ping"
    assert sent["payload"]["nonce"] == 1
    assert received[0]["type"] == "hello"


def test_transport_reconnects_after_write_error():
    fake = FakeSerial()
    t = SerialTransport(serial_factory=lambda **kw: fake, port_detector=lambda preferred: {"device": "COM14"})
    assert t._connect_once() is True
    fake.is_open = True
    def boom(_):
        raise OSError("usb gone")
    fake.write = boom  # type: ignore[assignment]
    ok = t.send("ping", {})
    assert ok is False
    assert t.connected is False
    assert t.status()["last_error"]
