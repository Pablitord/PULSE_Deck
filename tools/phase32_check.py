"""USB touch diagnostic soak; does not generate model requests."""
import json
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from agent.main import PulseAgent
from agent.serial_transport import SerialTransport

serial = SerialTransport(preferred_port="COM14")
agent = PulseAgent(serial=serial)
agent.touch_diagnostic = True
messages = []
callback = agent._handle_serial_message

def observe(message):
    if message.get("type") in ("telemetry", "touch_event", "touch_diagnostic_ack", "pong"):
        messages.append({"elapsed": round(time.monotonic() - start, 2), "message": message})
    callback(message)

agent._handle_serial_message = observe
start = time.monotonic()
agent.start()
samples = []
ping_sent = False
try:
    while time.monotonic() - start < 185:
        elapsed = time.monotonic() - start
        if elapsed > 5 and serial.connected and not ping_sent:
            ping_sent = serial.send("ping", {"nonce": "phase32"})
        if not samples or elapsed - samples[-1]["elapsed"] >= 5:
            snapshot = agent.get_snapshot()
            samples.append({"elapsed": round(elapsed, 2), "serial": serial.status(),
                            "codex": snapshot["codex"]["status"],
                            "opencode": snapshot["opencode"]["status"]})
        time.sleep(.2)
finally:
    agent.stop()
data = {"duration": time.monotonic() - start, "samples": samples, "messages": messages}
Path("tools/phase32_check.json").write_text(json.dumps(data, indent=2), encoding="utf-8")
print("RESULT", json.dumps({"duration": data["duration"], "samples": len(samples),
      "messages": len(messages), "last": messages[-1] if messages else None,
      "serial": samples[-1]["serial"]}), flush=True)
