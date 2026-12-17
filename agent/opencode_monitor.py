"""OpenCode monitor.

Reads local OpenCode state through the authenticated CLI (`opencode api`).
It never generates AI prompts and never disables HTTP auth.
"""

from __future__ import annotations

import json
import re
import shutil
import subprocess
import time
from datetime import datetime
from typing import Any

try:
    from .config import (
    OPENCODE_ACTIVE_CONTEXT_TTL_S,
    OPENCODE_CONTEXT_CACHE_TTL_S,
    OPENCODE_MODEL_CACHE_TTL_S,
)
except ImportError:  # pragma: no cover
    from config import (
        OPENCODE_ACTIVE_CONTEXT_TTL_S,
        OPENCODE_CONTEXT_CACHE_TTL_S,
        OPENCODE_MODEL_CACHE_TTL_S,
    )

SESSION_RE = re.compile(r"^ses_[A-Za-z0-9_-]+$")


class OpenCodeMonitor:
    def __init__(self, activity=None) -> None:
        self.activity = activity
        self._model_cache: list[dict[str, Any]] = []
        self._model_cache_time = 0.0
        self._context_cache: dict[str, Any] = {"key": None, "data": None, "time": 0.0}

    # ---- HTTP/CLI boundary -------------------------------------------------
    def _api_get(self, path: str, timeout_s: float = 20.0) -> Any:
        executable = shutil.which("opencode") or shutil.which("opencode.cmd") or shutil.which("opencode.exe")
        if not executable:
            raise RuntimeError("OpenCode no esta instalado o no esta en PATH")

        creationflags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
        result = subprocess.run(
            [executable, "api", "GET", path],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=timeout_s,
            creationflags=creationflags,
        )
        if result.returncode != 0:
            detail = (result.stderr or result.stdout or "").strip()
            detail = detail[:200] if detail else "sin detalle"
            raise RuntimeError(f"No se pudo consultar OpenCode ({detail})")
        try:
            response = json.loads(result.stdout)
        except json.JSONDecodeError as exc:
            raise RuntimeError("Respuesta JSON invalida de OpenCode") from exc
        if isinstance(response, dict) and "data" in response:
            return response["data"]
        return response

    # ---- model catalog -----------------------------------------------------
    def get_models(self) -> list[dict[str, Any]]:
        now = time.monotonic()
        if not self._model_cache or (now - self._model_cache_time) >= OPENCODE_MODEL_CACHE_TTL_S:
            data = self._api_get("/api/model")
            if not isinstance(data, list):
                raise RuntimeError("Catalogo de modelos de OpenCode invalido")
            self._model_cache = [m for m in data if isinstance(m, dict)]
            self._model_cache_time = now
        return self._model_cache

    def get_model(self, provider_id: str | None, model_id: str | None) -> dict[str, Any]:
        if not provider_id or not model_id:
            return {}
        for model in self.get_models():
            if model.get("providerID") == provider_id and model.get("id") == model_id:
                return model
        return {}

    # ---- sessions ----------------------------------------------------------
    def get_active_sessions(self) -> list[str]:
        data = self._api_get("/api/session/active")
        ids: list[str] = []
        if isinstance(data, list):
            for item in data:
                if isinstance(item, str) and SESSION_RE.fullmatch(item):
                    ids.append(item)
                elif isinstance(item, dict):
                    sid = item.get("id")
                    if isinstance(sid, str) and SESSION_RE.fullmatch(sid):
                        ids.append(sid)
        elif isinstance(data, dict):
            for key in data:
                if isinstance(key, str) and SESSION_RE.fullmatch(key):
                    ids.append(key)
        # preserve order, dedupe
        seen: set[str] = set()
        out: list[str] = []
        for sid in ids:
            if sid not in seen:
                seen.add(sid)
                out.append(sid)
        return out

    def get_latest_session(self) -> dict[str, Any] | None:
        sessions = self._api_get("/api/session?limit=8" if self.activity else "/api/session")
        if isinstance(sessions, dict):
            sessions = sessions.get("sessions", [])
        if not isinstance(sessions, list):
            return None
        valid = [s for s in sessions if isinstance(s, dict) and isinstance(s.get("id"), str)]
        if not valid:
            return None
        def updated(session: dict[str, Any]) -> int:
            t = session.get("time")
            if isinstance(t, dict):
                v = t.get("updated")
                if isinstance(v, (int, float)):
                    return int(v)
            v = session.get("updated")
            return int(v) if isinstance(v, (int, float)) else 0
        return max(valid, key=updated)

    def get_session(self, session_id: str) -> dict[str, Any]:
        if not SESSION_RE.fullmatch(session_id):
            raise ValueError("ID de sesion invalido")
        data = self._api_get(f"/api/session/{session_id}")
        if not isinstance(data, dict):
            raise RuntimeError("Sesion de OpenCode invalida")
        return data

    # ---- context estimation ------------------------------------------------
    @staticmethod
    def _find_token_messages(data: Any) -> list[dict[str, Any]]:
        messages: list[dict[str, Any]] = []
        def walk(value: Any) -> None:
            if isinstance(value, dict):
                kind = value.get("type", value.get("role"))
                if kind == "assistant" and isinstance(value.get("tokens"), dict):
                    messages.append(value)
                for key, child in value.items():
                    if key not in ("content", "parts", "tokens"):
                        walk(child)
            elif isinstance(value, list):
                for child in value:
                    walk(child)
        walk(data)
        return messages

    def get_context(self, session_id: str, model_info: dict[str, Any]) -> dict[str, Any]:
        data = self._api_get(f"/api/session/{session_id}/context")
        messages = self._find_token_messages(data)
        limit = model_info.get("limit") if isinstance(model_info.get("limit"), dict) else {}
        context_limit = limit.get("context")
        input_limit = limit.get("input")
        context: dict[str, Any] = {
            "used_tokens": None,
            "max_tokens": context_limit if isinstance(context_limit, int) else None,
            "max_input_tokens": input_limit if isinstance(input_limit, int) else None,
            "used_percent": None,
            "remaining_percent": None,
            "estimated": True,
        }
        if not messages or not isinstance(context_limit, int) or context_limit <= 0:
            return context

        last_message = messages[-1]
        message_model = last_message.get("model") if isinstance(last_message.get("model"), dict) else {}
        if model_info.get("id") and message_model.get("id") != model_info.get("id"):
            return context
        if model_info.get("providerID") and message_model.get("providerID") != model_info.get("providerID"):
            return context

        tokens = last_message.get("tokens") if isinstance(last_message.get("tokens"), dict) else {}
        cache = tokens.get("cache") if isinstance(tokens.get("cache"), dict) else {}
        def n(v: Any) -> int:
            return int(v) if isinstance(v, (int, float)) and v >= 0 else 0
        used_tokens = n(tokens.get("input")) + n(tokens.get("output")) + n(cache.get("read")) + n(cache.get("write"))
        used_percent = round((used_tokens / context_limit) * 100, 2)
        context.update({
            "used_tokens": used_tokens,
            "used_percent": used_percent,
            "remaining_percent": round(max(0.0, 100.0 - used_percent), 2),
        })
        return context

    def get_cached_context(self, session: dict[str, Any], model_info: dict[str, Any], is_active: bool) -> dict[str, Any]:
        session_id = session.get("id")
        model = session.get("model") if isinstance(session.get("model"), dict) else {}
        session_time = session.get("time") if isinstance(session.get("time"), dict) else {}
        cache_key = (
            session_id,
            session_time.get("updated"),
            model.get("id"),
            model.get("providerID"),
            model.get("variant"),
            bool(is_active),
        )
        now = time.monotonic()
        ttl = OPENCODE_ACTIVE_CONTEXT_TTL_S if is_active else OPENCODE_CONTEXT_CACHE_TTL_S
        if self._context_cache.get("key") == cache_key and self._context_cache.get("data") is not None:
            if (now - float(self._context_cache.get("time", 0.0))) < ttl:
                return self._context_cache["data"]
        context = self.get_context(str(session_id), model_info)
        self._context_cache = {"key": cache_key, "data": context, "time": time.monotonic()}
        return context

    # ---- public status -----------------------------------------------------
    def get_status(self, session_id: str | None = None) -> dict[str, Any]:
        active_sessions = self.get_active_sessions()
        active_set = set(active_sessions)

        if session_id:
            session = self.get_session(session_id)
        elif active_sessions:
            session = self.get_session(active_sessions[0])
        else:
            latest = self.get_latest_session()
            if not latest:
                if self.activity:
                    self.activity.publish("idle")
                return {
                    "provider": "opencode",
                    "status": "idle",
                    "session": None,
                    "model": None,
                    "context": None,
                    "quota": None,
                    "active_sessions": [],
                    "updated_at": datetime.now().astimezone().isoformat(),
                }
            session = latest if self.activity else self.get_session(str(latest["id"]))

        sid = str(session.get("id"))
        if self.activity:
            try:
                self.activity.observe(session, active_set, self._api_get)
            except (TypeError, ValueError, subprocess.TimeoutExpired):
                self.activity.publish("unknown")
        model = session.get("model") if isinstance(session.get("model"), dict) else {}
        provider_id = model.get("providerID")
        model_id = model.get("id")
        model_info = self.get_model(provider_id if isinstance(provider_id, str) else None,
                                    model_id if isinstance(model_id, str) else None)
        context = self.get_cached_context(session, model_info, sid in active_set)

        return {
            "provider": "opencode",
            "status": "active" if sid in active_set else "idle",
            "session": {"id": sid, "title": session.get("title")},
            "model": {
                "id": model_id,
                "name": model_info.get("name", model_id),
                "provider": provider_id,
                "variant": model.get("variant"),
            },
            "context": context,
            "quota": None,
            "active_sessions": active_sessions,
            "updated_at": datetime.now().astimezone().isoformat(),
        }


_default_monitor: OpenCodeMonitor | None = None


def get_opencode_status(session_id: str | None = None) -> dict[str, Any]:
    global _default_monitor
    if _default_monitor is None:
        _default_monitor = OpenCodeMonitor()
    return _default_monitor.get_status(session_id=session_id)


if __name__ == "__main__":
    import sys
    try:
        sid = sys.argv[1] if len(sys.argv) > 1 else None
        print(json.dumps(get_opencode_status(sid), indent=2, ensure_ascii=False))
    except Exception as error:
        print(json.dumps({
            "provider": "opencode",
            "status": "error",
            "error": str(error),
        }, indent=2, ensure_ascii=False))
