#include "pulse_panel.h"
#include "pulse_config.h"

namespace Panel {
TFT_eSPI tft;
namespace {
uint8_t backlightPercent_ = PULSE_BRIGHTNESS_DEFAULT;
bool sleeping_ = false;

void applyVendorInit() {
  tft.startWrite();
  tft.writecommand(0xCF); tft.writedata(0x00); tft.writedata(0xC1); tft.writedata(0x30);
  tft.writecommand(0xED); tft.writedata(0x64); tft.writedata(0x03); tft.writedata(0x12); tft.writedata(0x81);
  tft.writecommand(0xE8); tft.writedata(0x85); tft.writedata(0x00); tft.writedata(0x78);
  tft.writecommand(0xCB); tft.writedata(0x39); tft.writedata(0x2C); tft.writedata(0x00); tft.writedata(0x34); tft.writedata(0x02);
  tft.writecommand(0xF7); tft.writedata(0x20);
  tft.writecommand(0xEA); tft.writedata(0x00); tft.writedata(0x00);
  tft.writecommand(0xC0); tft.writedata(0x13);
  tft.writecommand(0xC1); tft.writedata(0x13);
  tft.writecommand(0xC5); tft.writedata(0x22); tft.writedata(0x35);
  tft.writecommand(0xC7); tft.writedata(0xBD);
  tft.writecommand(0x21);
  tft.writecommand(0x36); tft.writedata(0x08);
  tft.writecommand(0xB6); tft.writedata(0x0A); tft.writedata(0xA2);
  tft.writecommand(0x3A); tft.writedata(0x55);
  tft.writecommand(0xF6); tft.writedata(0x01); tft.writedata(0x30);
  tft.writecommand(0xB1); tft.writedata(0x00); tft.writedata(0x1B);
  tft.writecommand(0xF2); tft.writedata(0x00);
  tft.writecommand(0x26); tft.writedata(0x01);
  tft.writecommand(0xE0);
  const uint8_t pos[] = {0x0F,0x35,0x31,0x0B,0x0E,0x06,0x49,0xA7,0x33,0x07,0x0F,0x03,0x0C,0x0A,0x00};
  for (uint8_t b : pos) tft.writedata(b);
  tft.writecommand(0xE1);
  const uint8_t neg[] = {0x00,0x0A,0x0F,0x04,0x11,0x08,0x36,0x58,0x4D,0x07,0x10,0x0C,0x32,0x34,0x0F};
  for (uint8_t b : neg) tft.writedata(b);
  tft.writecommand(0x11); tft.endWrite(); delay(120);
  tft.startWrite(); tft.writecommand(0x29); tft.endWrite(); delay(20);
}
}  // namespace

void begin() {
  pinMode(Pins::PIN_TFT_BL, OUTPUT);
  digitalWrite(Pins::PIN_TFT_BL, LOW);
  tft.init();
  applyVendorInit();
  // Keep TFT_eSPI's landscape dimensions, but use the vendor's BGR
  // portrait basis, rotated for the USB-right mounting position.
  tft.setRotation(1);
  tft.writecommand(0x36); tft.writedata(0x68);
  tft.fillScreen(TFT_BLACK);
  ledcAttach(Pins::PIN_TFT_BL, 5000, 8);
  setBacklight(backlightPercent_);
}

void setBacklight(uint8_t percent) {
  if (percent < PULSE_BRIGHTNESS_MIN) percent = PULSE_BRIGHTNESS_MIN;
  if (percent > 100) percent = 100;
  backlightPercent_ = percent;
  if (sleeping_) return;
  const uint32_t duty = (static_cast<uint32_t>(percent) * 255U) / 100U;
  ledcWrite(Pins::PIN_TFT_BL, duty);
}

uint8_t backlight() { return backlightPercent_; }

void setSleeping(bool sleeping) {
  (void)sleeping;
  sleeping_ = false;
  setBacklight(backlightPercent_);
}

bool isSleeping() { return sleeping_; }
}  // namespace Panel
