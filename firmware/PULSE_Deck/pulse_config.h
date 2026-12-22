#pragma once
#include <Arduino.h>
#include <stdint.h>

namespace Pins {
// LCD (SPI, HSPI / SPI2). Shared with the physical SDCARD slot.
constexpr uint8_t PIN_TFT_SCK = 12;
constexpr uint8_t PIN_TFT_MISO = 13;
constexpr uint8_t PIN_TFT_MOSI = 11;
constexpr uint8_t PIN_TFT_CS = 10;
constexpr uint8_t PIN_TFT_DC = 46;
constexpr uint8_t PIN_TFT_BL = 45;  // LED-A active-high

// Touch (FT6336G, I2C @ 0x38)
constexpr uint8_t PIN_TP_SDA = 16;
constexpr uint8_t PIN_TP_SCL = 15;
constexpr uint8_t PIN_TP_RST = 18;
constexpr uint8_t PIN_TP_INT = 17;
}  // namespace Pins

constexpr uint16_t PULSE_SCREEN_W = 320;
constexpr uint16_t PULSE_SCREEN_H = 240;

constexpr char PULSE_FW_NAME[] = "PULSE Deck";
constexpr char PULSE_FW_VERSION[] = "0.7.1";
constexpr uint8_t PULSE_PROTOCOL_VERSION = 1;

constexpr uint32_t PULSE_UI_TICK_MS = 5;
constexpr uint32_t PULSE_SERIAL_POLL_MS = 10;
constexpr uint32_t PULSE_CLOCK_TICK_MS = 1000;
constexpr uint32_t PULSE_STALE_DATA_MS = 15000;
constexpr uint32_t PULSE_DESK_IDLE_MS = 180000;

constexpr uint16_t PULSE_SERIAL_MAX_LINE = 4096;
constexpr size_t PULSE_JSON_DOC_CAPACITY = 6144;
constexpr uint8_t PULSE_BRIGHTNESS_DEFAULT = 100;
constexpr uint8_t PULSE_BRIGHTNESS_MIN = 10;

constexpr uint32_t PULSE_SLEEP_NEVER = 0;
constexpr uint32_t PULSE_SLEEP_OPTIONS_MS[] = {0, 30000, 60000, 300000};
constexpr size_t PULSE_SLEEP_OPTION_COUNT = sizeof(PULSE_SLEEP_OPTIONS_MS) / sizeof(PULSE_SLEEP_OPTIONS_MS[0]);
