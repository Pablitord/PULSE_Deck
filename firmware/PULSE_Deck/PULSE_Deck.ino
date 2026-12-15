#include <Arduino.h>
#include <lvgl.h>

#include "pulse_config.h"
#include "pulse_state.h"
#include "pulse_protocol.h"
#include "pulse_ui.h"
#include "pulse_panel.h"
#include "pulse_touch.h"
#include <esp_system.h>

DeckState gState;
PulseClock gClock;
PulseSerialProtocol gProto;

static uint32_t gLastUiMs = 0;
static uint32_t gLastClockUiMs = 0;
static uint32_t gLastHelloMs = 0;
static uint32_t gLastTelemetryMs = 0;
static uint32_t gSnapshots = 0;
static uint32_t gTouchEvents = 0, gTouchReleases = 0;

static void sendHello() {
  // Small hello so agent can respond with hello_ack + status.
  Serial.print("{\"v\":1,\"type\":\"hello\",\"source\":\"device\",\"payload\":{\"device\":\"esp32\",\"fw\":\"");
  Serial.print(PULSE_FW_VERSION);
  Serial.print("\",\"name\":\"");
  Serial.print(PULSE_FW_NAME);
  Serial.println("\"}}");
}

void setup() {
  gProto.begin();
  delay(150);
  Serial.println();
  Serial.println("[BOOT] PULSE Deck phase2");
  Serial.printf("[BOOT] FW %s | %dx%d landscape\n", PULSE_FW_VERSION, PULSE_SCREEN_W, PULSE_SCREEN_H);

  PulseUi::begin();
  gState.usbConnected = true;
  PulseUi::markDirty();
  PulseUi::update(gState, gClock, true);
  sendHello();
  gLastHelloMs = millis();
}

void loop() {
  gProto.poll(gState, gClock);
  // Independent of LVGL: distinguish hardware reads from input callbacks.
  uint16_t touchX, touchY;
  Touch::read(touchX, touchY);
  if (Touch::taps() != gTouchEvents || Touch::releases() != gTouchReleases) {
    gTouchEvents = Touch::taps();
    gTouchReleases = Touch::releases();
    Serial.printf("{\"v\":1,\"type\":\"touch_event\",\"source\":\"device\",\"payload\":{"
                  "\"pressed\":%s,\"raw_x\":%u,\"raw_y\":%u,\"x\":%u,\"y\":%u,"
                  "\"touches\":%lu,\"releases\":%lu,\"i2c_errors\":%lu}}\n",
                  Touch::pressed() ? "true" : "false", Touch::rawX(), Touch::rawY(),
                  Touch::mappedX(), Touch::mappedY(), (unsigned long)gTouchEvents,
                  (unsigned long)gTouchReleases, (unsigned long)Touch::i2cErrors());
  }

  const uint32_t now = millis();
  const bool statusUpdated = gProto.consumeStatusUpdated();
  if (statusUpdated) ++gSnapshots;
  const bool clockUpdated = gProto.consumeClockUpdated();

  if (statusUpdated || clockUpdated) {
    PulseUi::markDirty();
  }

  // If agent not seen for a while, re-send hello occasionally (low frequency).
  if (!gState.agentOnline && (now - gLastHelloMs > 5000)) {
    sendHello();
    gLastHelloMs = now;
  }
  if (now - gLastTelemetryMs >= 5000) {
    gLastTelemetryMs = now;
    Serial.printf("{\"v\":1,\"type\":\"telemetry\",\"source\":\"device\",\"payload\":{"
                  "\"uptime_ms\":%lu,\"heap_free\":%lu,\"heap_min\":%lu,\"psram_free\":%lu,"
                  "\"reset_reason\":%d,\"touches\":%lu,\"raw_x\":%u,\"raw_y\":%u,"
                  "\"x\":%u,\"y\":%u,\"backlight_percent\":%u,\"sleeping\":%s,"
                  "\"snapshots\":%lu,\"rx_errors\":%lu,\"touch_present\":%s,"
                  "\"touch_pressed\":%s,\"touch_releases\":%lu,\"touch_polls\":%lu,"
                  "\"i2c_errors\":%lu,\"i2c_last_error\":%u,\"lvgl_reads\":%lu,"
                  "\"lvgl_presses\":%lu,\"lvgl_releases\":%lu,\"lvgl_clicks\":%lu,"
                  "\"touch_diagnostic\":%s}}\n",
                  (unsigned long)now, (unsigned long)ESP.getFreeHeap(),
                  (unsigned long)ESP.getMinFreeHeap(), (unsigned long)ESP.getFreePsram(),
                  (int)esp_reset_reason(), (unsigned long)Touch::taps(),
                  Touch::rawX(), Touch::rawY(), Touch::mappedX(), Touch::mappedY(),
                  Panel::backlight(), Panel::isSleeping() ? "true" : "false",
                  (unsigned long)gSnapshots, (unsigned long)gState.rxErrors,
                  Touch::present() ? "true" : "false", Touch::pressed() ? "true" : "false",
                  (unsigned long)Touch::releases(), (unsigned long)Touch::polls(),
                  (unsigned long)Touch::i2cErrors(), Touch::lastI2cError(),
                  (unsigned long)PulseUi::inputReads(), (unsigned long)PulseUi::inputPresses(),
                  (unsigned long)PulseUi::inputReleases(), (unsigned long)PulseUi::buttonEvents(),
                  PulseUi::touchDiagnostic() ? "true" : "false");
  }

  // UI refresh: on changes or every 1s for clock; LVGL tick handled inside.
  if (statusUpdated || clockUpdated || (now - gLastClockUiMs >= PULSE_CLOCK_TICK_MS)) {
    PulseUi::update(gState, gClock, statusUpdated);
    gLastClockUiMs = now;
  }

  if (now - gLastUiMs >= PULSE_UI_TICK_MS) {
    gLastUiMs = now;
    PulseUi::tick();
  }

  // Small yield to keep watchdog happy without blocking.
  delay(2);
}
