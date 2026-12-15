#pragma once
#include <TFT_eSPI.h>

namespace Panel {
extern TFT_eSPI tft;
void begin();
void setBacklight(uint8_t percent);
uint8_t backlight();
void setSleeping(bool sleeping);
bool isSleeping();
}  // namespace Panel
