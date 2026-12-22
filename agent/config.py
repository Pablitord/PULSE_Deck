"""Central configuration for PULSE Deck agent.

Values are intentionally conservative to keep CPU/RAM usage low.
"""

from __future__ import annotations

PROTOCOL_VERSION = 1
DEVICE_NAME = "PULSE Deck"
AGENT_VERSION = "0.7.0"

# Monitor intervals (seconds).
CODEX_INTERVAL_S = 60
OPENCODE_INTERVAL_S = 5
DISPLAY_INTERVAL_S = 5

# OpenCode cache (seconds).
OPENCODE_MODEL_CACHE_TTL_S = 1800
OPENCODE_CONTEXT_CACHE_TTL_S = 60
OPENCODE_ACTIVE_CONTEXT_TTL_S = 15

# Serial / transport.
SERIAL_BAUDRATE = 115200
SERIAL_READ_TIMEOUT_S = 0.2
SERIAL_RECONNECT_MIN_S = 1.0
SERIAL_RECONNECT_MAX_S = 10.0
SERIAL_HEARTBEAT_S = 5.0
SERIAL_STATUS_PUSH_S = 2.0

# Known ESP32-S3 USB IDs (Espressif USB JTAG/serial).
ESP32_USB_VIDS = {0x303A}
ESP32_USB_PIDS = {0x1001}
ESP32_PORT_HINTS = ("ESP32", "JTAG", "USB JTAG", "USB Serial", "Espressif")
