"""Serial transport for PULSE Deck (USB first).

Protocol: one JSON object per line (UTF-8, \\n delimited), versioned.
The transport is resilient to malformed lines and reconnects automatically.
"""

from __future__ import annotations

import json
import threading
import time
from typing import Any, Callable, Protocol

try:
    from .config import (
        ESP32_PORT_HINTS,
        ESP32_USB_PIDS,
        ESP32_USB_VIDS,
        PROTOCOL_VERSION,
        SERIAL_BAUDRATE,
        SERIAL_READ_TIMEOUT_S,
        SERIAL_RECONNECT_MAX_S,
        SERIAL_RECONNECT_MIN_S,
    )
except ImportError:  # pragma: no cover
    from config import (
        ESP32_PORT_HINTS,
        ESP32_USB_PIDS,
        ESP32_USB_VIDS,
        PROTOCOL_VERSION,
        SERIAL_BAUDRATE,
        SERIAL_READ_TIMEOUT_S,
        SERIAL_RECONNECT_MAX_S,
        SERIAL_RECONNECT_MIN_S,
    )

try:
    from serial import Serial  # type: ignore
    from serial.tools import list_ports  # type: ignore
except Exception:  # pragma: no cover - exercised in environments without pyserial
    Serial = None  # type: ignore
    list_ports = None  # type: ignore


class SerialLike(Protocol):
    def write(self, data: bytes) -> int: ...
    def readline(self) -> bytes: ...
    @property
    def is_open(self) -> bool: ...
    def close(self) -> None: ...


def _port_info_dict(port: Any) -> dict[str, Any]:
    return {
        "device": getattr(port, "device", None),
        "description": getattr(port, "description", "") or "",
        "hwid": getattr(port, "hwid", "") or "",
        "vid": getattr(port, "vid", None),
        "pid": getattr(port, "pid", None),
        "serial_number": getattr(port, "serial_number", None),
        "manufacturer": getattr(port, "manufacturer", None),
        "product": getattr(port, "product", None),
    }


def score_port(info: dict[str, Any]) -> int:
    score = 0
    vid = info.get("vid")
    pid = info.get("pid")
    desc = (info.get("description") or "").upper()
    hwid = (info.get("hwid") or "").upper()
    product = (info.get("product") or "").upper()
    if vid in ESP32_USB_VIDS:
        score += 100
    if pid in ESP32_USB_PIDS:
        score += 40
    for hint in ESP32_PORT_HINTS:
        h = hint.upper()
        if h in desc or h in hwid or h in product:
            score += 10
    if "COM" in str(info.get("device", "")).upper():
        score += 1
    return score


def list_serial_ports() -> list[dict[str, Any]]:
    if list_ports is None:
        return []
    return [_port_info_dict(p) for p in list_ports.comports()]


def detect_esp32_port(preferred: str | None = None) -> dict[str, Any] | None:
    ports = [p for p in list_serial_ports()
             if p.get("vid") in ESP32_USB_VIDS and p.get("pid") in ESP32_USB_PIDS]
    if not ports:
        return None
    if preferred:
        for p in ports:
            if str(p.get("device")).lower() == preferred.lower():
                p = dict(p)
                p["score"] = score_port(p) + 1000
                return p
        return None
    ranked = [dict(p, score=score_port(p)) for p in ports]
    ranked.sort(key=lambda x: (x["score"], str(x.get("device"))), reverse=True)
    return ranked[0]


def _now_iso() -> str:
    return time.strftime("%Y-%m-%dT%H:%M:%S%z")


def make_message(msg_type: str, payload: dict[str, Any] | None = None, *, source: str = "agent") -> dict[str, Any]:
    return {
        "v": PROTOCOL_VERSION,
        "type": msg_type,
        "ts": _now_iso(),
        "source": source,
        "payload": payload or {},
    }


def encode_message(message: dict[str, Any]) -> bytes:
    return (json.dumps(message, separators=(",", ":"), ensure_ascii=False) + "\n").encode("utf-8")


def decode_line(line: bytes | str) -> dict[str, Any]:
    raw = line.decode("utf-8", errors="replace") if isinstance(line, (bytes, bytearray)) else line
    raw = raw.strip()
    if not raw:
        raise ValueError("linea vacia")
    data = json.loads(raw)
    if not isinstance(data, dict):
        raise ValueError("mensaje JSON no es objeto")
    if type(data.get("v")) is not int or data["v"] != PROTOCOL_VERSION:
        raise ValueError(f"version de protocolo no soportada: {data.get('v')!r}")
    msg_type = data.get("type")
    if not isinstance(msg_type, str) or not msg_type:
        raise ValueError("mensaje sin type")
    payload = data.get("payload")
    if payload is None:
        data["payload"] = {}
    elif not isinstance(payload, dict):
        raise ValueError("payload invalido")
    return data


