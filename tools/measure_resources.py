"""Measure agent resource usage.

Runs the agent with fake monitors (no external commands, no AI requests) and
samples process RSS/CPU via psutil when available, otherwise Windows counters.
"""

from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
import time
from pathlib import Path


def sample_process_tree(pid: int) -> dict:
    try:
        import psutil  # type: ignore
    except Exception:
        psutil = None

    if psutil:
        proc = psutil.Process(pid)
        procs = [proc] + proc.children(recursive=True)
        rss = 0
        cpu = 0.0
        names = []
        for p in procs:
            try:
                rss += p.memory_info().rss
                cpu += p.cpu_percent(interval=None)
                names.append(p.name())
            except Exception:
                pass
        return {
            "rss_mb": round(rss / (1024 * 1024), 2),
            "cpu_percent": round(cpu, 2),
            "process_count": len(procs),
            "names": sorted(set(names)),
        }

    cmd = [
        "powershell", "-NoProfile", "-Command",
        f"$p=Get-CimInstance Win32_Process -Filter \"ProcessId={pid}\"; if($p){{[pscustomobject]@{{WorkingSetSize=$p.WorkingSetSize;Name=$p.Name}}|ConvertTo-Json -Compress}}"
    ]
    out = subprocess.run(cmd, capture_output=True, text=True)
    if out.returncode == 0 and out.stdout.strip():
        try:
            data = json.loads(out.stdout.strip())
            rss = int(data.get("WorkingSetSize", 0))
            return {"rss_mb": round(rss / (1024 * 1024), 2), "cpu_percent": None, "process_count": 1, "names": [data.get("Name")]}
        except Exception:
            pass
    return {"rss_mb": None, "cpu_percent": None, "process_count": None, "names": []}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seconds", type=float, default=20.0)
    ap.add_argument("--interval", type=float, default=2.0)
    ap.add_argument("--with-serial", action="store_true")
    args = ap.parse_args()

    root = Path(__file__).resolve().parents[1]
    code = r'''
import time
from agent.main import PulseAgent
from agent.serial_transport import SerialTransport

class FakeSerial:
    def __init__(self):
        self.is_open=True
    def write(self,data): return len(data)
    def readline(self):
        time.sleep(0.2)
        return b""
    def close(self):
        self.is_open=False

def fake_codex():
    return {"provider":"Codex","plan":"pro","primary":{"remaining_percent":100,"window_minutes":300},"secondary":{"remaining_percent":74,"window_minutes":10080}}

class FakeOpenCode:
    def get_status(self, session_id=None):
        return {"provider":"opencode","status":"idle","session":None,"model":None,"context":None,"quota":None,"active_sessions":[]}

serial = None
if %WITH_SERIAL%:
    serial = SerialTransport(serial_factory=lambda **kw: FakeSerial(), port_detector=lambda p: {"device":"COM14","vid":0x303A,"pid":0x1001})

agent = PulseAgent(codex_monitor=fake_codex, opencode_monitor=FakeOpenCode(), serial=serial,
                   codex_interval_s=5, opencode_interval_s=2, display_interval_s=60,
                   serial_push_interval_s=2, heartbeat_interval_s=5)
agent.start()
try:
    while True:
        time.sleep(1)
finally:
    agent.stop()
'''
    code = code.replace('%WITH_SERIAL%', 'True' if args.with_serial else 'False')

    proc = subprocess.Popen([sys.executable, "-c", code], cwd=str(root), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    samples = []
    try:
        sample_process_tree(proc.pid)
        time.sleep(0.5)
        deadline = time.time() + args.seconds
        while time.time() < deadline:
            if proc.poll() is not None:
                break
            samples.append({"t": round(time.time(), 3), **sample_process_tree(proc.pid)})
            time.sleep(args.interval)
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except Exception:
            proc.kill()
            proc.wait(timeout=5)

    rss = [s["rss_mb"] for s in samples if isinstance(s.get("rss_mb"), (int, float))]
    cpu = [s["cpu_percent"] for s in samples if isinstance(s.get("cpu_percent"), (int, float))]
    report = {
        "seconds": args.seconds,
        "with_serial": args.with_serial,
        "samples": len(samples),
        "rss_mb_avg": round(sum(rss)/len(rss), 2) if rss else None,
        "rss_mb_max": round(max(rss), 2) if rss else None,
        "cpu_percent_avg": round(sum(cpu)/len(cpu), 2) if cpu else None,
        "cpu_percent_max": round(max(cpu), 2) if cpu else None,
        "process_count_max": max((s.get("process_count") or 0) for s in samples) if samples else None,
        "names": sorted({n for s in samples for n in (s.get("names") or [])}),
        "raw": samples,
    }
    print(json.dumps(report, indent=2, ensure_ascii=False))


if __name__ == "__main__":
    main()
