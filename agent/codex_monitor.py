"""Codex rate-limit monitor.

Reads local Codex app-server account rate limits. It never sends AI prompts.
"""

from __future__ import annotations

import json
import os
import queue
import shutil
import subprocess
import threading
import time
from datetime import datetime, timezone
from typing import Any

try:
    from .config import AGENT_VERSION, DEVICE_NAME
except ImportError:  # pragma: no cover
    from config import AGENT_VERSION, DEVICE_NAME


class CodexMonitorError(RuntimeError):
    pass


def _codex_command() -> list[str] | str:
    codex = shutil.which("codex.cmd") or shutil.which("codex.exe") or shutil.which("codex")
    if not codex:
        raise CodexMonitorError("No se encontro Codex en el PATH.")

    if codex.lower().endswith(".cmd"):
        comspec = os.environ.get("ComSpec", "cmd.exe")
        return f'"{comspec}" /d /s /c ""{codex}" app-server --listen stdio://"'
    return [codex, "app-server", "--listen", "stdio://"]


def _parse_limit(limit: dict[str, Any] | None) -> dict[str, Any] | None:
    if not isinstance(limit, dict):
        return None
    used = limit.get("usedPercent")
    if not isinstance(used, (int, float)):
        return None
    used = max(0.0, min(100.0, float(used)))
    reset = limit.get("resetsAt")
    reset_iso = None
    if isinstance(reset, (int, float)) and reset > 0:
        try:
            reset_iso = datetime.fromtimestamp(float(reset), tz=timezone.utc).astimezone().isoformat()
        except (OSError, OverflowError, ValueError):
            reset_iso = None
    window = limit.get("windowDurationMins")
    return {
        "used_percent": round(used, 2),
        "remaining_percent": round(max(0.0, 100.0 - used), 2),
        "window_minutes": window if isinstance(window, int) else None,
        "resets_at": reset_iso,
    }


def _result_from_limits(result: dict[str, Any]) -> dict[str, Any]:
    limits = result.get("rateLimits")
    if not isinstance(limits, dict):
        raise CodexMonitorError("Respuesta de Codex sin rateLimits.")
    # Some plans report a weekly-only primary limit. Do not call it "5 hours".
    windows = {}
    for field, fallback in (("primary", 300), ("secondary", 10080)):
        limit = _parse_limit(limits.get(field))
        if limit:
            windows[limit["window_minutes"] or fallback] = limit
    return {
        "provider": "Codex",
        "plan": limits.get("planType"),
        "primary": windows.get(300),
        "secondary": windows.get(10080),
        "updated_at": datetime.now().astimezone().isoformat(),
    }


def get_codex_limits(timeout_s: float = 20.0) -> dict[str, Any]:
    command = _codex_command()
    creationflags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
    process = subprocess.Popen(
        command,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.DEVNULL,
        text=True,
        encoding="utf-8",
        errors="replace",
        bufsize=1,
        creationflags=creationflags,
    )
    messages: queue.Queue[dict[str, Any]] = queue.Queue()

    def reader() -> None:
        assert process.stdout is not None
        try:
            for line in process.stdout:
                line = line.strip()
                if not line:
                    continue
                try:
                    msg = json.loads(line)
                except json.JSONDecodeError:
                    continue
                if isinstance(msg, dict):
                    messages.put(msg)
        except Exception:
            # Process is being torn down or pipe broke.
            return

    thread = threading.Thread(target=reader, daemon=True, name="codex-reader")
    thread.start()

    def send(message: dict[str, Any]) -> None:
        if process.stdin is None:
            raise CodexMonitorError("Codex stdin no disponible.")
        process.stdin.write(json.dumps(message, separators=(",", ":")) + "\n")
        process.stdin.flush()

    def receive(request_id: int, wait_s: float) -> dict[str, Any]:
        deadline = time.monotonic() + wait_s
        while time.monotonic() < deadline:
            remaining = deadline - time.monotonic()
            try:
                message = messages.get(timeout=max(0.05, min(0.5, remaining)))
            except queue.Empty:
                if process.poll() is not None:
                    break
                continue
            if message.get("id") != request_id:
                continue
            if "error" in message:
                err = message.get("error")
                detail = err.get("message") if isinstance(err, dict) else "error desconocido"
                raise CodexMonitorError(f"Codex devolvio un error: {detail}")
            result = message.get("result")
            if not isinstance(result, dict):
                raise CodexMonitorError("Respuesta de Codex invalida.")
            return result
        raise TimeoutError("Codex no respondio a tiempo.")

    try:
        send({
            "id": 1,
            "method": "initialize",
            "params": {
                "clientInfo": {
                    "name": "pulse_deck",
                    "title": DEVICE_NAME,
                    "version": AGENT_VERSION,
                }
            },
        })
        receive(1, min(timeout_s, 10.0))
        send({"method": "initialized"})
        send({"id": 2, "method": "account/rateLimits/read"})
        result = receive(2, timeout_s)
        return _result_from_limits(result)
    finally:
        try:
            if process.stdin:
                process.stdin.close()
        except Exception:
            pass
        try:
            process.wait(timeout=2)
        except Exception:
            try:
                process.terminate()
                process.wait(timeout=2)
            except Exception:
                try:
                    subprocess.run(
                        ["taskkill", "/PID", str(process.pid), "/T", "/F"],
                        capture_output=True,
                        creationflags=creationflags,
                        timeout=5,
                    )
                except Exception:
                    pass
        try:
            if process.stdout:
                process.stdout.close()
        except Exception:
            pass
        thread.join(timeout=1)


if __name__ == "__main__":
    try:
        print(json.dumps(get_codex_limits(), indent=2, ensure_ascii=False))
    except Exception as error:
        print(json.dumps({"provider": "Codex", "status": "error", "error": str(error)}, indent=2))