class SerialTransport:
    """Small line-based JSON serial client with reconnect and RX callback."""

    def __init__(
        self,
        *,
        preferred_port: str | None = None,
        baudrate: int = SERIAL_BAUDRATE,
        read_timeout_s: float = SERIAL_READ_TIMEOUT_S,
        reconnect_min_s: float = SERIAL_RECONNECT_MIN_S,
        reconnect_max_s: float = SERIAL_RECONNECT_MAX_S,
        serial_factory: Callable[..., SerialLike] | None = None,
        port_detector: Callable[[str | None], dict[str, Any] | None] | None = None,
        on_message: Callable[[dict[str, Any]], None] | None = None,
    ) -> None:
        self.preferred_port = preferred_port
        self.baudrate = baudrate
        self.read_timeout_s = read_timeout_s
        self.reconnect_min_s = reconnect_min_s
        self.reconnect_max_s = reconnect_max_s
        self._serial_factory = serial_factory or (lambda **kw: Serial(**kw))  # type: ignore[misc]
        self._port_detector = port_detector or detect_esp32_port
        self._on_message = on_message

        self._lock = threading.Lock()
        self._stop = threading.Event()
        self._thread: threading.Thread | None = None
        self._serial: SerialLike | None = None
        self._connected_port: str | None = None
        self._last_error: str | None = None
        self._rx_count = 0
        self._tx_count = 0
        self._reconnect_delay = reconnect_min_s
        self.connection_id = 0

    @property
    def connected(self) -> bool:
        with self._lock:
            return bool(self._serial and getattr(self._serial, "is_open", False))

    @property
    def connected_port(self) -> str | None:
        with self._lock:
            return self._connected_port

    def status(self) -> dict[str, Any]:
        with self._lock:
            return {
                "connected": bool(self._serial and getattr(self._serial, "is_open", False)),
                "port": self._connected_port,
                "baudrate": self.baudrate,
                "last_error": self._last_error,
                "rx_count": self._rx_count,
                "tx_count": self._tx_count,
            }

    def start(self) -> None:
        if self._thread and self._thread.is_alive():
            return
        self._stop.clear()
        self._thread = threading.Thread(target=self._run, name="pulse-serial", daemon=True)
        self._thread.start()

    def stop(self) -> None:
        self._stop.set()
        self._close_serial()
        if self._thread:
            self._thread.join(timeout=2)
            self._thread = None

    def send(self, msg_type: str, payload: dict[str, Any] | None = None) -> bool:
        message = make_message(msg_type, payload)
        line = encode_message(message)
        with self._lock:
            ser = self._serial
            if not ser or not getattr(ser, "is_open", False):
                return False
            try:
                ser.write(line)
                self._tx_count += 1
                return True
            except Exception as exc:
                self._last_error = f"write failed: {exc}"
                try:
                    ser.close()
                except Exception:
                    pass
                self._serial = None
                self._connected_port = None
                return False

    def _close_serial(self) -> None:
        with self._lock:
            ser = self._serial
            self._serial = None
            self._connected_port = None
        if ser:
            try:
                ser.close()
            except Exception:
                pass

    def _connect_once(self) -> bool:
        if self._serial_factory is None:
            with self._lock:
                self._last_error = "pyserial no disponible"
            return False
        port_info = self._port_detector(self.preferred_port)
        if not port_info:
            with self._lock:
                self._last_error = "ESP32 no detectada"
            return False
        device = str(port_info.get("device"))
        try:
            ser = self._serial_factory(
                port=device,
                baudrate=self.baudrate,
                timeout=self.read_timeout_s,
                write_timeout=1,
            )
            with self._lock:
                self.connection_id += 1
                self._serial = ser
                self._connected_port = device
                self._last_error = None
                self._reconnect_delay = self.reconnect_min_s
            return True
        except Exception as exc:
            with self._lock:
                self._last_error = f"open failed: {exc}"
                self._serial = None
                self._connected_port = None
            return False

    def _run(self) -> None:
        while not self._stop.is_set():
            if not self.connected:
                if not self._connect_once():
                    self._stop.wait(self._reconnect_delay)
                    self._reconnect_delay = min(self.reconnect_max_s, self._reconnect_delay * 2)
                    continue
            ser = None
            with self._lock:
                ser = self._serial
            if ser is None:
                continue
            try:
                line = ser.readline()
            except Exception as exc:
                with self._lock:
                    self._last_error = f"read failed: {exc}"
                self._close_serial()
                continue
            if not line:
                continue
            try:
                message = decode_line(line)
            except Exception:
                # Ignore malformed/partial lines; device may reboot mid-line.
                continue
            with self._lock:
                self._rx_count += 1
            if self._on_message:
                try:
                    self._on_message(message)
                except Exception:
                    # Callback errors must not kill the transport thread.
                    pass
