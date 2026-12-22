"""PULSE Deck desktop agent.

Runs Codex/OpenCode monitors, keeps last-good snapshots, and optionally
streams status to the ESP32 over USB serial JSON lines.
"""

from __future__ import annotations

import argparse
import json
import logging
from logging.handlers import RotatingFileHandler
import threading
import time
from dataclasses import dataclass
from datetime import datetime
from typing import Any, Callable

try:
    from .config import (
        AGENT_VERSION,
        CODEX_INTERVAL_S,
        DEVICE_NAME,
        DISPLAY_INTERVAL_S,
        OPENCODE_INTERVAL_S,
        SERIAL_HEARTBEAT_S,
        SERIAL_STATUS_PUSH_S,
    )
    from .codex_monitor import get_codex_limits
    from .launcher import Launcher, open_app
    from .preferences import Preferences
    from .history import UsageHistory, display_limits
    from .activity import CodexActivity, OpenCodeActivity
    from .opencode_monitor import OpenCodeMonitor
    from .serial_transport import SerialTransport, detect_esp32_port
except ImportError:  # pragma: no cover - script execution fallback
    from config import (
        AGENT_VERSION,
        CODEX_INTERVAL_S,
        DEVICE_NAME,
        DISPLAY_INTERVAL_S,
        OPENCODE_INTERVAL_S,
        SERIAL_HEARTBEAT_S,
        SERIAL_STATUS_PUSH_S,
    )
    from codex_monitor import get_codex_limits
    from launcher import Launcher, open_app
    from preferences import Preferences
    from history import UsageHistory, display_limits
    from activity import CodexActivity, OpenCodeActivity
    from opencode_monitor import OpenCodeMonitor
    from serial_transport import SerialTransport, detect_esp32_port


def _now_iso() -> str:
    return datetime.now().astimezone().isoformat()


@dataclass
class MonitorState:
    status: str = "unknown"
    stale: bool = True
    data: dict[str, Any] | None = None
    error: str | None = None
    updated_at: str | None = None
    consecutive_failures: int = 0

    def as_dict(self) -> dict[str, Any]:
        return {
            "status": self.status,
            "stale": self.stale,
            "data": self.data,
            "error": self.error,
            "updated_at": self.updated_at,
            "consecutive_failures": self.consecutive_failures,
        }


