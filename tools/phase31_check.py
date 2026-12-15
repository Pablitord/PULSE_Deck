"""Physical USB soak: records protocol telemetry without sending AI requests."""
import json
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from agent.main import PulseAgent
from agent.serial_transport import SerialTransport

transport = SerialTransport(preferred_port="COM14")
agent = PulseAgent(serial=transport)
received = []
original = agent._handle_serial_message

def observe(message):
    received.append((time.monotonic(), message))
    original(message)

agent._handle_serial_message = observe
agent.start()
start = time.monotonic()
sent_ping = False
samples = []
try:
    while time.monotonic() - start < 185:
        elapsed = time.monotonic() - start
        if transport.connected and not sent_ping:
            transport.send("ping", {"nonce": "phase31"})
            sent_ping = True
        if not samples or elapsed - samples[-1]["elapsed"] >= 5:
            snapshot = agent.get_snapshot()
            samples.append({"elapsed": round(elapsed, 1),
                            "serial": transport.status(),
                            "codex": snapshot["codex"]["status"],
                            "opencode": snapshot["opencode"]["status"]})
        time.sleep(.2)
finally:
    agent.stop()

result = {"duration": time.monotonic() - start, "samples": samples,
          "messages": [{"elapsed": round(t-start, 1), "message": m} for t, m in received]}
Path("tools/phase31_check.json").write_text(json.dumps(result, indent=2), encoding="utf-8")
telemetry = [m for _, m in received if m.get("type") == "telemetry"]
pongs = [m for _, m in received if m.get("type") == "pong"]
print(json.dumps({"duration": result["duration"], "telemetry_count": len(telemetry),
                  "first": telemetry[:1], "last": telemetry[-1:], "pongs": pongs,
                  "serial": samples[-1]["serial"], "codex": samples[-1]["codex"],
                  "opencode": samples[-1]["opencode"]}, indent=2))
