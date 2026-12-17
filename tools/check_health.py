"""Summarize a running agent's --health-log without opening a second serial port."""
import argparse
import json
from datetime import datetime
from pathlib import Path


def summarize(path):
    events = []
    with path.open(encoding="utf-8") as stream:
        for line in stream:
            if line.endswith("\n"):
                events.append(json.loads(line))
    boards = [e for e in events if e["type"] == "telemetry"]
    hosts = [e for e in events if e["type"] == "agent"]
    if not boards or not hosts:
        raise SystemExit("Falta telemetría de la placa o del agente")

    data = [e["payload"] for e in boards]
    first, last = data[0], data[-1]
    stamps = [datetime.fromisoformat(e["at"]) for e in boards]
    hosts = [h for h in hosts if datetime.fromisoformat(h["at"]) >= stamps[0]] or hosts[-1:]
    return {
        "fw": [e["payload"].get("fw") for e in events if e["type"] == "hello"],
        "duration_s": round((stamps[-1] - stamps[0]).total_seconds(), 1),
        "max_gap_s": round(max(((b-a).total_seconds() for a, b in zip(stamps, stamps[1:])), default=0), 1),
        "reports": len(data),
        "uptime_drops": sum(b["uptime_ms"] <= a["uptime_ms"] for a, b in zip(data, data[1:])),
        "serial_errors": sum(bool(h["serial"]["last_error"]) or not h["serial"]["connected"] for h in hosts),
        "new_snapshots": last["snapshots"] - first["snapshots"],
        "touch_polls": last["touch_polls"] - first["touch_polls"],
        "lvgl_reads": last["lvgl_reads"] - first["lvgl_reads"],
        "screen_always_on": all(d["backlight_percent"] == 100 and not d["sleeping"] for d in data),
        "heap_free_first_last": [first["heap_free"], last["heap_free"]],
        "heap_min": min(d["heap_min"] for d in data),
        "psram_free_min": min(d["psram_free"] for d in data),
        "latest": {k: last[k] for k in ("rx_errors", "touch_present", "i2c_errors", "touches",
                                        "lvgl_clicks", "backlight_percent", "sleeping", "touch_diagnostic")},
        "host": hosts[-1],
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("path", type=Path)
    print(json.dumps(summarize(parser.parse_args().path), indent=2))