class PulseAgent:
    def __init__(
        self,
        *,
        codex_monitor: Callable[[], dict[str, Any]] | None = None,
        opencode_monitor: OpenCodeMonitor | None = None,
        serial: SerialTransport | None = None,
        history: UsageHistory | None = None,
        preferences: Preferences | None = None,
        codex_interval_s: float = CODEX_INTERVAL_S,
        opencode_interval_s: float = OPENCODE_INTERVAL_S,
        display_interval_s: float = DISPLAY_INTERVAL_S,
        serial_push_interval_s: float = SERIAL_STATUS_PUSH_S,
        heartbeat_interval_s: float = SERIAL_HEARTBEAT_S,
    ) -> None:
        self.codex_monitor = codex_monitor or get_codex_limits
        self.oc_activity = OpenCodeActivity()
        self.codex_activity = CodexActivity()
        self.preferences = preferences
        self.notifications = True
        self.opencode_monitor = opencode_monitor or OpenCodeMonitor(self.oc_activity)
        self.serial = serial
        self.history = history
        self.launcher = Launcher(serial) if serial else None
        if self.launcher and preferences:
            self.launcher.opener = lambda app: open_app(app, preferences.data["apps"])
        self.codex_interval_s = codex_interval_s
        self.opencode_interval_s = opencode_interval_s
        self.display_interval_s = display_interval_s
        self.serial_push_interval_s = serial_push_interval_s
        self.heartbeat_interval_s = heartbeat_interval_s

        self.stop_event = threading.Event()
        self.state_lock = threading.Lock()
        self.state: dict[str, MonitorState] = {
            "codex": MonitorState(),
            "opencode": MonitorState(),
        }
        self._threads: list[threading.Thread] = []
        self.touch_diagnostic = False
        self._touch_diagnostic_ack = False
        self.health: logging.Logger | None = None

    # ---- monitor loop ------------------------------------------------------
    def _update_monitor(self, name: str, fn: Callable[[], dict[str, Any]], interval_s: float) -> None:
        while not self.stop_event.is_set():
            started = time.monotonic()
            try:
                result = fn()
                if not isinstance(result, dict):
                    raise RuntimeError("resultado invalido")
                if result.get("status") == "error":
                    raise RuntimeError(str(result.get("error") or "error desconocido"))
                if name == "codex" and self.history:
                    self.history.record(result, datetime.now().date())
                with self.state_lock:
                    self.state[name] = MonitorState(
                        status="online",
                        stale=False,
                        data=result,
                        error=None,
                        updated_at=_now_iso(),
                        consecutive_failures=0,
                    )
            except Exception as error:
                if name == "opencode":
                    self.oc_activity.publish("unknown")
                with self.state_lock:
                    previous = self.state.get(name) or MonitorState()
                    self.state[name] = MonitorState(
                        status="offline",
                        stale=True,
                        data=previous.data,
                        error=str(error),
                        updated_at=previous.updated_at,
                        consecutive_failures=previous.consecutive_failures + 1,
                    )
            # sleep the remaining interval, but wake early on stop
            # Reevaluate a changed profile without restarting the USB link.
            while not self.stop_event.is_set():
                interval = self.preferences.current[name] if self.preferences else interval_s
                remaining = interval - (time.monotonic() - started)
                if not self.preferences or remaining <= 2:
                    self.stop_event.wait(max(0.2, remaining))
                    break
                self.stop_event.wait(2)

    def get_snapshot(self) -> dict[str, Any]:
        with self.state_lock:
            codex = self.state["codex"].as_dict()
            opencode = self.state["opencode"].as_dict()
        now = datetime.now().astimezone()
        if codex["data"]:
            codex["data"] = display_limits(codex["data"], now, self.history)
        settings = self.preferences.display() if self.preferences else {}
        alerts = self.notifications and settings.get("alerts", True) and not self.touch_diagnostic
        return {
            **({"settings": settings} if settings else {}),
            "device": DEVICE_NAME,
            "version": AGENT_VERSION,
            "launcher": bool(self.launcher and not self.touch_diagnostic),
            "timestamp": now.isoformat(),
            "weekday": now.weekday(),
            "activity": {
                "opencode": self.oc_activity.view(alerts),
                "codex": self.codex_activity.view(alerts),
            },
            "codex": codex,
            "opencode": opencode,
            "serial": self.serial.status() if self.serial else {"connected": False, "port": None},
        }

    # ---- serial ------------------------------------------------------------
    def _handle_serial_message(self, message: dict[str, Any]) -> None:
        msg_type = message.get("type")
        payload = message.get("payload") if isinstance(message.get("payload"), dict) else {}
        if self.health and msg_type in ("hello", "telemetry"):
            self.health.info(json.dumps({"at": _now_iso(), "type": msg_type, "payload": payload}))
        if self.touch_diagnostic and msg_type in ("touch_event", "telemetry", "touch_diagnostic_ack"):
            print(json.dumps({"diagnostic": msg_type, "payload": payload}, ensure_ascii=False), flush=True)
        if msg_type == "touch_diagnostic_ack":
            self._touch_diagnostic_ack = payload.get("enabled") is self.touch_diagnostic
        elif msg_type == "telemetry" and isinstance(payload.get("touch_diagnostic"), bool):
            # The Deck can keep running while the user changes agent mode.
            self._touch_diagnostic_ack = payload["touch_diagnostic"] is self.touch_diagnostic
        if msg_type == "display_setting":
            if (self.preferences and self.serial and not self.touch_diagnostic
                    and message.get("source") == "device" and message.get("v") == 1):
                try:
                    self.preferences.from_deck(payload)
                except OSError:
                    logging.warning("No se pudo guardar el ajuste de pantalla")
                self.serial.send("status", self.get_snapshot())
        elif msg_type == "launch":
            if (self.launcher and not self.touch_diagnostic and message.get("source") == "device"
                    and message.get("v") == 1):
                self.launcher.submit(payload)
        elif msg_type == "ping":
            if self.serial:
                self.serial.send("pong", {"nonce": payload.get("nonce")})
        elif msg_type == "get_status":
            if self.serial:
                self.serial.send("status", self.get_snapshot())
        elif msg_type == "hello":
            # Device announced itself; reply with current status.
            if self.serial:
                self.serial.send("hello_ack", {"agent": DEVICE_NAME, "version": AGENT_VERSION})
                self.serial.send("status", self.get_snapshot())
        # Unknown messages are ignored (forward-compatible).

    def _serial_push_loop(self) -> None:
        last_push = 0.0
        last_heartbeat = 0.0
        last_diagnostic = 0.0
        while not self.stop_event.is_set():
            now = time.monotonic()
            if self.serial and self.serial.connected:
                if not self._touch_diagnostic_ack and now - last_diagnostic >= 5:
                    self.serial.send("touch_diagnostic", {"enabled": self.touch_diagnostic})
                    last_diagnostic = now
                if now - last_heartbeat >= self.heartbeat_interval_s:
                    self.serial.send("heartbeat", {"ts": _now_iso()})
                    last_heartbeat = now
                if now - last_push >= self.serial_push_interval_s:
                    self.serial.send("status", self.get_snapshot())
                    last_push = now
            else:
                self._touch_diagnostic_ack = False
            self.stop_event.wait(0.25)

    # ---- lifecycle ---------------------------------------------------------
    def start(self) -> None:
        if self._threads:
            return
        self.stop_event.clear()
        if self.serial:
            # attach callback before start
            self.serial._on_message = self._handle_serial_message  # intentional wiring
            self.serial.start()
        self._threads = [
            threading.Thread(target=self._update_monitor, args=("codex", self.codex_monitor, self.codex_interval_s), daemon=True, name="codex-monitor"),
            threading.Thread(target=self._update_monitor, args=("opencode", self.opencode_monitor.get_status, self.opencode_interval_s), daemon=True, name="opencode-monitor"),
        ]
        if self.serial:
            self._threads.append(threading.Thread(target=self.codex_activity.run, args=(self.stop_event,),
                                                  daemon=True, name="codex-activity"))
            self._threads.append(threading.Thread(target=self._serial_push_loop, daemon=True, name="serial-push"))
            if self.launcher and not self.touch_diagnostic:
                self._threads.append(threading.Thread(target=self.launcher.run, args=(self.stop_event,),
                                                      daemon=True, name="app-launcher"))
        for t in self._threads:
            t.start()

    def stop(self) -> None:
        self.stop_event.set()
        if self.serial:
            try:
                self.serial.stop()
            except Exception:
                pass
        for t in self._threads:
            t.join(timeout=5)
        self._threads.clear()

    def enable_health_log(self, path: str) -> None:
        self.health = logging.getLogger("pulse.health")
        self.health.setLevel(logging.INFO)
        if not self.health.handlers:
            self.health.addHandler(RotatingFileHandler(path, maxBytes=1_000_000,
                                                       backupCount=1, encoding="utf-8"))

    def report_health(self) -> None:
        snap = self.get_snapshot()
        if not self.health:
            print(json.dumps(snap, indent=2, ensure_ascii=False))
            return
        codex = snap["codex"]["data"] or {}
        self.health.info(json.dumps({
            "at": _now_iso(), "type": "agent", "serial": snap["serial"],
            "codex": snap["codex"]["status"], "opencode": snap["opencode"]["status"],
            "windows": [(codex.get(k) or {}).get("window_minutes")
                        for k in ("primary", "secondary")],
        }))

    def run_forever(self) -> None:
        print(f"{DEVICE_NAME} Agent v{AGENT_VERSION}")
        port = detect_esp32_port(self.serial.preferred_port) if self.serial else None
        if self.serial:
            print(f"Serial: {'detectada ' + str(port.get('device')) if port else 'sin dispositivo (reintento automatico)'}")
        print("Iniciando monitores... Ctrl+C para detener.\n")
        self.start()
        try:
            while not self.stop_event.is_set():
                self.report_health()
                self.stop_event.wait(self.display_interval_s)
        except KeyboardInterrupt:
            print("\nDeteniendo PULSE Deck Agent...")
        finally:
            self.stop()
            print("PULSE Deck Agent detenido.")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="PULSE Deck agent")
    parser.add_argument("--once", action="store_true", help="imprime un snapshot y sale")
    parser.add_argument("--no-serial", action="store_true", help="no intenta abrir puerto serial")
    parser.add_argument("--port", default=None, help="puerto COM preferido")
    parser.add_argument("--detect-port", action="store_true", help="detecta ESP32 y sale")
    parser.add_argument("--touch-diagnostic", action="store_true", help="activa y registra diagnostico tactil")
    parser.add_argument("--health-log", help="registro rotativo de USB y estado sin datos de sesiones")
    args = parser.parse_args(argv)

    if args.detect_port:
        info = detect_esp32_port(args.port)
        print(json.dumps(info, indent=2, ensure_ascii=False))
        return 0 if info else 1

    serial = None if args.no_serial else SerialTransport(preferred_port=args.port)
    agent = PulseAgent(serial=serial, history=UsageHistory() if not args.once else None,
                       preferences=Preferences())
    agent.touch_diagnostic = args.touch_diagnostic
    if args.health_log:
        agent.enable_health_log(args.health_log)

    if args.once:
        # one-shot: run both monitors once without threads/serial loop
        for name, fn in (("codex", agent.codex_monitor), ("opencode", agent.opencode_monitor.get_status)):
            try:
                result = fn()
                with agent.state_lock:
                    agent.state[name] = MonitorState(status="online", stale=False, data=result, error=None, updated_at=_now_iso())
            except Exception as e:
                with agent.state_lock:
                    agent.state[name] = MonitorState(status="offline", stale=True, data=None, error=str(e), updated_at=_now_iso())
        print(json.dumps(agent.get_snapshot(), indent=2, ensure_ascii=False))
        return 0

    agent.run_forever()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
