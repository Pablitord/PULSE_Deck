#include "pulse_touch.h"
#include <Wire.h>
#include "pulse_config.h"

namespace Touch {
namespace {
constexpr uint8_t kAddress = 0x38;
bool present_ = false;
uint32_t lastPollMs_ = 0;
uint16_t lastX_ = 0;
uint16_t lastY_ = 0;
bool lastPressed_ = false;
uint32_t taps_ = 0;
uint16_t rawX_ = 0, rawY_ = 0;
uint32_t releases_ = 0, polls_ = 0, i2cErrors_ = 0;
uint8_t lastI2cError_ = 0;

void release() {
  if (lastPressed_) ++releases_;
  lastPressed_ = false;
}

void resetController() {
  pinMode(Pins::PIN_TP_RST, OUTPUT);
  digitalWrite(Pins::PIN_TP_RST, LOW);
  delay(10);
  digitalWrite(Pins::PIN_TP_RST, HIGH);
  delay(120);
}
}  // namespace

void begin() {
  pinMode(Pins::PIN_TP_INT, INPUT_PULLUP);
  resetController();
  Wire.begin(Pins::PIN_TP_SDA, Pins::PIN_TP_SCL, 400000);
  Wire.beginTransmission(kAddress);
  present_ = (Wire.endTransmission() == 0);
  Serial.printf("[TP ] FT6336G %s en 0x%02X\n", present_ ? "detectado" : "NO detectado", kAddress);
}

bool read(uint16_t& x, uint16_t& y) {
  const uint32_t now = millis();
  if (now - lastPollMs_ < 20) {
    x = lastX_;
    y = lastY_;
    return lastPressed_;
  }
  lastPollMs_ = now;
  ++polls_;

  Wire.beginTransmission(kAddress);
  Wire.write(static_cast<uint8_t>(0x02)); // TD_STATUS
  const uint8_t error = Wire.endTransmission(false);
  if (error != 0) {
    ++i2cErrors_; lastI2cError_ = error;
    release();
    x = lastX_; y = lastY_;
    return false;
  }
  const uint8_t count = Wire.requestFrom(static_cast<int>(kAddress), 5);
  if (count != 5) {
    ++i2cErrors_; lastI2cError_ = 0xff;
    release();
    x = lastX_; y = lastY_;
    return false;
  }
  const uint8_t points = Wire.read() & 0x0F;
  const uint8_t xh = Wire.read();
  const uint8_t xl = Wire.read();
  const uint8_t yh = Wire.read();
  const uint8_t yl = Wire.read();
  if (points == 0 || points > 2) {
    release();
    x = lastX_; y = lastY_;
    return false;
  }

  // USB right: rotate the native portrait plane CCW (MADCTL MX | MV | BGR).
  const uint16_t rawX = (static_cast<uint16_t>(xh & 0x0F) << 8) | xl;
  const uint16_t rawY = (static_cast<uint16_t>(yh & 0x0F) << 8) | yl;
  rawX_ = rawX;
  rawY_ = rawY;

  int32_t lx = rawY;
  int32_t ly = static_cast<int32_t>(PULSE_SCREEN_H - 1) - rawX;
  if (lx < 0) lx = 0;
  if (ly < 0) ly = 0;
  if (lx >= PULSE_SCREEN_W) lx = PULSE_SCREEN_W - 1;
  if (ly >= PULSE_SCREEN_H) ly = PULSE_SCREEN_H - 1;

  lastX_ = static_cast<uint16_t>(lx);
  lastY_ = static_cast<uint16_t>(ly);
  if (!lastPressed_) ++taps_;
  lastPressed_ = true;
  x = lastX_;
  y = lastY_;
  return true;
}

bool present() { return present_; }
uint32_t taps() { return taps_; }
uint16_t rawX() { return rawX_; }
uint16_t rawY() { return rawY_; }
uint16_t mappedX() { return lastX_; }
uint16_t mappedY() { return lastY_; }
bool pressed() { return lastPressed_; }
uint32_t releases() { return releases_; }
uint32_t polls() { return polls_; }
uint32_t i2cErrors() { return i2cErrors_; }
uint8_t lastI2cError() { return lastI2cError_; }
}  // namespace Touch
