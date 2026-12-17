#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include "pulse_state.h"
#include "pulse_config.h"

class PulseSerialProtocol {
 public:
  void begin();
  void poll(DeckState& state, PulseClock& clock);
  bool consumeStatusUpdated();
  bool consumeClockUpdated();
  static void sendLaunch(const char* app, uint32_t request);

 private:
  static constexpr size_t kBufSize = PULSE_SERIAL_MAX_LINE;
  char buf_[kBufSize + 1] = {0};
  size_t len_ = 0;
  bool overflow_ = false;
  bool statusUpdated_ = false;
  bool clockUpdated_ = false;

  void resetLine();
  void handleLine(const char* line, size_t n, DeckState& state, PulseClock& clock);
  void handleJson(JsonDocument& doc, DeckState& state, PulseClock& clock);
  void handleStatus(JsonVariantConst payload, DeckState& state, PulseClock& clock);

  static void copyStr(char* dst, size_t dstSize, JsonVariantConst src);
  static void parseLocalTime(const char* iso, PulseClock& clock);
};
