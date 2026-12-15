#pragma once
#include <Arduino.h>

namespace Touch {
void begin();
bool read(uint16_t& x, uint16_t& y);
bool present();
uint32_t taps();
uint16_t rawX();
uint16_t rawY();
uint16_t mappedX();
uint16_t mappedY();
bool pressed();
uint32_t releases();
uint32_t polls();
uint32_t i2cErrors();
uint8_t lastI2cError();
}  // namespace Touch
